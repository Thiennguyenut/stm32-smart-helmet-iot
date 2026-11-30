/* ĐÃ SỬA từ repo rsecss/helmet; xem docs/THIRD_PARTY.md và LICENSE.upstream. */
#include "mpu6050.h"
#include "platform.h"
#include "app_model.h"   /* chỉ để ghi thông tin chẩn đoán g_app.mpu_diag_* */
#include <math.h>

static uint8_t init_phase;
static uint32_t init_deadline, last_sample_ms;


/* Thanh ghi cấu hình (theo Register Map của MPU6050) */
#define MPU6050_PWR_MGMT_1_REG   0x6B
#define MPU6050_SMPLRT_DIV_REG   0x19
#define MPU6050_CONFIG_REG       0x1A
#define MPU6050_GYRO_CONFIG_REG  0x1B
#define MPU6050_ACCEL_CONFIG_REG 0x1C

/* PWR_MGMT_1: bit reset toàn chip (DEVICE_RESET) */
#define MPU6050_PWR_RESET        0x80
/* PWR_MGMT_1: thoát chế độ ngủ, dùng PLL theo gyro trục X làm nguồn xung nhịp */
#define MPU6050_CLKSEL_PLL_XGYRO 0x01
/* Thời gian chờ thanh ghi ổn định sau khi reset (ms) */
#define MPU6050_RESET_DELAY_MS   100U
/* CONFIG: bộ lọc thông thấp số DLPF 42 Hz (DLPF_CFG=3), giảm nhiễu tần số cao */
#define MPU6050_DLPF_42HZ        0x03
/* SMPLRT_DIV: gyro xuất 1 kHz (khi bật DLPF) / (1+7) = lấy mẫu 125 Hz */
#define MPU6050_SMPLRT_DIV_125HZ 0x07
/* GYRO_CONFIG: dải đo ±2000 độ/s (FS_SEL=3, bit 4:3 = 11) */
#define MPU6050_GYRO_FS_2000DPS  0x18
/* ACCEL_CONFIG: dải đo ±16g (AFS_SEL=3). Dải ±2g cũ bị bão hòa ở ~2g mỗi trục nên
   mọi cú va thật (thường > 5g) trông giống nhau, còn gật đầu mạnh (~1.8g) lại có
   thể vượt ngưỡng va chạm cũ. */
#define MPU6050_ACCEL_FS_16G     0x18
#define MPU6050_ACCEL_LSB_PER_G  2048U
/* Đổi giá trị theo phần mười g (để tính bằng số nguyên) sang đơn vị thô của AVM. */
#define MPU6050_G_X10(gx10)      ((uint16_t)(((gx10) * MPU6050_ACCEL_LSB_PER_G) / 10U))

/* Hệ số đổi đơn vị: gyro ±2000 độ/s -> rad/s; độ lớn gia tốc giữ đơn vị thô, không cần đổi */
#define MPU6050_GYRO_SENS_2000DPS 16.4f          /* LSB / (độ/s) */
#define MPU6050_DEG_TO_RAD        0.017453293f    /* π/180 */
#define MPU6050_RAD_TO_DEG        57.29578f       /* 180/π */

/* Tham số bộ lọc Mahony: bước tích phân + hệ số phản hồi PI */
static float mpu_dt = 0.01f;
#define MPU6050_MAHONY_DT     mpu_dt    /* bước thời gian đo thực tế, danh định 10 ms */
#define MPU6050_MAHONY_KP     2.0f     /* hệ số tỉ lệ: dùng gia tốc kéo trôi gyro về đúng */
#define MPU6050_MAHONY_KI     0.005f   /* hệ số tích phân: khử sai lệch tĩnh còn lại */

/* Hiệu chuẩn độ lệch gyro: yaw không có trọng lực làm mốc, nếu không trừ độ lệch
   thì yaw sẽ trôi đều khoảng 1~3 độ/s */
#define MPU6050_GYRO_CAL_MAX_SPREAD  164    /* biên độ dao động tối đa mỗi trục (thô, ~10 độ/s); vượt quá = đang chuyển động */

/* Tự hiệu chuẩn khi đang chạy: đứng yên đủ 2 s thì đo lại độ lệch gyro, tự sửa khi
   lần hiệu chuẩn trước thất bại hoặc khi gyro trôi theo nhiệt độ */
#define MPU6050_GYRO_STILL_THRESHOLD 50     /* khi đã có độ lệch, chỉ chấp nhận thay đổi ≤ 50 thô (~3 độ/s) */
#define MPU6050_GYRO_RECAL_SAMPLES   200U   /* 100 Hz × 2 s */

#define MPU6050_I2C_TIMEOUT_MS 3U
#define MPU6050_TASK_PERIOD_MS 10U
/* Ngưỡng theo g. Chỉ là điểm khởi đầu: cần hiệu chỉnh trên mũ thật. */
#define MPU6050_FALL_LOW_AVM_THRESHOLD MPU6050_G_X10(4U)       /* 0.4 g: rơi tự do */
#define MPU6050_FALL_IMPACT_AVM_THRESHOLD MPU6050_G_X10(25U)   /* 2.5 g: chạm đất */
#define MPU6050_FALL_IMPACT_DELTA_THRESHOLD MPU6050_G_X10(15U) /* tăng 1.5 g trong 10 ms */
#define MPU6050_FALL_ANGLE_DEG 65.0f                           /* nằm nghiêng ≥ 65 độ */
#define MPU6050_FALL_STABLE_GVM_THRESHOLD 2500U                /* gần như bất động */
#define MPU6050_FALL_LOW_WINDOW_MS 500U      /* sau khi rơi, chờ cú chạm trong 500 ms */
#define MPU6050_FALL_IMPACT_WINDOW_MS 800U   /* sau khi chạm, tư thế nằm phải bắt đầu trong 800 ms */
#define MPU6050_FALL_CONFIRM_MS 1500U        /* nằm yên 1.5 s thì xác nhận ngã */
#define MPU6050_FALL_HOLD_MS 10000U          /* giữ cờ ngã tối thiểu 10 s */
#define MPU6050_FALL_RECOVER_MS 1500U        /* không còn nằm nghiêng 1.5 s thì hạ cờ */
#define MPU6050_FALL_LOW_WINDOW_COUNT (MPU6050_FALL_LOW_WINDOW_MS / MPU6050_TASK_PERIOD_MS)
#define MPU6050_FALL_IMPACT_WINDOW_COUNT (MPU6050_FALL_IMPACT_WINDOW_MS / MPU6050_TASK_PERIOD_MS)
#define MPU6050_FALL_CONFIRM_COUNT (MPU6050_FALL_CONFIRM_MS / MPU6050_TASK_PERIOD_MS)
#define MPU6050_FALL_HOLD_COUNT (MPU6050_FALL_HOLD_MS / MPU6050_TASK_PERIOD_MS)
#define MPU6050_FALL_RECOVER_COUNT (MPU6050_FALL_RECOVER_MS / MPU6050_TASK_PERIOD_MS)
#define MPU6050_COLLISION_AVM_THRESHOLD MPU6050_G_X10(40U)     /* 4.0 g */
#define MPU6050_COLLISION_DELTA_THRESHOLD MPU6050_G_X10(25U)   /* tăng 2.5 g trong 10 ms */
#define MPU6050_COLLISION_GVM_THRESHOLD 22000U                 /* ~1340 độ/s */
#define MPU6050_COLLISION_HOLD_MS 5000U                        /* giữ cờ va chạm 5 s */
#define MPU6050_COLLISION_HOLD_COUNT (MPU6050_COLLISION_HOLD_MS / MPU6050_TASK_PERIOD_MS)

/* Góc tư thế (độ) */
float pitch, roll, yaw;

/* Giá trị thô của cảm biến */
short aacx, aacy, aacz;
short gyrox, gyroy, gyroz;

/* Độ lớn vector gia tốc / vận tốc góc */
uint16_t AVM;
uint16_t GVM;

/* Cờ ngã và va chạm */
bool fall_flag = 0;
bool collision_flag = 0;

typedef enum {
    MPU6050_FALL_STATE_IDLE = 0,    /* bình thường */
    MPU6050_FALL_STATE_LOW_G,       /* vừa rơi tự do */
    MPU6050_FALL_STATE_IMPACT,      /* vừa chạm đất, chờ xác nhận tư thế */
    MPU6050_FALL_STATE_CONFIRMED    /* đã xác nhận ngã */
} mpu6050_fall_state_t;

static uint8_t mpu6050_configured = 0;
static mpu6050_fall_state_t fall_state = MPU6050_FALL_STATE_IDLE;
static uint16_t fall_confirm_count = 0U;
static uint16_t fall_recover_count = 0U;
static uint16_t fall_window_count = 0U;
static uint16_t fall_hold_count = 0U;
static uint16_t collision_hold_count = 0U;
static uint16_t last_avm = 0U;
static uint16_t avm_delta = 0U;
static uint8_t avm_baseline_valid = 0U;

/* Trạng thái bộ lọc Mahony: quaternion tư thế + tích phân sai số */
static float mahony_q0 = 1.0f, mahony_q1 = 0.0f, mahony_q2 = 0.0f, mahony_q3 = 0.0f;
static float mahony_ex_int = 0.0f, mahony_ey_int = 0.0f, mahony_ez_int = 0.0f;

/* Độ lệch gyro khi đứng yên (đơn vị thô), được trừ khỏi giá trị đo trước khi tính góc */
static float gyro_bias_x = 0.0f, gyro_bias_y = 0.0f, gyro_bias_z = 0.0f;
static uint8_t gyro_bias_valid = 0U;

/* Cửa sổ phát hiện đứng yên: số mẫu liên tiếp, tổng cộng dồn và min/max từng trục */
static uint16_t still_count = 0U;
static int32_t still_sum_x = 0, still_sum_y = 0, still_sum_z = 0;
static short still_min_x = 0, still_min_y = 0, still_min_z = 0;
static short still_max_x = 0, still_max_y = 0, still_max_z = 0;

/**
 * @brief  Xóa cửa sổ phát hiện đứng yên của gyro
 */
static void mpu6050_reset_gyro_still_window(void)
{
    still_count = 0U;
    still_sum_x = 0;
    still_sum_y = 0;
    still_sum_z = 0;
    still_min_x = 0;
    still_min_y = 0;
    still_min_z = 0;
    still_max_x = 0;
    still_max_y = 0;
    still_max_z = 0;
}

/**
 * @brief  Nghịch đảo căn bậc hai, dùng để chuẩn hóa vector
 */
static float mpu6050_inv_sqrt(float x)
{
    return 1.0f / sqrtf(x);
}

/**
 * @brief  Đưa bộ lọc Mahony về tư thế ban đầu
 */
static void mpu6050_mahony_reset(void)
{
    mahony_q0 = 1.0f;
    mahony_q1 = 0.0f;
    mahony_q2 = 0.0f;
    mahony_q3 = 0.0f;
    mahony_ex_int = 0.0f;
    mahony_ey_int = 0.0f;
    mahony_ez_int = 0.0f;
}

/**
 * @brief  Xóa toàn bộ kết quả và trạng thái (chỉ gọi lúc khởi động)
 */
static void mpu6050_clear_result(void)
{
    pitch = 0.0f;
    roll = 0.0f;
    yaw = 0.0f;
    aacx = 0;
    aacy = 0;
    aacz = 0;
    gyrox = 0;
    gyroy = 0;
    gyroz = 0;
    AVM = 0;
    GVM = 0;
    fall_flag = 0;
    collision_flag = 0;
    fall_state = MPU6050_FALL_STATE_IDLE;
    fall_confirm_count = 0U;
    fall_recover_count = 0U;
    fall_window_count = 0U;
    fall_hold_count = 0U;
    collision_hold_count = 0U;
    last_avm = 0U;
    avm_delta = 0U;
    avm_baseline_valid = 0U;
    gyro_bias_x = 0.0f;
    gyro_bias_y = 0.0f;
    gyro_bias_z = 0.0f;
    gyro_bias_valid = 0U;
    mpu6050_mahony_reset();
    mpu6050_reset_gyro_still_window();
}

/**
 * @brief  Tính độ lớn vector 3 trục từ giá trị thô (không dùng pow để đỡ tốn tính toán)
 */
static uint16_t mpu6050_vector_magnitude(short x, short y, short z)
{
    int64_t lx = x;
    int64_t ly = y;
    int64_t lz = z;
    uint64_t sum = ((uint64_t)(lx * lx) +
                    (uint64_t)(ly * ly) +
                    (uint64_t)(lz * lz));

    if (sum == 0ULL) {
        return 0U;
    }
    return (uint16_t)sqrt((double)sum);
}

/**
 * @brief  Kiểm tra có đang ở tư thế nằm yên sau khi ngã không
 *         (nghiêng ≥ 65 độ VÀ gần như bất động)
 */
static uint8_t mpu6050_is_fall_posture_stable(void)
{
    uint8_t tilted = ((fabs(pitch) >= MPU6050_FALL_ANGLE_DEG) ||
                      (fabs(roll) >= MPU6050_FALL_ANGLE_DEG)) ? 1U : 0U;
    uint8_t stable = (GVM <= MPU6050_FALL_STABLE_GVM_THRESHOLD) ? 1U : 0U;

    return ((tilted != 0U) && (stable != 0U)) ? 1U : 0U;
}

/**
 * @brief  Hủy ứng viên ngã đang theo dõi, giữ nguyên cảnh báo đã xác nhận
 */
static void mpu6050_reset_fall_candidate(void)
{
    fall_state = fall_flag ? MPU6050_FALL_STATE_CONFIRMED : MPU6050_FALL_STATE_IDLE;
    fall_confirm_count = 0U;
    fall_window_count = 0U;
}

/**
 * @brief  Cập nhật cảnh báo ngã theo 3 giai đoạn: rơi tự do -> chạm đất -> nằm yên
 */
static void mpu6050_update_fall_alarm(void)
{
    uint8_t impact = ((AVM >= MPU6050_FALL_IMPACT_AVM_THRESHOLD) ||
                      (avm_delta >= MPU6050_FALL_IMPACT_DELTA_THRESHOLD)) ? 1U : 0U;
    uint8_t stable_fall = mpu6050_is_fall_posture_stable();

    /* Đã báo ngã: giữ tối thiểu 10 s, sau đó chỉ hạ cờ khi không còn nằm nghiêng 1.5 s */
    if (fall_flag) {
        if (fall_hold_count < MPU6050_FALL_HOLD_COUNT) {
            fall_hold_count++;
            return;
        }
        if (stable_fall != 0U) {
            fall_recover_count = 0U;
            return;
        }
        if (fall_recover_count < MPU6050_FALL_RECOVER_COUNT) {
            fall_recover_count++;
        }
        if (fall_recover_count >= MPU6050_FALL_RECOVER_COUNT) {
            fall_flag = false;
            fall_recover_count = 0U;
            fall_hold_count = 0U;
            mpu6050_reset_fall_candidate();
        }
        return;
    }

    switch (fall_state) {
        case MPU6050_FALL_STATE_IDLE:
            /* Rơi tự do, hoặc có cú chạm mạnh ngay (ngã không qua giai đoạn rơi) */
            if (AVM <= MPU6050_FALL_LOW_AVM_THRESHOLD) {
                fall_state = MPU6050_FALL_STATE_LOW_G;
                fall_window_count = MPU6050_FALL_LOW_WINDOW_COUNT;
            } else if (impact != 0U) {
                fall_state = MPU6050_FALL_STATE_IMPACT;
                fall_window_count = MPU6050_FALL_IMPACT_WINDOW_COUNT;
            }
            break;

        case MPU6050_FALL_STATE_LOW_G:
            /* Đang rơi: chờ cú chạm đất trong 500 ms, hết hạn thì bỏ qua (cú nhảy bình thường) */
            if (impact != 0U) {
                fall_state = MPU6050_FALL_STATE_IMPACT;
                fall_window_count = MPU6050_FALL_IMPACT_WINDOW_COUNT;
            } else if (fall_window_count > 0U) {
                fall_window_count--;
            } else {
                mpu6050_reset_fall_candidate();
            }
            break;

        case MPU6050_FALL_STATE_IMPACT:
            /* Đã chạm đất: nằm nghiêng bất động liên tục 1.5 s thì xác nhận ngã */
            if (stable_fall != 0U) {
                if (fall_confirm_count < MPU6050_FALL_CONFIRM_COUNT) {
                    fall_confirm_count++;
                }
                if (fall_confirm_count >= MPU6050_FALL_CONFIRM_COUNT) {
                    fall_flag = true;
                    fall_state = MPU6050_FALL_STATE_CONFIRMED;
                    fall_hold_count = 0U;
                    fall_recover_count = 0U;
                }
            } else {
                fall_confirm_count = 0U;
                if (fall_window_count > 0U) {
                    fall_window_count--;
                } else {
                    mpu6050_reset_fall_candidate();
                }
            }
            break;

        case MPU6050_FALL_STATE_CONFIRMED:
        default:
            fall_state = MPU6050_FALL_STATE_CONFIRMED;
            break;
    }
}

/**
 * @brief  Cập nhật cảnh báo va chạm: khi có xung mạnh thì bật cờ và giữ 5 s
 *         để kịp hiển thị và gửi lên máy tính
 */
static void mpu6050_update_collision_alarm(void)
{
    uint8_t collision = (((AVM >= MPU6050_COLLISION_AVM_THRESHOLD) &&
                          (avm_delta >= MPU6050_COLLISION_DELTA_THRESHOLD)) ||
                         (GVM >= MPU6050_COLLISION_GVM_THRESHOLD)) ? 1U : 0U;

    if (collision != 0U) {
        collision_flag = true;
        collision_hold_count = MPU6050_COLLISION_HOLD_COUNT;
        return;
    }

    if (collision_hold_count > 0U) {
        collision_hold_count--;
        collision_flag = true;
        return;
    }

    collision_flag = false;
}

/**
 * @brief  Ghi 1 byte vào một thanh ghi của MPU6050
 * @param  reg địa chỉ thanh ghi
 * @param  val giá trị cần ghi
 * @retval 0 thành công, 1 lỗi I2C
 */
static uint8_t mpu6050_write_reg(uint8_t reg, uint8_t val)
{
    return platform_write(&hi2c1, MPU6050_ADDR, reg, val) ? 0U : 1U;
}

/**
 * @brief  Khởi tạo MPU6050: chỉ xóa trạng thái, không chặn chương trình
 * @note   Việc reset mềm, đánh thức và cấu hình dải đo / tốc độ lấy mẫu / DLPF
 *         được làm dần trong mpu6050_init_step(). Lỗi I2C ở bước nào thì thử lại
 *         sau 2 s, không làm chậm các thiết bị khác. Bản gốc có bước hiệu chuẩn
 *         gyro chặn lúc khởi động; bản này bỏ đi và chỉ dùng tự hiệu chuẩn khi
 *         mũ đứng yên (mpu6050_gyro_bias_autocal).
 */
void mpu6050_init(void)
{
    mpu6050_configured = 0U;
    init_phase = 0U;
    init_deadline = HAL_GetTick();
    mpu6050_clear_result();
}

/**
 * @brief  Các bước cấu hình không chặn: bước 0 kiểm tra WHO_AM_I và reset,
 *         bước 1 (sau 100 ms) ghi các thanh ghi cấu hình
 */
static void mpu6050_init_step(void)
{
    uint32_t now = HAL_GetTick();
    if ((int32_t)(now-init_deadline)<0) return;
    uint8_t id=0U;
    if (init_phase==0U) {
        /* WHO_AM_I: 0x68 là MPU6050 gốc; module GY-521 giá rẻ hay dùng chip nhái / MPU6500 trả
           0x70, 0x71, 0x72 hoặc 0x98 nhưng thanh ghi gia tốc / gyro giống hệt nên vẫn dùng được. */
        uint8_t step = !platform_i2c_init(1U) ? 1U :
                       !platform_read(&hi2c1,MPU6050_ADDR,0x75U,&id,1U) ? 3U :
                       (id!=0x68U && id!=0x70U && id!=0x71U && id!=0x72U && id!=0x98U) ? 4U :
                       mpu6050_write_reg(MPU6050_PWR_MGMT_1_REG,MPU6050_PWR_RESET) ? 5U : 0U;
        if (step) {
            g_app.mpu_diag_step=step; g_app.mpu_diag_value=id;
            g_app.mpu_diag_i2c_err=platform_i2c_error(&hi2c1);
            init_deadline=now+2000U;
            return;
        }
        g_app.mpu_diag_value=id;
        init_phase=1U;
        init_deadline=now+MPU6050_RESET_DELAY_MS;
        return;
    }
    if (mpu6050_write_reg(MPU6050_PWR_MGMT_1_REG,MPU6050_CLKSEL_PLL_XGYRO) ||
        mpu6050_write_reg(MPU6050_SMPLRT_DIV_REG,MPU6050_SMPLRT_DIV_125HZ) ||
        mpu6050_write_reg(MPU6050_CONFIG_REG,MPU6050_DLPF_42HZ) ||
        mpu6050_write_reg(MPU6050_GYRO_CONFIG_REG,MPU6050_GYRO_FS_2000DPS) ||
        mpu6050_write_reg(MPU6050_ACCEL_CONFIG_REG,MPU6050_ACCEL_FS_16G)) {
        g_app.mpu_diag_step=7U; g_app.mpu_diag_i2c_err=platform_i2c_error(&hi2c1);
        init_phase=0U;
        init_deadline=now+2000U;
        return;
    }
    mpu6050_configured=1U;
    last_sample_ms=now;
}

/**
 * @brief  MPU6050 đã cấu hình xong và đã hiệu chuẩn gyro chưa
 * @retval 1 sẵn sàng, 0 chưa sẵn sàng
 */
uint8_t mpu6050_is_ready(void)
{
    return ((mpu6050_configured != 0U) && (gyro_bias_valid != 0U)) ? 1U : 0U;
}

/**
 * @brief  Trạng thái cảnh báo ngã
 * @retval 1 đang báo, 0 không báo
 */
uint8_t mpu6050_is_fall_alarm(void)
{
    return fall_flag ? 1U : 0U;
}

/**
 * @brief  Trạng thái cảnh báo va chạm mạnh
 * @retval 1 đang báo, 0 không báo
 */
uint8_t mpu6050_is_collision_alarm(void)
{
    return collision_flag ? 1U : 0U;
}

/**
 * @brief  Gộp các cờ cảnh báo của MPU6050
 * @retval bit0 = ngã, bit1 = va chạm
 */
uint8_t mpu6050_get_alarm_flags(void)
{
    uint8_t flags = 0U;

    if (fall_flag) {
        flags |= 0x01U;
    }
    if (collision_flag) {
        flags |= 0x02U;
    }
    return flags;
}

/**
 * @brief  Xóa các cảnh báo đang được giữ (dùng cho lệnh "clear")
 */
void mpu6050_clear_alarm(void)
{
    fall_flag = false;
    collision_flag = false;
    fall_state = MPU6050_FALL_STATE_IDLE;
    fall_confirm_count = 0U;
    fall_recover_count = 0U;
    fall_window_count = 0U;
    fall_hold_count = 0U;
    collision_hold_count = 0U;
}

/**
 * @brief  Tự hiệu chuẩn gyro khi đang chạy: nếu giá trị thô ổn định liên tục 2 s
 *         thì lấy trung bình làm độ lệch mới
 * @note   Khi chưa có độ lệch hợp lệ thì không dựa vào độ lệch cũ để xét đứng yên,
 *         nhờ vậy vẫn tự sửa được nếu lần trước thất bại. Khi đã có độ lệch thì chỉ
 *         chấp nhận thay đổi nhỏ (~3 độ/s) để không "nuốt" mất một chuyển động xoay thật.
 */
static void mpu6050_gyro_bias_autocal(void)
{
    float candidate_x;
    float candidate_y;
    float candidate_z;
    uint8_t bias_was_valid;

    if (still_count == 0U) {
        still_min_x = gyrox;
        still_min_y = gyroy;
        still_min_z = gyroz;
        still_max_x = gyrox;
        still_max_y = gyroy;
        still_max_z = gyroz;
    } else {
        if (gyrox < still_min_x) still_min_x = gyrox;
        if (gyrox > still_max_x) still_max_x = gyrox;
        if (gyroy < still_min_y) still_min_y = gyroy;
        if (gyroy > still_max_y) still_max_y = gyroy;
        if (gyroz < still_min_z) still_min_z = gyroz;
        if (gyroz > still_max_z) still_max_z = gyroz;
    }

    still_sum_x += gyrox;
    still_sum_y += gyroy;
    still_sum_z += gyroz;
    still_count++;

    /* Dao động quá lớn = đang chuyển động: bắt đầu lại cửa sổ */
    if (((still_max_x - still_min_x) > MPU6050_GYRO_CAL_MAX_SPREAD) ||
        ((still_max_y - still_min_y) > MPU6050_GYRO_CAL_MAX_SPREAD) ||
        ((still_max_z - still_min_z) > MPU6050_GYRO_CAL_MAX_SPREAD)) {
        mpu6050_reset_gyro_still_window();
        return;
    }

    if (still_count < MPU6050_GYRO_RECAL_SAMPLES)
        return;

    candidate_x = (float)still_sum_x / (float)still_count;
    candidate_y = (float)still_sum_y / (float)still_count;
    candidate_z = (float)still_sum_z / (float)still_count;

    if ((gyro_bias_valid != 0U) &&
        ((fabsf(candidate_x - gyro_bias_x) > (float)MPU6050_GYRO_STILL_THRESHOLD) ||
         (fabsf(candidate_y - gyro_bias_y) > (float)MPU6050_GYRO_STILL_THRESHOLD) ||
         (fabsf(candidate_z - gyro_bias_z) > (float)MPU6050_GYRO_STILL_THRESHOLD))) {
        mpu6050_reset_gyro_still_window();
        return;
    }

    bias_was_valid = gyro_bias_valid;
    gyro_bias_x = candidate_x;
    gyro_bias_y = candidate_y;
    gyro_bias_z = candidate_z;
    gyro_bias_valid = 1U;
    mpu6050_reset_gyro_still_window();

    if (bias_was_valid == 0U)
        mpu6050_mahony_reset();
}

/**
 * @brief  Tính tư thế bằng bộ lọc Mahony: kết hợp 6 trục thô theo bước thời gian đo
 *         thực tế (~10 ms), cập nhật pitch / roll / yaw
 * @note   Gia tốc cho biết hướng trọng lực để sửa trôi của gyro. Yaw không có mốc
 *         tuyệt đối nên vẫn trôi chậm; yaw chỉ để hiển thị, logic cảnh báo không dùng yaw.
 */
static void mpu6050_mahony_update(void)
{
    float gx = (((float)gyrox - gyro_bias_x) / MPU6050_GYRO_SENS_2000DPS) * MPU6050_DEG_TO_RAD;
    float gy = (((float)gyroy - gyro_bias_y) / MPU6050_GYRO_SENS_2000DPS) * MPU6050_DEG_TO_RAD;
    float gz = (((float)gyroz - gyro_bias_z) / MPU6050_GYRO_SENS_2000DPS) * MPU6050_DEG_TO_RAD;
    float ax = (float)aacx;
    float ay = (float)aacy;
    float az = (float)aacz;
    float recip_norm;
    float qa, qb, qc;

    /* Chỉ sửa theo trọng lực khi có dữ liệu gia tốc; khi không có thì chỉ tích phân gyro */
    if ((ax != 0.0f) || (ay != 0.0f) || (az != 0.0f)) {
        float vx, vy, vz;
        float ex, ey, ez;

        recip_norm = mpu6050_inv_sqrt(ax * ax + ay * ay + az * az);
        ax *= recip_norm;
        ay *= recip_norm;
        az *= recip_norm;

        /* Hướng trọng lực suy ra từ quaternion hiện tại */
        vx = 2.0f * (mahony_q1 * mahony_q3 - mahony_q0 * mahony_q2);
        vy = 2.0f * (mahony_q0 * mahony_q1 + mahony_q2 * mahony_q3);
        vz = mahony_q0 * mahony_q0 - mahony_q1 * mahony_q1 -
             mahony_q2 * mahony_q2 + mahony_q3 * mahony_q3;

        /* Sai số tư thế = tích có hướng giữa trọng lực đo được và trọng lực suy ra */
        ex = ay * vz - az * vy;
        ey = az * vx - ax * vz;
        ez = ax * vy - ay * vx;

        mahony_ex_int += MPU6050_MAHONY_KI * ex * MPU6050_MAHONY_DT;
        mahony_ey_int += MPU6050_MAHONY_KI * ey * MPU6050_MAHONY_DT;
        mahony_ez_int += MPU6050_MAHONY_KI * ez * MPU6050_MAHONY_DT;

        gx += MPU6050_MAHONY_KP * ex + mahony_ex_int;
        gy += MPU6050_MAHONY_KP * ey + mahony_ey_int;
        gz += MPU6050_MAHONY_KP * ez + mahony_ez_int;
    }

    /* Tích phân bậc 1 phương trình vi phân của quaternion */
    gx *= 0.5f * MPU6050_MAHONY_DT;
    gy *= 0.5f * MPU6050_MAHONY_DT;
    gz *= 0.5f * MPU6050_MAHONY_DT;
    qa = mahony_q0;
    qb = mahony_q1;
    qc = mahony_q2;
    mahony_q0 += (-qb * gx - qc * gy - mahony_q3 * gz);
    mahony_q1 += (qa * gx + qc * gz - mahony_q3 * gy);
    mahony_q2 += (qa * gy - qb * gz + mahony_q3 * gx);
    mahony_q3 += (qa * gz + qb * gy - qc * gx);

    recip_norm = mpu6050_inv_sqrt(mahony_q0 * mahony_q0 + mahony_q1 * mahony_q1 +
                                  mahony_q2 * mahony_q2 + mahony_q3 * mahony_q3);
    mahony_q0 *= recip_norm;
    mahony_q1 *= recip_norm;
    mahony_q2 *= recip_norm;
    mahony_q3 *= recip_norm;

    /* Đổi quaternion sang góc Euler (cùng quy ước với đầu ra DMP của bản gốc) */
    float sine_pitch=-2.0f*mahony_q1*mahony_q3+2.0f*mahony_q0*mahony_q2;
    sine_pitch=fmaxf(-1.0f,fminf(1.0f,sine_pitch));
    pitch = asinf(sine_pitch) *
            MPU6050_RAD_TO_DEG;
    roll = atan2f(2.0f * mahony_q2 * mahony_q3 + 2.0f * mahony_q0 * mahony_q1,
                  -2.0f * mahony_q1 * mahony_q1 - 2.0f * mahony_q2 * mahony_q2 + 1.0f) *
           MPU6050_RAD_TO_DEG;
    yaw = atan2f(2.0f * (mahony_q1 * mahony_q2 + mahony_q0 * mahony_q3),
                 mahony_q0 * mahony_q0 + mahony_q1 * mahony_q1 -
                 mahony_q2 * mahony_q2 - mahony_q3 * mahony_q3) *
          MPU6050_RAD_TO_DEG;
}

/**
 * @brief  Đọc dữ liệu thô của con quay hồi chuyển (gyro)
 */
uint8_t mpu6050_get_gyroscope(short *gx, short *gy, short *gz)
{
    uint8_t buf[6];
    if (!platform_read(&hi2c1, MPU6050_ADDR, MPU6050_GYRO_XOUTH_REG, buf, 6U))
        return 1;
    *gx = (buf[0] << 8) | buf[1];
    *gy = (buf[2] << 8) | buf[3];
    *gz = (buf[4] << 8) | buf[5];
    return 0;
}

/**
 * @brief  Đọc dữ liệu thô của gia tốc kế
 */
uint8_t mpu6050_get_accelerometer(short *ax, short *ay, short *az)
{
    uint8_t buf[6];
    if (!platform_read(&hi2c1, MPU6050_ADDR, MPU6050_ACCEL_XOUTH_REG, buf, 6U))
        return 1;
    *ax = (buf[0] << 8) | buf[1];
    *ay = (buf[2] << 8) | buf[3];
    *az = (buf[4] << 8) | buf[5];
    return 0;
}

/**
 * @brief  Tác vụ định kỳ của MPU6050 trong bộ lập lịch (mỗi 10 ms)
 */
void mpu6050_task(void)
{
    if (!mpu6050_configured) {
        mpu6050_init_step();
        return;
    }
    uint32_t now=HAL_GetTick();
    mpu_dt=(float)(uint32_t)(now-last_sample_ms)/1000.0f;
    last_sample_ms=now;
    if (mpu_dt<0.001f || mpu_dt>0.05f) mpu_dt=0.01f;

    /* Đọc một lần 14 byte 0x3B..0x48 (gia tốc, nhiệt độ, gyro): một giao dịch I2C
       và cả 6 trục cùng một thời điểm, thay cho 2 lần đọc riêng. */
    uint8_t buf[14];
    if (!platform_read(&hi2c1, MPU6050_ADDR, MPU6050_ACCEL_XOUTH_REG, buf, 14U)) {
        /* Lỗi I2C: chỉ cấu hình lại sau 2 s, KHÔNG xóa cờ ngã và độ lệch gyro */
        mpu6050_configured = 0U;
        init_phase = 0U;
        init_deadline = HAL_GetTick() + 2000U;
        return;
    }
    aacx = (short)((buf[0] << 8) | buf[1]);
    aacy = (short)((buf[2] << 8) | buf[3]);
    aacz = (short)((buf[4] << 8) | buf[5]);
    gyrox = (short)((buf[8] << 8) | buf[9]);
    gyroy = (short)((buf[10] << 8) | buf[11]);
    gyroz = (short)((buf[12] << 8) | buf[13]);

    AVM = mpu6050_vector_magnitude(aacx, aacy, aacz);
    GVM = mpu6050_vector_magnitude(gyrox, gyroy, gyroz);
    if (avm_baseline_valid == 0U) {
        last_avm = AVM;
        avm_delta = 0U;
        avm_baseline_valid = 1U;
    } else {
        avm_delta = (AVM >= last_avm) ? (uint16_t)(AVM - last_avm) : (uint16_t)(last_avm - AVM);
        last_avm = AVM;
    }

    /* Phát hiện va chạm chỉ cần độ lớn vector thô nên chạy ngay, không chờ hiệu chuẩn */
    mpu6050_update_collision_alarm();

    mpu6050_gyro_bias_autocal();
    if (gyro_bias_valid == 0U)
        return;   /* chỉ góc nghiêng và phát hiện ngã mới cần độ lệch gyro */

    mpu6050_mahony_update();
    mpu6050_update_fall_alarm();
}

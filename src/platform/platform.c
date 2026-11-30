#include "platform.h"
#include "app_model.h"
#include <string.h>

I2C_HandleTypeDef hi2c1, hi2c2;
static ADC_HandleTypeDef adc;
typedef struct {
    uint8_t rx[1024], tx[1024];
    volatile uint16_t rh, rt, th, tt;
    volatile uint32_t errors, overflows;
} serial_t;
static serial_t serial[2];
static volatile uint16_t uart_err_kind[2][3];   /* [cổng][ORE, FE, NE] */

void platform_watchdog_init(void)
{
    DBGMCU->CR |= DBGMCU_CR_DBG_IWDG_STOP;
    IWDG->KR = 0x5555U;
    IWDG->PR = 4U;
    IWDG->RLR = 1562U;
    IWDG->KR = 0xAAAAU;
    IWDG->KR = 0xCCCCU;
}
void platform_watchdog_kick(void)
{
    IWDG->KR = 0xAAAAU;
}
uint32_t platform_uart_errors(unsigned port)
{
    if (port > 1U) return 0U;
    if (port == 1U) {
        /* UART2 nhận bằng DMA nên không có ngắt lỗi: đọc cờ lỗi ở đây. Đọc SR rồi DMA đọc DR
           ở byte kế tiếp sẽ xóa cờ, nên mỗi lỗi chỉ đếm khoảng một lần. */
        uint32_t sr = USART2->SR;
        if (sr & (USART_SR_ORE | USART_SR_FE | USART_SR_NE)) {
            if (sr & USART_SR_ORE) uart_err_kind[1][0]++;
            if (sr & USART_SR_FE)  uart_err_kind[1][1]++;
            if (sr & USART_SR_NE)  uart_err_kind[1][2]++;
            serial[1].errors++; g_app.uart_errors++;
        }
    }
    return serial[port].errors;
}
uint32_t platform_uart_overflows(unsigned port) { return port > 1U ? 0U : serial[port].overflows; }

static void panic(void)
{
    __disable_irq();
    for (;;) { }
}

uint32_t platform_cycles(void) { return DWT->CYCCNT; }
uint32_t platform_elapsed_us(uint32_t start)
{ return (DWT->CYCCNT - start)/(SystemCoreClock/1000000U); }
void platform_delay_us(uint32_t us)
{ uint32_t start=platform_cycles(); while (platform_elapsed_us(start)<us) { } }

static void uart_init(unsigned port, uint32_t baud)
{
    USART_TypeDef *u = port == 0U ? USART1 : USART2;
    IRQn_Type irq = port == 0U ? USART1_IRQn : USART2_IRQn;
    HAL_NVIC_DisableIRQ(irq);
    u->CR1 = 0U;
    if (port == 1U) DMA1_Channel6->CCR = 0U;   /* dừng DMA trước khi xóa bộ đệm */
    memset(&serial[port], 0, sizeof(serial[port]));
    GPIO_InitTypeDef pin = {0};
    pin.Pin = port == 0U ? GPIO_PIN_9 : GPIO_PIN_2;
    pin.Mode = GPIO_MODE_AF_PP; pin.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &pin);
    pin.Pin = port == 0U ? GPIO_PIN_10 : GPIO_PIN_3;
    pin.Mode = GPIO_MODE_INPUT; pin.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &pin);
    uint32_t clk = port == 0U ? HAL_RCC_GetPCLK2Freq() : HAL_RCC_GetPCLK1Freq();
    u->BRR = (clk + baud/2U)/baud;
    if (port == 0U) {
        u->CR3 = USART_CR3_EIE;
        u->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE;
    } else {
        /* ESP: nhận bằng DMA1 kênh 6 (vòng tròn) thẳng vào serial[1].rx. Thư viện HAL I2C tắt
         * hết ngắt ~90 µs khi đọc byte cuối, lâu hơn 1 byte UART ở 115200 (87 µs): nhận bằng
         * ngắt sẽ bị mất byte (ORE) khi ESP gửi đúng lúc đọc MAX/MPU. DMA không bị ảnh hưởng. */
        __HAL_RCC_DMA1_CLK_ENABLE();
        DMA1_Channel6->CCR = 0U;
        DMA1_Channel6->CPAR = (uint32_t)&u->DR;
        DMA1_Channel6->CMAR = (uint32_t)serial[1].rx;
        DMA1_Channel6->CNDTR = sizeof(serial[1].rx);
        DMA1_Channel6->CCR = DMA_CCR_MINC | DMA_CCR_CIRC | DMA_CCR_PL_1 | DMA_CCR_EN;
        u->CR3 = USART_CR3_DMAR;
        u->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;   /* ngắt chỉ dùng cho phía gửi */
    }
    HAL_NVIC_SetPriority(irq, 1U, 0U);
    HAL_NVIC_ClearPendingIRQ(irq);
    HAL_NVIC_EnableIRQ(irq);
}
void platform_esp_baud(uint32_t baud) { uart_init(1U, baud); }

void platform_init(void)
{
    HAL_Init();
    RCC_OscInitTypeDef osc = {0};
    osc.OscillatorType=RCC_OSCILLATORTYPE_HSI;
    osc.HSIState=RCC_HSI_ON; osc.HSICalibrationValue=RCC_HSICALIBRATION_DEFAULT;
    osc.PLL.PLLState=RCC_PLL_ON; osc.PLL.PLLSource=RCC_PLLSOURCE_HSI_DIV2;
    osc.PLL.PLLMUL=RCC_PLL_MUL16;
    if (HAL_RCC_OscConfig(&osc)!=HAL_OK) panic();
    RCC_ClkInitTypeDef clk={0};
    clk.ClockType=RCC_CLOCKTYPE_SYSCLK|RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource=RCC_SYSCLKSOURCE_PLLCLK; clk.AHBCLKDivider=RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider=RCC_HCLK_DIV2; clk.APB2CLKDivider=RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2)!=HAL_OK) panic();
    __HAL_RCC_ADC_CONFIG(RCC_ADCPCLK2_DIV6);
    __HAL_RCC_AFIO_CLK_ENABLE(); __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE(); __HAL_RCC_USART2_CLK_ENABLE();
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT=0U; DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    GPIO_InitTypeDef pin={0};
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12|GPIO_PIN_13, GPIO_PIN_RESET);
    pin.Pin=GPIO_PIN_12|GPIO_PIN_13; pin.Mode=GPIO_MODE_OUTPUT_PP; pin.Speed=GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB,&pin);
    /* LED xanh có sẵn trên Blue Pill (PC13), ban đầu tắt */
    __HAL_RCC_GPIOC_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOC,GPIO_PIN_13,GPIO_PIN_SET);
    pin.Pin=GPIO_PIN_13; pin.Mode=GPIO_MODE_OUTPUT_PP; pin.Speed=GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOC,&pin);
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_8,GPIO_PIN_SET);
    pin.Pin=GPIO_PIN_8; pin.Mode=GPIO_MODE_OUTPUT_OD; pin.Speed=GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA,&pin);
    uart_init(0U,115200U); uart_init(1U,115200U);
    __HAL_RCC_ADC1_CLK_ENABLE();
    pin.Pin=GPIO_PIN_0; pin.Mode=GPIO_MODE_ANALOG; HAL_GPIO_Init(GPIOA,&pin);
    adc.Instance=ADC1; adc.Init.ScanConvMode=ADC_SCAN_DISABLE;
    adc.Init.ContinuousConvMode=DISABLE; adc.Init.DiscontinuousConvMode=DISABLE;
    adc.Init.ExternalTrigConv=ADC_SOFTWARE_START; adc.Init.DataAlign=ADC_DATAALIGN_RIGHT;
    adc.Init.NbrOfConversion=1U;
    ADC_ChannelConfTypeDef channel={0};
    channel.Channel=ADC_CHANNEL_0; channel.Rank=ADC_REGULAR_RANK_1;
    channel.SamplingTime=ADC_SAMPLETIME_239CYCLES_5;
    if (HAL_ADC_Init(&adc)!=HAL_OK || HAL_ADC_ConfigChannel(&adc,&channel)!=HAL_OK ||
        HAL_ADCEx_Calibration_Start(&adc)!=HAL_OK) panic();
}

/* I2C2 (MAX30102): khởi tạo đúng như code test đã chạy được trên PCB (CubeMX MX_I2C2_Init +
 * HAL_I2C_MspInit): chân PB10/PB11 AF open-drain rồi mới bật clock, 100 kHz, KHÔNG kiểm tra
 * mức chân trước. Bản tự viết cũ đọc mức chân trước khi bật I2C và bỏ cuộc khi thấy 0, nên
 * trên mạch thật không bao giờ nói chuyện được với MAX30102. */
static bool i2c2_init_like_cubemx(void)
{
    I2C_HandleTypeDef *h = &hi2c2;
    if (h->Instance == I2C2 && h->State != HAL_I2C_STATE_RESET) (void)HAL_I2C_DeInit(h);
    GPIO_InitTypeDef pin = {0};
    pin.Pin = GPIO_PIN_10 | GPIO_PIN_11;
    pin.Mode = GPIO_MODE_AF_OD;
    pin.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &pin);
    __HAL_RCC_I2C2_CLK_ENABLE();
    h->Instance = I2C2;
    h->Init.ClockSpeed = 100000U;
    h->Init.DutyCycle = I2C_DUTYCYCLE_2;
    h->Init.OwnAddress1 = 0U;
    h->Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    h->Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    h->Init.OwnAddress2 = 0U;
    h->Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    h->Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    return HAL_I2C_Init(h) == HAL_OK;
}

/* Hỏi thiết bị có trả lời ở địa chỉ addr không (giống HAL_I2C_IsDeviceReady trong code test). */
bool platform_i2c_probe(I2C_HandleTypeDef *h, uint8_t addr)
{
    if (h->Instance == NULL || h->State != HAL_I2C_STATE_READY) return false;
    return HAL_I2C_IsDeviceReady(h, (uint16_t)(addr << 1), 2U, 5U) == HAL_OK;   /* tối đa ~10 ms */
}

uint32_t platform_i2c_error(I2C_HandleTypeDef *h)
{
    if (h->Instance == NULL) return 0x20000U;
    uint32_t e = h->ErrorCode;
    if (h->Instance->SR2 & I2C_SR2_BUSY) e |= 0x10000U;
    if (h->State != HAL_I2C_STATE_READY) e |= 0x20000U;
    return e;
}

bool platform_i2c_init(unsigned bus)
{
    if (bus == 2U) return i2c2_init_like_cubemx();
    I2C_HandleTypeDef *h = bus==1U ? &hi2c1 : &hi2c2;
    uint16_t scl=bus==1U ? GPIO_PIN_6 : GPIO_PIN_10;
    uint16_t sda=bus==1U ? GPIO_PIN_7 : GPIO_PIN_11;
    if (bus==1U) {
        __HAL_RCC_I2C1_CLK_ENABLE(); __HAL_RCC_I2C1_FORCE_RESET(); __HAL_RCC_I2C1_RELEASE_RESET();
        h->Instance=I2C1;
    } else {
        __HAL_RCC_I2C2_CLK_ENABLE(); __HAL_RCC_I2C2_FORCE_RESET(); __HAL_RCC_I2C2_RELEASE_RESET();
        h->Instance=I2C2;
    }
    GPIO_InitTypeDef pin={0};
    HAL_GPIO_WritePin(GPIOB,scl|sda,GPIO_PIN_SET);
    pin.Pin=scl|sda; pin.Mode=GPIO_MODE_OUTPUT_OD; pin.Speed=GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB,&pin);
    /* Nếu SDA bị thiết bị slave giữ ở mức thấp (bị ngắt giữa chừng), phát tối đa 9 xung SCL để giải phóng */
    for (unsigned i = 0; i < 9U && (GPIOB->IDR & sda) == 0; i++) {
        HAL_GPIO_WritePin(GPIOB, scl, GPIO_PIN_RESET); platform_delay_us(5U);
        HAL_GPIO_WritePin(GPIOB, scl, GPIO_PIN_SET); platform_delay_us(5U);
    }
    /* Bus vẫn ở mức thấp là lỗi bus, không được coi là giao tiếp thành công. */
    if ((GPIOB->IDR & (scl|sda)) != (scl|sda)) return false;
    /* Cách khắc phục lỗi BUSY của bộ lọc analog theo ST ES096: tạo START/STOP có kiểm soát trước SWRST. */
    HAL_GPIO_WritePin(GPIOB,sda,GPIO_PIN_RESET); platform_delay_us(10U);
    HAL_GPIO_WritePin(GPIOB,scl,GPIO_PIN_RESET); platform_delay_us(10U);
    HAL_GPIO_WritePin(GPIOB,scl,GPIO_PIN_SET); platform_delay_us(10U);
    HAL_GPIO_WritePin(GPIOB,sda,GPIO_PIN_SET); platform_delay_us(10U);
    if ((GPIOB->IDR & (scl|sda)) != (scl|sda)) return false;
    pin.Mode=GPIO_MODE_AF_OD; HAL_GPIO_Init(GPIOB,&pin);
    SET_BIT(h->Instance->CR1,I2C_CR1_SWRST); CLEAR_BIT(h->Instance->CR1,I2C_CR1_SWRST);
    h->State=HAL_I2C_STATE_RESET;
    h->Init.ClockSpeed=100000U; h->Init.DutyCycle=I2C_DUTYCYCLE_2;
    h->Init.AddressingMode=I2C_ADDRESSINGMODE_7BIT;
    h->Init.DualAddressMode=I2C_DUALADDRESS_DISABLE;
    h->Init.GeneralCallMode=I2C_GENERALCALL_DISABLE;
    h->Init.NoStretchMode=I2C_NOSTRETCH_DISABLE;
    return HAL_I2C_Init(h)==HAL_OK && (h->Instance->SR2&I2C_SR2_BUSY)==0U;
}
/* Chờ bus rảnh tối đa 1 ms. Ngay sau một giao dịch, phần cứng I2C còn đang phát STOP nên cờ
 * BUSY vẫn bật vài micro-giây. Bản cũ thấy BUSY là bỏ cuộc ngay, nên lệnh ghi liền sau một
 * lệnh đọc (vd ghi reset sau khi đọc WHO_AM_I / PART_ID) luôn thất bại: MPU6050 và MAX30102
 * không bao giờ khởi tạo được. HAL trong code test thì chờ cờ này nên chạy bình thường. */
static bool i2c_ready(I2C_HandleTypeDef *h)
{
    if (h->Instance==NULL || h->State!=HAL_I2C_STATE_READY) return false;
    uint32_t start=platform_cycles();
    while (h->Instance->SR2&I2C_SR2_BUSY) {
        if (platform_elapsed_us(start)>=1000U) return false;
    }
    return true;
}
bool platform_read(I2C_HandleTypeDef *h,uint8_t addr,uint8_t reg,uint8_t *data,uint16_t n)
{
    if (!i2c_ready(h)) return false;
    /* Ở 100 kHz mỗi byte mất khoảng 90 us, tính cả xung ACK. */
    uint32_t timeout_ms=2U+((uint32_t)n+3U+9U)/10U;
    return HAL_I2C_Mem_Read(h,(uint16_t)(addr<<1),reg,I2C_MEMADD_SIZE_8BIT,data,n,timeout_ms)==HAL_OK;
}
bool platform_write(I2C_HandleTypeDef *h,uint8_t addr,uint8_t reg,uint8_t value)
{
    if (!i2c_ready(h)) return false;
    return HAL_I2C_Mem_Write(h,(uint16_t)(addr<<1),reg,I2C_MEMADD_SIZE_8BIT,&value,1U,3U)==HAL_OK;
}
bool platform_adc(uint16_t *raw)
{
    if (HAL_ADC_Start(&adc)!=HAL_OK) return false;
    bool ok=HAL_ADC_PollForConversion(&adc,1U)==HAL_OK;
    if (ok) *raw=(uint16_t)HAL_ADC_GetValue(&adc);
    (void)HAL_ADC_Stop(&adc);
    return ok;
}
void platform_leds(bool outside,bool inside)
{
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_12,outside ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_13,inside ? GPIO_PIN_SET : GPIO_PIN_RESET);
}
/* Đèn LED xanh có sẵn trên Blue Pill (PC13, sáng khi kéo xuống mức thấp). */
void platform_status_led(bool on)
{
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

bool platform_send(unsigned port,const char *bytes,size_t n)
{
    if (port>1U || n>1023U) return false;
    serial_t *s=&serial[port];
    uint16_t th=s->th;
    uint16_t tt=s->tt;
    size_t free_bytes=(tt - th - 1U) & 1023U;
    if (n > free_bytes) return false;
    for (size_t i=0; i<n; i++) {
        s->tx[th] = (uint8_t)bytes[i];
        th = (th + 1U) & 1023U;
    }
    __DMB();
    s->th = th;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    (port==0U ? USART1 : USART2)->CR1 |= USART_CR1_TXEIE;
    __set_PRIMASK(mask);
    return true;
}
int platform_receive(unsigned port)
{
    if (port > 1U) return -1;
    serial_t *s=&serial[port];
    /* UART2: vị trí DMA đang ghi = kích thước bộ đệm - số byte DMA còn phải nhận trong vòng này */
    if (port == 1U) s->rh = (uint16_t)((sizeof(s->rx) - DMA1_Channel6->CNDTR) & 1023U);
    if (s->rt==s->rh) return -1;
    __DMB(); int c=s->rx[s->rt]; s->rt=(s->rt+1U)&1023U;
    return c;
}
void platform_log(const char *text)
{ if (!platform_send(0U,text,strlen(text))) g_app.dropped_logs++; }

static void uart_irq(unsigned port)
{
    USART_TypeDef *u=port==0U ? USART1 : USART2;
    serial_t *s=&serial[port]; uint32_t status=u->SR;
    /* UART2 nhận bằng DMA: ở đây không được đọc DR (sẽ lấy mất byte của DMA) */
    if (port==0U && (status&(USART_SR_RXNE|USART_SR_ORE|USART_SR_FE|USART_SR_NE|USART_SR_PE))) {
        uint8_t c=(uint8_t)u->DR;
        if (status&(USART_SR_ORE|USART_SR_FE|USART_SR_NE|USART_SR_PE)) {
            /* Chẩn đoán qua ST-Link: đếm riêng từng loại lỗi (ORE: đọc chậm, FE/NE: nhiễu đường dây) */
            if (status&USART_SR_ORE) uart_err_kind[port][0]++;
            if (status&USART_SR_FE)  uart_err_kind[port][1]++;
            if (status&USART_SR_NE)  uart_err_kind[port][2]++;
            s->errors++;
            g_app.uart_errors++;
        } else {
            uint16_t next=(s->rh+1U)&1023U;
            if (next==s->rt) {
                s->overflows++;
                g_app.rx_overflows++;
            } else {
                s->rx[s->rh]=c; __DMB(); s->rh=next;
            }
        }
    }
    if ((status&USART_SR_TXE) && (u->CR1&USART_CR1_TXEIE)) {
        if (s->tt==s->th) u->CR1 &= ~USART_CR1_TXEIE;
        else { u->DR=s->tx[s->tt]; s->tt=(s->tt+1U)&1023U; }
    }
}
void USART1_IRQHandler(void) { uart_irq(0U); }
void USART2_IRQHandler(void) { uart_irq(1U); }
void SysTick_Handler(void) { HAL_IncTick(); }

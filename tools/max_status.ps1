# Chẩn đoán MAX30102 qua ST-Link khi mạch đang chạy (không cần USB-UART, không reset mạch).
#   ./tools/max_status.ps1          -> đọc 2 lần cách nhau 2 s rồi kết luận
#   ./tools/max_status.ps1 -Watch   -> đọc liên tục mỗi 2 s (Ctrl+C để thoát), đặt tay lên cảm biến để xem
# Mạch phải đang chạy đúng firmware build từ build/bin/smart_helmet.elf (địa chỉ biến lấy từ file này).
# Nối ST-Link: SWDIO, SWCLK, GND (+3.3V nếu mạch chưa có nguồn). Đóng STM32CubeProgrammer GUI nếu đang mở.
param([switch]$Watch,
      [string]$Programmer = 'STM32_Programmer_CLI',
      [string]$Elf = '')
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Elf) { $Elf = Join-Path $root 'build/bin/smart_helmet.elf' }
if (-not (Test-Path $Elf)) { throw "Không thấy $Elf - chạy ./tools/build.ps1 trước." }
if (-not (Get-Command $Programmer -ErrorAction SilentlyContinue)) {
    $default = 'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe'
    if (Test-Path $default) { $Programmer = $default } else { throw 'Không thấy STM32_Programmer_CLI.' }
}

# ---- Vị trí các trường trong app_model_t: biên dịch một file nhỏ bằng chính ARM-GCC ----
$tmpDir = Join-Path $env:TEMP 'helmet_max_status'
New-Item -ItemType Directory -Force $tmpDir | Out-Null
$fields = 'max_part','max_led_red','max_led_ir','ir_raw','red_raw','hr','spo2_x10','finger','hr_valid',
          'spo2_valid','optical_samples','fifo_overflows','optical.valid','optical.errors','network_ready',
          'max_diag_step','max_diag_value','max_diag_i2c_err','mpu_diag_step','mpu_diag_value','mpu_diag_i2c_err',
          'motion.valid'
$lines = @('#include <stddef.h>', '#include "app_model.h"', 'const unsigned int helmet_offsets[] = {')
foreach ($f in $fields) { $lines += "    offsetof(app_model_t, $f)," }
$lines += '    sizeof(app_model_t) };'
$src = Join-Path $tmpDir 'offsets.c'; $obj = Join-Path $tmpDir 'offsets.o'; $bin = Join-Path $tmpDir 'offsets.bin'
Set-Content -Path $src -Value $lines -Encoding ASCII
& arm-none-eabi-gcc -mcpu=cortex-m3 -mthumb -std=c11 -c -I (Join-Path $root 'src/app') $src -o $obj
if ($LASTEXITCODE -ne 0) { throw 'Không biên dịch được bảng vị trí (arm-none-eabi-gcc).' }
& arm-none-eabi-objcopy -O binary -j .rodata $obj $bin
$ob = [IO.File]::ReadAllBytes($bin)
$off = @{}
for ($i = 0; $i -lt $fields.Count; $i++) { $off[$fields[$i]] = [BitConverter]::ToUInt32($ob, 4 * $i) }
$modelSize = [BitConverter]::ToUInt32($ob, 4 * $fields.Count)

# ---- Địa chỉ biến trong firmware ----
$nm = & arm-none-eabi-nm -l $Elf
$appLine = $nm | Select-String ' [BbDd] g_app\b' | Select-Object -First 1
if (-not $appLine) { throw 'Không tìm thấy g_app trong file .elf.' }
$gApp = [Convert]::ToUInt32(($appLine.Line -split '\s+')[0], 16)
$phaseLine = $nm | Select-String ' [BbDd] phase\s.*max30102' | Select-Object -First 1
$phaseAddr = if ($phaseLine) { [Convert]::ToUInt32(($phaseLine.Line -split '\s+')[0], 16) } else { $null }

function Read-Ram([uint32]$addr, [int]$size) {
    $file = Join-Path $tmpDir ("ram_{0:X8}.bin" -f $addr)
    if (Test-Path $file) { Remove-Item $file -Force }
    $out = & $Programmer -c port=SWD mode=HOTPLUG freq=1000 -u ("0x{0:X8}" -f $addr) $size $file 2>&1
    if (-not (Test-Path $file)) { return $null }
    return [IO.File]::ReadAllBytes($file)
}
# Dự phòng khi ST-Link / chip không cho kết nối "nóng" (HOTPLUG báo "Unable to get core ID"):
# trong MỘT lần gọi CLI: kết nối thường (mạch reset 1 lần), cho chạy, chờ bằng cách đọc lặp flash
# (~1 s mỗi lần), rồi chụp g_app và biến phase nhiều lần. Trả về danh sách ảnh chụp.
function Read-Snapshots([int]$count, [int]$waitChunks) {
    $dummy = Join-Path $tmpDir 'wait.bin'
    $args = @('-c', 'port=SWD', 'freq=1000', '-run')
    for ($k = 0; $k -lt $count; $k++) {
        for ($w = 0; $w -lt $waitChunks; $w++) { $args += @('-u', '0x08000000', '0x10000', $dummy) }
        $args += @('-u', ('0x{0:X8}' -f $gApp), [string]$modelSize, (Join-Path $tmpDir "snap_$k.bin"))
        if ($phaseAddr) { $args += @('-u', ('0x{0:X8}' -f $phaseAddr), '4', (Join-Path $tmpDir "phase_$k.bin")) }
    }
    $args += '-run'
    Get-ChildItem $tmpDir -Filter 'snap_*.bin' -ErrorAction SilentlyContinue | Remove-Item -Force
    Get-ChildItem $tmpDir -Filter 'phase_*.bin' -ErrorAction SilentlyContinue | Remove-Item -Force
    $out = & $Programmer @args 2>&1
    $list = @()
    for ($k = 0; $k -lt $count; $k++) {
        $f = Join-Path $tmpDir "snap_$k.bin"
        if (-not (Test-Path $f)) { break }
        $p = Join-Path $tmpDir "phase_$k.bin"
        $ph = if (Test-Path $p) { [IO.File]::ReadAllBytes($p)[0] } else { $null }
        $list += ,(Convert-Status ([IO.File]::ReadAllBytes($f)) $ph)
    }
    if ($list.Count -eq 0) {
        Write-Host ($out | Select-String -Pattern 'Error|error' | Select-Object -First 3 | Out-String)
        throw 'Không đọc được qua ST-Link: kiểm tra dây SWD, nguồn mạch, đóng STM32CubeProgrammer GUI nếu đang mở.'
    }
    return $list
}
function Read-Status {
    $b = Read-Ram $gApp ([int]$modelSize)
    if ($null -eq $b) { return $null }
    $ph = if ($phaseAddr) { (Read-Ram $phaseAddr 4)[0] } else { $null }
    return Convert-Status $b $ph
}
function Convert-Status($b, $ph) {
    $s = [ordered]@{
        part = $b[$off.max_part]; led_red = $b[$off.max_led_red]; led_ir = $b[$off.max_led_ir]
        ir = [BitConverter]::ToUInt16($b, $off.ir_raw); red = [BitConverter]::ToUInt16($b, $off.red_raw)
        hr = [BitConverter]::ToUInt16($b, $off.hr); spo2 = [BitConverter]::ToUInt16($b, $off.spo2_x10) / 10.0
        finger = $b[$off.finger]; hr_valid = $b[$off.hr_valid]; spo2_valid = $b[$off.spo2_valid]
        samples = [BitConverter]::ToUInt32($b, $off.optical_samples)
        overflows = [BitConverter]::ToUInt32($b, $off.fifo_overflows)
        valid = $b[$off.'optical.valid']; errors = [BitConverter]::ToUInt32($b, $off.'optical.errors')
        blynk = $b[$off.network_ready]; phase = $ph
        max_step = $b[$off.max_diag_step]; max_val = $b[$off.max_diag_value]
        max_err = [BitConverter]::ToUInt32($b, $off.max_diag_i2c_err)
        mpu_step = $b[$off.mpu_diag_step]; mpu_val = $b[$off.mpu_diag_value]
        mpu_err = [BitConverter]::ToUInt32($b, $off.mpu_diag_i2c_err); mpu_ok = $b[$off.'motion.valid']
    }
    return $s
}
$stepText = @{ 0 = 'chưa hỏng lần nào'; 1 = 'khởi tạo bus I2C lỗi'; 2 = 'thiết bị KHÔNG trả lời ACK ở địa chỉ';
               3 = 'đọc mã chip lỗi'; 4 = 'SAI mã chip'; 5 = 'ghi lệnh reset lỗi'; 6 = 'reset quá lâu không xong';
               7 = 'cấu hình thanh ghi lỗi' }
function Show-ErrBits([uint32]$e) {
    $t = @()
    if ($e -band 1) { $t += 'BERR (lỗi tín hiệu)' }; if ($e -band 2) { $t += 'ARLO (mất quyền bus)' }
    if ($e -band 4) { $t += 'không ACK' }; if ($e -band 8) { $t += 'OVR' }; if ($e -band 0x20) { $t += 'TIMEOUT' }
    if ($e -band 0x10000) { $t += 'bus BUSY' }; if ($e -band 0x20000) { $t += 'HAL chưa READY' }
    if ($t.Count -eq 0) { return 'không có' }; return ($t -join ', ')
}
function Show-Diag($s) {
    Write-Host ("Chẩn đoán MAX30102: bước hỏng = {0} ({1}), giá trị đọc = 0x{2:X2} (cần 0x15), lỗi I2C = 0x{3:X} [{4}]" -f `
        $s.max_step, $stepText[[int]$s.max_step], $s.max_val, $s.max_err, (Show-ErrBits $s.max_err))
    Write-Host ("Chẩn đoán MPU6050 : đang chạy = {0}; bước hỏng = {1} ({2}), WHO_AM_I = 0x{3:X2}, lỗi I2C = 0x{4:X} [{5}]" -f `
        $s.mpu_ok, $s.mpu_step, $stepText[[int]$s.mpu_step], $s.mpu_val, $s.mpu_err, (Show-ErrBits $s.mpu_err))
}
function Show($s) {
    Write-Host ("Part=0x{0:X2} buoc={1} valid={2} loi_I2C={3} tran_FIFO={4} so_mau={5}" -f $s.part, $s.phase, $s.valid, $s.errors, $s.overflows, $s.samples)
    Write-Host ("IR={0} RED={1} LED do=0x{2:X2} ({3:N1} mA) IR=0x{4:X2} ({5:N1} mA) | finger={6} HR={7} (hop le {8}) SpO2={9} (hop le {10}) | blynk={11}" -f `
        $s.ir, $s.red, $s.led_red, ($s.led_red * 0.2), $s.led_ir, ($s.led_ir * 0.2), $s.finger, $s.hr, $s.hr_valid, $s.spo2, $s.spo2_valid, $s.blynk)
}

$first = Read-Status
if ($null -ne $first) {
    if ($Watch) { while ($true) { Show (Read-Status); Start-Sleep -Seconds 2 } }
    $a = $first; Show $a
    Start-Sleep -Seconds 2
    $b = Read-Status; Show $b
} else {
    Write-Host 'Không đọc "nóng" được (chip / ST-Link không hỗ trợ). Mạch sẽ RESET 1 lần, rồi chụp trạng thái 6 lần, mỗi lần cách ~2 s.'
    Write-Host 'Nếu muốn đo nhịp tim: đặt ngón tay lên cảm biến NGAY khi thấy dòng này và giữ yên khoảng 15 s.'
    $snaps = Read-Snapshots 6 2
    $i = 0
    foreach ($s in $snaps) { $i++; Write-Host ("--- Lần {0}" -f $i); Show $s }
    $a = $snaps[0]; $b = $snaps[$snaps.Count - 1]
}
Write-Host ''
Show-Diag $b
Write-Host ''
if ($b.part -ne 0x15 -or $b.phase -ne 2) {
    Write-Host 'KẾT LUẬN: MAX30102 CHƯA được cấu hình (STM32 không nói chuyện được với cảm biến qua I2C2).'
    Write-Host ("  Số lần lỗi tăng từ {0} lên {1}. LED đỏ sẽ tắt hẳn." -f $a.errors, $b.errors)
    $io = Read-Ram 0x40010C08 4      # GPIOB->IDR: mức thật trên chân
    $od = Read-Ram 0x40010C0C 4      # GPIOB->ODR: STM32 đang xuất gì
    if ($io -and $od) {
        $idr = [BitConverter]::ToUInt32($io, 0); $odr = [BitConverter]::ToUInt32($od, 0)
        $scl = ($idr -shr 10) -band 1; $sda = ($idr -shr 11) -band 1
        Write-Host ("  Mức chân lúc này: SCL(PB10)={0} SDA(PB11)={1}; STM32 xuất PB10={2} PB11={3}." -f `
            $scl, $sda, (($odr -shr 10) -band 1), (($odr -shr 11) -band 1))
        if ($scl -eq 0 -and $sda -eq 0) {
            Write-Host '  => Cả SCL và SDA bị kéo xuống 0 từ BÊN NGOÀI (STM32 đang thả mức cao): module MAX chưa'
            Write-Host '     có nguồn VIN, hoặc dây SCL/SDA cắm vào chân GND của J14, hoặc bị chập xuống GND.'
        }
    }
    Write-Host '  Kiểm tra: SCL -> PB10, SDA -> PB11 (không đảo), VIN 3.3V, GND chung, hàn chân header;'
    Write-Host '  đo SDA/SCL lúc nghỉ phải ~3.3V (module tím kéo lên 1.8V có thể không đọc được).'
} elseif ($b.samples -eq $a.samples) {
    Write-Host 'KẾT LUẬN: cảm biến đã cấu hình nhưng KHÔNG ra mẫu mới (FIFO đứng). Gửi kết quả này cho nhóm phát triển.'
} elseif ($b.finger -eq 0) {
    if ($b.ir -ge 65000 -or $b.red -ge 65000) {
        Write-Host 'KẾT LUẬN: tín hiệu BÃO HÒA (IR/RED >= 65000) - bị coi là không tiếp xúc. Nếu LED đã xuống thấp mà vẫn bão hòa: cần giảm dải ADC.'
    } else {
        Write-Host ("KẾT LUẬN: cảm biến chạy bình thường nhưng KHÔNG thấy tiếp xúc (IR={0} < 2000). Đặt đầu ngón tay áp nhẹ, giữ yên lên cảm biến rồi chạy lại." -f $b.ir)
    }
} elseif ($b.hr_valid -eq 0) {
    Write-Host 'KẾT LUẬN: có tiếp xúc, cảm biến chạy, nhưng chưa tính được nhịp tim (đang gom đủ 4 s dữ liệu, hoặc tín hiệu nhiễu / rung tay).'
    Write-Host '  Giữ tay thật yên 10 s rồi chạy lại với -Watch để xem HR có lên không.'
} else {
    Write-Host ("KẾT LUẬN: đo được nhịp tim {0} bpm. Nếu app Blynk vẫn hiện 0 thì kiểm tra blynk=1 và datastream V4." -f $b.hr)
}

# Build firmware (ARM-GCC) và tùy chọn chạy host test.
#   ./tools/build.ps1           -> build/bin/smart_helmet.{elf,hex,bin,map}
#   ./tools/build.ps1 -Test     -> build thêm và chạy host test (cần gcc chạy trên PC)
#   ./tools/build.ps1 -Snapshot -> chép kết quả vào firmware/ để nộp
#   ./tools/build.ps1 -Clean    -> xóa thư mục build trước khi build
param([switch]$Test, [switch]$Snapshot, [switch]$Clean)
# 'Continue': với 'Stop', Windows PowerShell 5.1 coi mọi chữ in ra stderr của chương trình
# ngoài (vd cảnh báo của CMake khi cấu hình lại) là lỗi và dừng script. Thay vào đó,
# lỗi được phát hiện qua $LASTEXITCODE sau mỗi lệnh.
$ErrorActionPreference = 'Continue'
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    if ($Clean -and (Test-Path build)) { Remove-Item -Recurse -Force build }
    # Lần build đầu tiên khi config/user_config.private.h chưa có, trình build không ghi nhận
    # file này; tạo / sửa nó sau đó sẽ không làm build lại. Nếu file mới hơn HEX thì chạm vào
    # user_config.h để mọi file dùng cấu hình được biên dịch lại. (Xóa file private: dùng -Clean.)
    $private = 'config/user_config.private.h'
    $hex = 'build/bin/smart_helmet.hex'
    if ((Test-Path $private) -and (Test-Path $hex) -and
        ((Get-Item $private).LastWriteTime -gt (Get-Item $hex).LastWriteTime)) {
        (Get-Item 'config/user_config.h').LastWriteTime = Get-Date
        Write-Host 'user_config.private.h changed: rebuilding configuration'
    }
    cmake -S . -B build -G Ninja "-DCMAKE_TOOLCHAIN_FILE=cmake/arm-gcc.cmake" "-DCMAKE_BUILD_TYPE=MinSizeRel"
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
    cmake --build build --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'Firmware build failed' }

    if ($Test) {
        cmake -S tests -B build-host -G Ninja "-DCMAKE_BUILD_TYPE=Debug" "-DCMAKE_C_COMPILER=gcc"
        if ($LASTEXITCODE -ne 0) { throw 'Host test configure failed' }
        cmake --build build-host --parallel 4
        if ($LASTEXITCODE -ne 0) { throw 'Host test build failed' }
        ctest --test-dir build-host --output-on-failure
        if ($LASTEXITCODE -ne 0) { throw 'Host tests failed' }
    }

    if ($Snapshot) {
        # firmware/ là bản để nộp / chia sẻ: build riêng vào build-public, KHÔNG đọc
        # user_config.private.h, nên HEX không chứa mật khẩu Wi-Fi / token Blynk. Bản nạp
        # để demo vẫn là build/bin (có thông tin của nhóm).
        cmake -S . -B build-public -G Ninja "-DCMAKE_TOOLCHAIN_FILE=cmake/arm-gcc.cmake" "-DCMAKE_BUILD_TYPE=MinSizeRel" "-DHELMET_PUBLIC_BUILD=ON"
        if ($LASTEXITCODE -ne 0) { throw 'Public build configure failed' }
        cmake --build build-public --parallel 4
        if ($LASTEXITCODE -ne 0) { throw 'Public build failed' }
        # Kiểm tra lại: file BIN không được chứa mật khẩu / token trong file private
        if (Test-Path $private) {
            $text = Get-Content $private -Raw
            $bin = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Join-Path $root 'build-public/bin/smart_helmet.bin')))
            foreach ($key in 'WIFI_PASSWORD', 'BLYNK_AUTH_TOKEN') {
                $value = [regex]::Match($text, "#define\s+$key\s+`"([^`"]+)`"").Groups[1].Value
                if ($value -and $bin.Contains($value)) { throw "Snapshot skipped: $key found in public build" }
            }
        }
        New-Item -ItemType Directory -Force firmware | Out-Null
        Copy-Item build-public/bin/smart_helmet.* firmware/ -Force
        Write-Host 'Snapshot (without Wi-Fi / Blynk credentials) copied to firmware/'
    }
} finally { Pop-Location }

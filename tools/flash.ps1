param([string]$Programmer = 'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe')
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$imagePath = Join-Path $projectRoot 'build/bin/smart_helmet.hex'
if (-not (Test-Path -LiteralPath $imagePath)) {
    $imagePath = Join-Path $projectRoot 'firmware/smart_helmet.hex'
}
if (-not (Test-Path -LiteralPath $imagePath)) { throw 'Build firmware first.' }
if (-not (Test-Path -LiteralPath $Programmer)) { throw 'Pass -Programmer with the installed CLI path.' }
Write-Host "Programming: $imagePath"
& $Programmer -c port=SWD freq=1000 -w $imagePath -v -rst
if ($LASTEXITCODE -ne 0) { throw "Programming failed: $LASTEXITCODE" }

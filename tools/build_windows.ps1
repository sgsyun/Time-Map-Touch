# Build TimeMapping without idf.py (bypasses the MSYS detection).
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\build_windows.ps1 -Role main
#   powershell -ExecutionPolicy Bypass -File tools\build_windows.ps1 -Role input -Fresh
param(
    [ValidateSet('main', 'input')]
    [string]$Role = 'main',
    [switch]$Fresh,
    [switch]$XmcFix,
    [string]$IdfPath = $env:IDF_PATH,
    [string]$BuildDir = '',
    [int]$Jobs = 8
)

$ErrorActionPreference = 'Stop'
Remove-Item Env:MSYSTEM -ErrorAction SilentlyContinue
Remove-Item Env:MSYS -ErrorAction SilentlyContinue

if (-not $IdfPath) { $IdfPath = 'C:\idf\esp-idf-5.4.1' }
if (-not (Test-Path (Join-Path $IdfPath 'tools\cmake\project.cmake'))) {
    throw "ESP-IDF not found: $IdfPath (use -IdfPath)"
}
if (-not $BuildDir) { $BuildDir = "build-$Role" }

$pythonEnv = $env:IDF_PYTHON_ENV_PATH
if (-not $pythonEnv) { $pythonEnv = Join-Path $env:USERPROFILE '.espressif\python_env\idf5.4_py3.14_env' }
if (-not (Test-Path (Join-Path $pythonEnv 'Scripts\python.exe'))) {
    throw "IDF Python env not found: $pythonEnv (set IDF_PYTHON_ENV_PATH)"
}

$toolBase = Join-Path $env:USERPROFILE '.espressif\tools'
$xtensaGcc = Get-ChildItem -Path $toolBase -Filter 'xtensa-esp32s3-elf-gcc.exe' -Recurse -ErrorAction SilentlyContinue |
    Select-Object -First 1
if (-not $xtensaGcc) { throw "xtensa-esp32s3-elf-gcc.exe not found" }

$cmakeCmd = Get-Command cmake.exe -ErrorAction SilentlyContinue
$ninjaCmd = Get-Command ninja.exe -ErrorAction SilentlyContinue
if (-not $cmakeCmd) { throw "cmake.exe not found" }
if (-not $ninjaCmd) { throw "ninja.exe not found" }

$env:PATH = "$pythonEnv\Scripts;$($xtensaGcc.DirectoryName);$env:PATH"
$env:IDF_PATH = $IdfPath
$env:IDF_TOOLS_PATH = Join-Path $env:USERPROFILE '.espressif'
$env:IDF_PYTHON_ENV_PATH = $pythonEnv
if (-not $env:ESP_ROM_ELF_DIR) {
    $rom = Get-ChildItem -Path (Join-Path $toolBase 'esp-rom-elfs') -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1
    if ($rom) { $env:ESP_ROM_ELF_DIR = $rom.FullName }
}
$env:IDF_COMPONENT_CACHE_PATH = Join-Path $PSScriptRoot '..\.idf_component_cache'

$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$build = Join-Path $root $BuildDir
if ($Fresh -and (Test-Path $build)) { Remove-Item -Recurse -Force $build }
New-Item -ItemType Directory -Force -Path $build | Out-Null

$defaults = "sdkconfig.defaults;sdkconfig.$Role.defaults"
Write-Host "==> Configure $Role ($build)" -ForegroundColor Cyan
& $cmakeCmd.Source -S $root -B $build -G Ninja `
    -DIDF_TARGET=esp32s3 `
    -DCMAKE_TOOLCHAIN_FILE="$IdfPath\tools\cmake\toolchain-esp32s3.cmake" `
    -DSDKCONFIG="$build\sdkconfig" `
    -DSDKCONFIG_DEFAULTS="$defaults" `
    -DCMAKE_MAKE_PROGRAM="$($ninjaCmd.Source)"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

Write-Host "==> Build $Role" -ForegroundColor Cyan
& $cmakeCmd.Source --build $build --parallel $Jobs
if ($LASTEXITCODE -ne 0) { throw "Build failed" }

if ($XmcFix) {
    # Some 16 MiB XMC-compatible boards fail the IDF 5.4 strict XMC startup
    # check, or fall back to a 2 MiB chip size. Patch by symbol and regenerate
    # bootloader.bin with a valid image checksum.
    $patchScript = Join-Path $PSScriptRoot 'patch_bootloader_xmc.py'
    $bootElf = Join-Path $build 'bootloader\bootloader.elf'
    $bootOutElf = Join-Path $build 'bootloader\bootloader-xmc.elf'
    $bootBin = Join-Path $build 'bootloader\bootloader.bin'
    Write-Host "==> Patch bootloader for XMC 16MiB flash" -ForegroundColor Yellow
    & (Join-Path $pythonEnv 'Scripts\python.exe') $patchScript `
        --elf $bootElf --out-elf $bootOutElf --out-bin $bootBin `
        --flash-mode dio --flash-freq 40m --flash-size 16MB
    if ($LASTEXITCODE -ne 0) { throw "bootloader XMC patch failed" }
}

Write-Host "==> Done: $build\TimeMapping.bin" -ForegroundColor Green

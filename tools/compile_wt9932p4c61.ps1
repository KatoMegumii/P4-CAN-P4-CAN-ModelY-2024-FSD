<#
.SYNOPSIS
  One-click compiler & ELF anti-brick verifier for WT9932P4C61-TINY (ESP32-P4 + ESP32-C61, 16 MB Flash / 32 MB PSRAM).
.EXAMPLE
  pwsh -File tools/compile_wt9932p4c61.ps1
#>
[CmdletBinding()]
param(
    [string]$OutputDir = "",
    [string]$BuildCacheDir = ""
)

$ErrorActionPreference = "Stop"
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$InoName = "P4-CAN-Universal-v3.35.3"
$Fqbn = "esp32:esp32:esp32p4:ChipVariant=postv3,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=enabled,USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio"

if (-not $OutputDir) { $OutputDir = Join-Path $RepoRoot "build_out" }
if (-not $BuildCacheDir) { $BuildCacheDir = Join-Path $RepoRoot "build_cache" }

# Arduino CLI requires the sketch folder name to match the main .ino basename.
$SketchPath = $RepoRoot
$TempLink = $null
if ((Split-Path $RepoRoot -Leaf) -ne $InoName) {
    $TempLink = Join-Path ([System.IO.Path]::GetTempPath()) $InoName
    if (Test-Path $TempLink) {
        (Get-Item $TempLink -Force).Delete()
    }
    New-Item -ItemType Junction -Path $TempLink -Target $RepoRoot | Out-Null
    $SketchPath = $TempLink
}

try {
    Write-Host "[1/3] Rebuilding embedded dashboard header..." -ForegroundColor Cyan
    python (Join-Path $RepoRoot "tools/build_dashboard.py")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "[2/3] Compiling $InoName for WT9932P4C61-TINY (16M + C61 wrap)..." -ForegroundColor Cyan
    arduino-cli compile `
        --fqbn $Fqbn `
        --build-path $BuildCacheDir `
        --output-dir $OutputDir `
        --build-property "compiler.c.elf.extra_flags=-Wl,--wrap=process_priv_communication" `
        $SketchPath
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    Write-Host "[3/3] Verifying ESP32-C61 wrap symbols in ELF..." -ForegroundColor Cyan
    $Elf = Join-Path $OutputDir "$InoName.ino.elf"
    $Bin = Join-Path $OutputDir "$InoName.ino.bin"
    $Nm = Get-ChildItem -Path "$env:LOCALAPPDATA\Arduino15\packages\esp32\tools" -Recurse -Filter "riscv32-esp-elf-nm.exe" -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName
    if ($Nm) {
        $Syms = & $Nm $Elf | Select-String "process_priv_communication"
        $Syms | ForEach-Object { Write-Host "  $_" }
        if (-not ($Syms -match "__wrap_process_priv_communication") -or -not ($Syms -match "\bprocess_priv_communication$")) {
            Write-Error "ANTI-BRICK CHECK FAILED: __wrap_process_priv_communication symbol missing! DO NOT FLASH!"
            exit 1
        }
        Write-Host "ELF C61 WRAP CHECK PASSED!" -ForegroundColor Green
    } else {
        Write-Warning "riscv32-esp-elf-nm not found; please manually verify __wrap_process_priv_communication before OTA."
    }

    Write-Host "OTA binary ready (upload ONLY .ino.bin, NEVER .merged.bin): $Bin" -ForegroundColor Green
} finally {
    if ($TempLink -and (Test-Path $TempLink)) {
        (Get-Item $TempLink -Force).Delete()
    }
}

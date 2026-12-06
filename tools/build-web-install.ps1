# Bygger firmware och lägger en sammanslagen fil (offset 0) i docs/firmware/ för webbinstallationen.
# Kör i ett ESP-IDF-fönster (ESP-IDF PowerShell) från projektmappen:
#   .\tools\build-web-install.ps1
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root

if (-not (Test-Path "components\esp32_p4_s070_wba")) {
    throw "Saknar components\esp32_p4_s070_wba - kopiera VIEWE:s BSP först (se README)."
}

idf.py set-target esp32p4
if ($LASTEXITCODE -ne 0) { throw "set-target misslyckades" }
idf.py build
if ($LASTEXITCODE -ne 0) { throw "Bygget misslyckades" }

New-Item -ItemType Directory -Force "docs\firmware" | Out-Null
Push-Location build
python -m esptool --chip esp32p4 merge_bin -o "..\docs\firmware\batpanel-p4.bin" "@flash_args"
$code = $LASTEXITCODE
Pop-Location
if ($code -ne 0) { throw "merge_bin misslyckades" }

Write-Host "Klar: docs\firmware\batpanel-p4.bin"
Write-Host "Glöm inte att höja 'version' i docs\manifest.json vid nya versioner."

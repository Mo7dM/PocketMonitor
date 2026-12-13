# Copies the built plugin into Adobe's shared MediaCore plug-in folder.
# Run from an elevated (Administrator) PowerShell, with Premiere Pro closed.
param(
    [string]$Config = "Release"
)
$ErrorActionPreference = "Stop"

$prm = Join-Path $PSScriptRoot "..\build\$Config\ScreenToPhone.prm"
if (-not (Test-Path $prm)) { throw "Plugin not built yet: $prm" }

# Premiere tells us where the common plug-in folder is.
$dest = $null
$key = Get-ChildItem "HKLM:\SOFTWARE\Adobe\Premiere Pro" -ErrorAction SilentlyContinue |
    Sort-Object { [double]($_.PSChildName -replace '[^\d.]', '') } -Descending |
    ForEach-Object { (Get-ItemProperty $_.PSPath -ErrorAction SilentlyContinue).CommonPluginInstallPath } |
    Where-Object { $_ } | Select-Object -First 1
if ($key) { $dest = $key } else { $dest = "C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore" }

New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item $prm $dest -Force
Write-Host "Installed to $dest"
Write-Host "Start Premiere Pro, then Preferences > Playback > enable 'ScreenToPhone (Wi-Fi monitor)'."

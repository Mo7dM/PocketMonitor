# PocketMonitor installer. Normally started by double-clicking Install.cmd or
# Uninstall.cmd. Asks for administrator rights by itself (Adobe's plug-in folder
# is under Program Files), waits for Adobe apps to close, then copies or removes
# PocketMonitor.prm.
param(
    [switch]$Uninstall,
    [switch]$DryRun,   # show what would happen, change nothing, no admin prompt
    [switch]$Elevated  # internal: set when we relaunched ourselves as admin
)
$ErrorActionPreference = "Stop"
$PluginFile = "PocketMonitor.prm"
$OldPluginFile = "ScreenToPhone.prm"  # name used by version 0.1.0
$action = if ($Uninstall) { "Uninstall" } else { "Install" }

function Finish([int]$code) {
    if ($Elevated) { Write-Host ""; Read-Host "Press Enter to close" | Out-Null }
    exit $code
}

# --- 1. Relaunch as administrator if needed ------------------------------
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
           ).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin -and -not $DryRun) {
    $argList = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"", "-Elevated")
    if ($Uninstall) { $argList += "-Uninstall" }
    try {
        # Wait for the admin window so Install.cmd sees the real result.
        $child = Start-Process powershell.exe -Verb RunAs -ArgumentList $argList -Wait -PassThru
        exit $child.ExitCode
    } catch {
        Write-Host "Administrator permission was not given, so nothing was changed." -ForegroundColor Yellow
        exit 1
    }
}

Write-Host "PocketMonitor - $action" -ForegroundColor Cyan
Write-Host ""

try {
    # --- 2. Find the plug-in file -----------------------------------------
    $source = $null
    if (-not $Uninstall) {
        $candidates = @(
            (Join-Path $PSScriptRoot $PluginFile),                          # shared folder / zip
            (Join-Path $PSScriptRoot "..\build\Release\$PluginFile")        # developer build
        )
        $source = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
        if (-not $source) { throw "Can't find $PluginFile next to this installer. Build the project first." }
        $source = (Resolve-Path $source).Path
    }

    # --- 3. Find Adobe's shared plug-in folder ----------------------------
    # Every Premiere version records it; all versions share the same folder.
    $dest = Get-ChildItem "HKLM:\SOFTWARE\Adobe\Premiere Pro" -ErrorAction SilentlyContinue |
        ForEach-Object { (Get-ItemProperty $_.PSPath -ErrorAction SilentlyContinue).CommonPluginInstallPath } |
        Where-Object { $_ } | Select-Object -First 1
    if (-not $dest) {
        if (-not (Test-Path "HKLM:\SOFTWARE\Adobe\Premiere Pro")) {
            throw "Premiere Pro doesn't seem to be installed on this PC."
        }
        $dest = "C:\Program Files\Adobe\Common\Plug-ins\7.0\MediaCore"
    }
    $target = Join-Path $dest $PluginFile

    # --- 4. Adobe apps that load transmit plug-ins must be closed ---------
    $apps = @{
        "Adobe Premiere Pro"        = "Premiere Pro"
        "Adobe Premiere Pro (Beta)" = "Premiere Pro (Beta)"
        "AfterFX"                   = "After Effects"
        "AfterFX (Beta)"            = "After Effects (Beta)"
        "Adobe Media Encoder"       = "Media Encoder"
    }
    if (-not $DryRun) {
        while ($true) {
            $running = $apps.Keys | Where-Object { Get-Process -Name $_ -ErrorAction SilentlyContinue } |
                ForEach-Object { $apps[$_] }
            if (-not $running) { break }
            Write-Host "Please close: $($running -join ', ')" -ForegroundColor Yellow
            Read-Host "Then press Enter to continue" | Out-Null
        }
    }

    # --- 5. Copy or remove -------------------------------------------------
    if ($DryRun) {
        $old = Join-Path $dest $OldPluginFile
        if (Test-Path $old) { Write-Host "[dry run] would remove the old version: $old" }
        if ($Uninstall) { Write-Host "[dry run] would remove $target" }
        else { Write-Host "[dry run] would copy $source"; Write-Host "          to $target" }
        Finish 0
    }

    # The plug-in was first released as ScreenToPhone. Two copies would both
    # try to use the same port, so the old one always goes.
    $oldTarget = Join-Path $dest $OldPluginFile
    if (Test-Path $oldTarget) {
        Remove-Item $oldTarget -Force
        Write-Host "Removed the old version: $oldTarget" -ForegroundColor Green
    }

    if ($Uninstall) {
        if (Test-Path $target) {
            Remove-Item $target -Force
            Write-Host "Removed $target" -ForegroundColor Green
        } else {
            Write-Host "PocketMonitor was not installed." -ForegroundColor Green
        }
    } else {
        # Drop the "downloaded from the internet" mark before copying, so
        # Windows doesn't block the plug-in when Premiere loads it.
        Unblock-File $source -ErrorAction SilentlyContinue
        New-Item -ItemType Directory -Force $dest | Out-Null
        Copy-Item $source $target -Force
        Write-Host "Installed to $target" -ForegroundColor Green
        Write-Host ""
        Write-Host "Next:"
        Write-Host "  1. Open Premiere Pro > Edit > Preferences > Playback"
        Write-Host "  2. Under Video Device, tick 'PocketMonitor (phone over Wi-Fi)'"
        Write-Host "  3. Click Setup to see the address to open on your phone"
        Write-Host "     (it ends with a short password and stays the same, so you can bookmark it)"
        Write-Host "  4. If Windows Firewall asks about Premiere, allow Private networks"
    }
    Finish 0
} catch {
    Write-Host ""
    Write-Host "$action failed: $($_.Exception.Message)" -ForegroundColor Red
    Finish 1
}

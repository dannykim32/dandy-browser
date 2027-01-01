# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
# Use a disposable, unlocked English Windows desktop. See WINDOWS_REGRESSION.md.
[CmdletBinding()]
param(
    [Parameter(Mandatory,ParameterSetName='Zip')][string]$Preview,
    [Parameter(Mandatory,ParameterSetName='Lab')][string]$LabFixtures,
    [Parameter(Mandatory,ParameterSetName='Lab')][switch]$DisposableVM,
    [Parameter(ParameterSetName='Lab')][switch]$Recovery
)

$ErrorActionPreference = 'Stop'
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator) -or
    (Get-Process -Id $PID).SessionId -eq 0) {
    throw 'Run on a disposable desktop as a standard user.'
}
Add-Type -AssemblyName System.Windows.Forms
if (-not ('DandyTestWindow' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class DandyTestWindow {
    [StructLayout(LayoutKind.Sequential)]
    public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect rect);
    [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr h, int mode);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after,
        int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern int GetWindowText(IntPtr h, StringBuilder text, int size);
}
"@
}

function Get-PreviewWindow {
    if ($browser.HasExited) { throw 'Dandy exited unexpectedly.' }
    $window = [DandyTestWindow]::GetForegroundWindow()
    [uint32]$owner = 0
    $null = [DandyTestWindow]::GetWindowThreadProcessId($window, [ref]$owner)
    if ($owner -eq $browser.Id) { return $window }
}

function Wait-PreviewTitle([string]$Pattern) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 250
        $window = Get-PreviewWindow
        if ($window) {
            $text = [Text.StringBuilder]::new(512)
            $null = [DandyTestWindow]::GetWindowText($window, $text, $text.Capacity)
            if ($text.ToString() -like $Pattern) { return $window }
        }
    } while ($clock.Elapsed.TotalSeconds -lt 30)
    throw "Timed out waiting for $Pattern in the preview."
}

function Send-PreviewKey([string]$Key) {
    Start-Sleep -Milliseconds 600
    if (!(Get-PreviewWindow)) { throw 'Preview lost focus. Stopped sending keys.' }
    [Windows.Forms.SendKeys]::SendWait($Key)
}

function Test-WindowFrame {
    $handle = Get-PreviewWindow
    if (!$handle) { throw 'Expected a focused browser for frame tests.' }
    function Wait-Frame([bool]$maximized, [int]$width = 0, [int]$height = 0) {
        $clock = [Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 200
            $r = New-Object DandyTestWindow+Rect
            if ((Get-PreviewWindow) -ne $handle -or
                ![DandyTestWindow]::GetWindowRect($handle,[ref]$r)) { continue }
            if ([DandyTestWindow]::IsZoomed($handle) -ne $maximized) { continue }
            if (!$width -or (($r.Right - $r.Left) -eq $width -and
                ($r.Bottom - $r.Top) -eq $height)) { return $r }
        } while ($clock.Elapsed.TotalSeconds -lt 10)
        throw "Window failed to settle (maximized=$maximized, size=$width x $height)."
    }
    $zoomed = [DandyTestWindow]::IsZoomed($handle)
    if ($zoomed) { $null = [DandyTestWindow]::ShowWindowAsync($handle, 9) }
    $originalBounds = Wait-Frame $false
    # Exercise the restored frame twice, including a compact window.
    foreach ($width in 960, 820) {
        if (![DandyTestWindow]::SetWindowPos($handle,[IntPtr]::Zero,20,20,$width,600,4)) {
            throw 'Could not resize Dandy.'
        }
        $null = Wait-Frame $false $width 600
    }
    $null = [DandyTestWindow]::ShowWindowAsync($handle, 3)
    $null = Wait-Frame $true
    $null = [DandyTestWindow]::ShowWindowAsync($handle, 9)
    $null = Wait-Frame $false 820 600
    $w = $originalBounds.Right - $originalBounds.Left
    $h = $originalBounds.Bottom - $originalBounds.Top
    if (![DandyTestWindow]::SetWindowPos($handle,[IntPtr]::Zero,$originalBounds.Left,
        $originalBounds.Top,$w,$h,4)) { throw 'Could not restore window bounds.' }
    $null = Wait-Frame $false $w $h
    if ($zoomed) {
        $null = [DandyTestWindow]::ShowWindowAsync($handle, 3)
        $null = Wait-Frame $true
    }
    Write-Output 'PASS resize, maximize and restore'
}

function Test-DefaultOffer([bool]$Registered) {
    # Use only the local tour on an isolated test profile. Keep the OS picker
    # closed and verify the default again during the package upgrade.
    Send-PreviewKey '^t'
    Send-PreviewKey '>tour'
    Send-PreviewKey '{ENTER}'
    $null = Wait-PreviewTitle 'New tab*Personal*Dandy'
    [Windows.Forms.Clipboard]::Clear()
    Send-PreviewKey '^a'
    Send-PreviewKey '^c'
    Start-Sleep -Milliseconds 400
    $copy = [Windows.Forms.Clipboard]::GetText()
    [Windows.Forms.Clipboard]::Clear()
    if ($copy -notlike '*Keep two pages in view*') { throw 'Tour did not open.' }
    if (($copy -like '*Make Dandy my default*') -ne $Registered) {
        throw 'Default browser offer does not match installed package state.'
    }
    Send-PreviewKey '^w'
    $null = Wait-PreviewTitle 'Dandy on Windows*Personal*Dandy'
    Write-Output "PASS tour checked and dismissed, registered=$Registered"
}

function Test-StartupPromotions {
    # Exercise real AppsFolder activation without suppressing browser prompts.
    # Require a populated accessibility tree, not just an empty FindAll result.
    Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
    $buttons = [Windows.Automation.PropertyCondition]::new(
        [Windows.Automation.AutomationElement]::ControlTypeProperty,
        [Windows.Automation.ControlType]::Button)
    foreach ($sample in 1..3) {
        Start-Sleep -Seconds 2
        $window = Get-PreviewWindow
        if (!$window) { throw 'Lost the installed Dandy window.' }
        $rootElement = [Windows.Automation.AutomationElement]::FromHandle($window)
        $names = @($rootElement.FindAll([Windows.Automation.TreeScope]::Descendants, $buttons) |
            ForEach-Object { $_.Current.Name })
        if ($names -match 'Pin Chromium|Make Chromium .*default') {
            throw 'Unexpected Chromium promotion on installed startup.'
        }
    }
    if (!($names -match 'New tab|Reload|Back|Forward')) {
        throw 'Could not inspect Dandy toolbar buttons.'
    }
    Write-Output 'PASS installed startup without Chromium promotions'
}

function Close-Preview {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    Send-PreviewKey '%{F4}'
    if (!$browser.WaitForExit(90000)) { throw 'Hidden Space kept Dandy running.' }
    Write-Output "Window close to process exit $($timer.ElapsedMilliseconds) ms"
    if ($null -ne $browser.ExitCode -and $browser.ExitCode -ne 0) { throw "Exit code $($browser.ExitCode)" }
    if (Get-ChildItem -LiteralPath $profile -Recurse -File -Filter '*.dmp') {
        throw 'Crash dump found in the test profile.'
    }
    foreach ($folder in 'Default', 'Profile 1') {
        $file = Join-Path $profile "$folder\Preferences"
        $prefs = Get-Content -LiteralPath $file -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($prefs.profile.exit_type -ne 'Normal') { throw "Unclean exit for $folder" }
    }
}

function Invoke-LabPhase($phase, $revision = 2) {
    & (Join-Path $PSScriptRoot 'test-msix.ps1') -Phase $phase -Revision $revision -Fixtures $root -DisposableVM:$DisposableVM
}

function Start-InstalledLab {
    $package = Get-AppxPackage -Name Dandy.BrowserLab
    if (!$package -or $package.Publisher -cne 'CN=Dandy Browser Disposable QA') {
        throw 'Expected disposable lab package'
    }
    $exe = Join-Path $package.InstallLocation 'Dandy\chrome.exe'
    Start-Process explorer.exe -ArgumentList ('shell:AppsFolder\' + $package.PackageFamilyName + '!Dandy')
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 300
        $windows = @(Get-Process chrome -ErrorAction SilentlyContinue |
            Where-Object { $_.MainWindowHandle -ne 0 -and $_.Path -eq $exe })
        if ($windows.Count -eq 1) { return $windows[0] }
    } while ($clock.Elapsed.TotalSeconds -lt 60)
    throw 'Expected one lab window.'
}

if ($PSCmdlet.ParameterSetName -eq 'Lab') {
    $root = (Resolve-Path -LiteralPath $LabFixtures).ProviderPath
    $demo = (Resolve-Path -LiteralPath (Join-Path $root 'demo.html')).ProviderPath
    Invoke-LabPhase Install
    $browser = Start-InstalledLab
    $package = Get-AppxPackage -Name Dandy.BrowserLab
    $profile = Join-Path $env:LOCALAPPDATA "Packages\$($package.PackageFamilyName)\LocalCache\Local\Dandy Browser\User Data"
    $null = Wait-PreviewTitle '*Personal*Dandy'
    Send-PreviewKey '^t'
    [Windows.Forms.Clipboard]::SetText(([Uri]$demo).AbsoluteUri)
    Send-PreviewKey '^v'
    Send-PreviewKey '{ENTER}'
    $null = Wait-PreviewTitle 'Dandy on Windows*Personal*Dandy'
    Send-PreviewKey '^d'
} else {
    $root = (Resolve-Path -LiteralPath $Preview).ProviderPath
    $exe = Join-Path $root 'Dandy\chrome.exe'
    $demo = Join-Path $root 'demo.html'
    if (!(Test-Path -LiteralPath $exe -PathType Leaf) -or !(Test-Path -LiteralPath $demo -PathType Leaf)) {
        throw 'Specify the folder containing the extracted preview and demo.html.'
    }
    & (Join-Path $root 'Checks\Prepare-Sandbox.cmd')
    if ($LASTEXITCODE -ne 0) { throw 'Sandbox setup failed.' }
    $profile = Join-Path $env:TEMP ('Dandy-Desktop-' + [guid]::NewGuid())
    $null = New-Item -ItemType Directory -Path $profile
    $flags = '--no-default-browser-check --user-data-dir="' + $profile + '"'
    $browser = Start-Process -FilePath $exe -ArgumentList ($flags + ' "' + $demo + '"') -PassThru
}
$original = Wait-PreviewTitle 'Dandy on Windows*Personal*Dandy'
Test-WindowFrame
Test-DefaultOffer -Registered ([bool]$LabFixtures)
Send-PreviewKey '^n'
if ((Wait-PreviewTitle 'New tab*Personal*Dandy') -eq $original) { throw 'Missing mirror.' }
Send-PreviewKey '%{F4}'
if ((Wait-PreviewTitle 'Dandy on Windows*Personal*Dandy') -ne $original) { throw 'Original lost.' }
Write-Output 'PASS mirror opened and closed independently'
Send-PreviewKey '^t'
Send-PreviewKey '>new space'
Send-PreviewKey '{ENTER}'
Start-Sleep -Seconds 1
Send-PreviewKey 'Studio'
Send-PreviewKey '{ENTER}'
$null = Wait-PreviewTitle '*Studio*Dandy'
foreach ($round in 1, 2) {
    if ($round -eq 2) {
        if ($LabFixtures) {
            Invoke-LabPhase Upgrade
            Invoke-LabPhase Check
            $browser = Start-InstalledLab
        } else {
            $browser = Start-Process -FilePath $exe -ArgumentList $flags -PassThru
        }
        $null = Wait-PreviewTitle '*Dandy'
        if ($LabFixtures) { Test-StartupPromotions }
    }
    Send-PreviewKey '^%1'
    $null = Wait-PreviewTitle '*Personal*Dandy'
    Send-PreviewKey '^%2'
    $null = Wait-PreviewTitle '*Studio*Dandy'
    Close-Preview
    Write-Output "PASS round $round switched Spaces and exited cleanly"
}
if ($LabFixtures) {
    Invoke-LabPhase Check
    # Some promotions only run after a previous launch of this version.
    $browser = Start-InstalledLab
    $null = Wait-PreviewTitle '*Dandy'
    Test-StartupPromotions
    Close-Preview
    $last = 2
    if ($Recovery) {
        foreach ($last in 3, 4) {
            Invoke-LabPhase Recover $last
            Invoke-LabPhase Check $last
            $browser = Start-InstalledLab
            $null = Wait-PreviewTitle '*Dandy'
            if ($last -eq 4) { Test-StartupPromotions }
            Send-PreviewKey '^%1'
            $null = Wait-PreviewTitle '*Personal*Dandy'
            Send-PreviewKey '^%2'
            $null = Wait-PreviewTitle '*Studio*Dandy'
            Close-Preview
            Invoke-LabPhase Check $last
        }
    }
    Invoke-LabPhase Remove $last
}

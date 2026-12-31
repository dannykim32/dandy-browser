# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
# Run in a disposable, unlocked English Windows desktop with the ZIP extracted.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Preview)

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
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    public static extern int GetWindowText(IntPtr h, StringBuilder text, int size);
}
"@
}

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

function Close-Preview {
    Send-PreviewKey '%{F4}'
    if (!$browser.WaitForExit(90000)) { throw 'Hidden Space kept Dandy running.' }
    if ($browser.ExitCode -ne 0) { throw "Exit code $($browser.ExitCode)" }
    if (Get-ChildItem -LiteralPath $profile -Recurse -File -Filter '*.dmp') {
        throw 'Crash dump found in the test profile.'
    }
    foreach ($folder in 'Default', 'Profile 1') {
        $file = Join-Path $profile "$folder\Preferences"
        $prefs = Get-Content -LiteralPath $file -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($prefs.profile.exit_type -ne 'Normal') { throw "Unclean exit for $folder" }
    }
}

$flags = '--no-default-browser-check --user-data-dir="' + $profile + '"'
$browser = Start-Process -FilePath $exe -ArgumentList ($flags + ' "' + $demo + '"') -PassThru
$original = Wait-PreviewTitle 'Dandy on Windows*Personal*Dandy'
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
        $browser = Start-Process -FilePath $exe -ArgumentList $flags -PassThru
        $null = Wait-PreviewTitle '*Dandy'
    }
    Send-PreviewKey '^%1'
    $null = Wait-PreviewTitle '*Personal*Dandy'
    Send-PreviewKey '^%2'
    $null = Wait-PreviewTitle '*Studio*Dandy'
    Close-Preview
    Write-Output "PASS round $round switched Spaces and exited cleanly"
}

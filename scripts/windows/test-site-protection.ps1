# Copyright 2027 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
# Run on the private unpacked layout as a standard user. No real profiles.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Layout)
$ErrorActionPreference = 'Stop'
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Use a standard user account.'
}
$chrome = (Resolve-Path -LiteralPath (Join-Path $Layout 'Dandy\chrome.exe')).ProviderPath
$temp = Join-Path ([IO.Path]::GetTempPath()) ('DandyTest-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -Type Directory -Path $temp
$profile = Join-Path $temp 'profile'
$netlog = Join-Path $temp 'startup.json'
$process = $null
try {
    # The Windows GUI subsystem can return an empty --dump-dom stream.
    # Check the window a person would see, without enabling remote debugging.
    $flags = @('--no-first-run', '--no-default-browser-check',
               ('--user-data-dir="' + $profile + '"'), ('--log-net-log="' + $netlog + '"'),
               'https://site-warning.dandy.test/')
    $start = [Diagnostics.ProcessStartInfo]::new($chrome, ($flags -join ' '))
    $start.UseShellExecute = $false
    $process = [Diagnostics.Process]::Start($start)
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Milliseconds 300
        $process.Refresh()
        if ($process.HasExited) { throw 'Dandy exited before the warning.' }
        $warning = $process.MainWindowTitle -like '*Possible phishing site*'
    } until ($warning -or $clock.Elapsed.TotalSeconds -ge 60)
    if (!$warning) { throw 'Expected the local warning at the reserved test address.' }
    if (!$process.CloseMainWindow() -or !$process.WaitForExit(60000)) {
        throw 'Test window failed to shut down.'
    }
    if ($process.ExitCode -ne 0) { throw "Dandy returned $($process.ExitCode)" }
    $events = [IO.File]::ReadAllText($netlog)
    if (!$events.Contains('"events"') -or $events.Length -lt 1024) {
        throw 'No usable navigation log.'
    }
    foreach ($hostName in 'dannykim32.github.io','dandy-site-checks.dannykim32.workers.dev') {
        if ($events.Contains($hostName)) { throw "Unexpected startup contact with $hostName" }
    }
    'PASS local test warning and no list or relay request on first navigation'
} finally {
    if ($process -and !$process.HasExited) {
        $process.Kill()
        $process.WaitForExit()
    }
    Remove-Item -Recurse -Force -LiteralPath $temp
}

# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
# Lab packages only. Use a fresh, disposable standard-user VM for each run.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Install','Upgrade','Recover','Check','Remove')][string]$Phase,
    [Parameter(Mandatory)][string]$Fixtures,
    [ValidateSet(2,3,4)][int]$Revision = 2,
    [Parameter(Mandatory)][switch]$DisposableVM
)
$ErrorActionPreference = 'Stop'
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (!$DisposableVM -or $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator) -or
    (Get-Process -Id $PID).SessionId -eq 0) {
    throw 'Use a disposable desktop as a standard user.'
}
if (Get-Process chrome -ErrorAction SilentlyContinue) { throw 'Close all browser processes first.' }
$lab = 'Dandy.BrowserLab'
$publisher = 'CN=Dandy Browser Disposable QA'
$record = Join-Path $env:LOCALAPPDATA 'DandyMSIXTest.json'
$root = (Resolve-Path -LiteralPath $Fixtures).ProviderPath
$old = Join-Path $root 'lab1.msix'
$new = Join-Path $root 'lab2.msix'
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Assert-Fixture($path, $version) {
    $zip = [IO.Compression.ZipFile]::OpenRead($path)
    try {
        $reader = [IO.StreamReader]::new($zip.GetEntry('AppxManifest.xml').Open())
        try { [xml]$manifest = $reader.ReadToEnd() } finally { $reader.Dispose() }
        $id = $manifest.Package.Identity
        if ($id.Name -cne $lab -or $id.Publisher -cne $publisher -or
            $id.Version -ne $version -or $id.ProcessorArchitecture -ne 'x64' -or
            !$zip.GetEntry('AppxSignature.p7x')) {
            throw 'Expected signed x64 test fixtures. Never use a Store package.'
        }
    } finally { $zip.Dispose() }
}
# Compare the actual installed code and resources with the known baseline.
# Manifest version, signature and block map necessarily differ on recovery.
function Assert-Payload($package, $baseline) {
    $prefix = $package.InstallLocation + '\'
    $files = @(Get-ChildItem -LiteralPath ($prefix + 'Dandy') -Recurse -File)
    $zip = [IO.Compression.ZipFile]::OpenRead($baseline)
    $hash = [Security.Cryptography.SHA256]::Create()
    try {
        $entries = @($zip.Entries | Where-Object { $_.FullName -like 'Dandy/*' -and $_.Name })
        if (!$entries.Count -or $entries.Count -ne $files.Count) { throw 'Different payload file count.' }
        foreach ($file in $files) {
            $name = $file.FullName.Substring($prefix.Length).Replace('\','/')
            $entry = $zip.GetEntry($name)
            if (!$entry) { throw "Missing baseline for $name" }
            $stream = $entry.Open()
            try { $expected = [BitConverter]::ToString($hash.ComputeHash($stream)).Replace('-','') }
            finally { $stream.Dispose() }
            if ((Get-FileHash -LiteralPath $file.FullName).Hash -ne $expected) {
                throw "Recovery mismatch for $name"
            }
        }
        "PASS recovered $($files.Count) files from $baseline"
    } finally { $zip.Dispose(); $hash.Dispose() }
}
function Get-Defaults {
    $base = 'HKCU:\Software\Microsoft\Windows\Shell\Associations\UrlAssociations'
    return (@(foreach ($scheme in 'http','https') {
        [string](Get-ItemProperty "$base\$scheme\UserChoice" -ErrorAction SilentlyContinue).ProgId
    }) -join '|')
}
function Confirm-Installed($version) {
    $p = Get-AppxPackage -Name $lab
    if (!$p -or $p.Publisher -cne $publisher -or $p.Version -ne $version -or
        $p.Status -ne 'Ok' -or $p.Architecture -ne 'X64') { throw "Unexpected package state for $version" }
    return $p
}
if ($Phase -eq 'Install') {
    if ((Test-Path $record) -or (Get-AppxPackage -Name $lab)) { throw 'Use a fresh VM.' }
    Assert-Fixture $old '1.0.1.0'
    Assert-Fixture $new '1.0.2.0'
    $defaults = Get-Defaults
    Add-AppxPackage -Path $old
    $app = Confirm-Installed '1.0.1.0'
    @{family=$app.PackageFamilyName; defaults=$defaults; root=$root} |
        ConvertTo-Json | Set-Content -LiteralPath $record -Encoding UTF8
} else {
    $state = Get-Content -LiteralPath $record -Raw | ConvertFrom-Json
    $defaults = $state.defaults
    if ($state.root -ne $root -or (Get-Defaults) -ne $defaults) { throw 'Fixture or default changed.' }
    $current = if ($Phase -eq 'Upgrade') { 1 } elseif ($Phase -eq 'Recover') {
        if ($Revision -lt 3) { throw 'Specify the forward recovery revision.' }
        $Revision - 1
    } else { $Revision }
    $expected = "1.0.$current.0"
    $app = Confirm-Installed $expected
    if ($app.PackageFamilyName -ne $state.family) { throw 'Unexpected package family.' }
    if ($Phase -eq 'Check') {
        $profile = Join-Path $env:LOCALAPPDATA "Packages\$($app.PackageFamilyName)\LocalCache\Local\Dandy Browser\User Data"
        if (Get-ChildItem -LiteralPath $profile -Recurse -File -Filter '*.dmp') {
            throw 'Crash dump found in the test profile.'
        }
        $demo = ([uri](Join-Path $root 'demo.html')).AbsoluteUri
        foreach ($name in 'Default', 'Profile 1') {
            $file = Join-Path $profile "$name\Preferences"
            $prefs = Get-Content -LiteralPath $file -Raw -Encoding UTF8 | ConvertFrom-Json
            if ($prefs.profile.exit_type -ne 'Normal') { throw "Unclean exit for $name" }
            if ($name -eq 'Default') {
                $links = @($prefs.personal.organization.PSObject.Properties |
                    ForEach-Object { $_.Value.nodes } |
                    Where-Object { $_.saved_url -eq $demo -and $_.saved })
                if (!$demo -or !$links.Count) { throw 'Expected a saved pin for the local demo.' }
                'PASS retained demo pin'
            }
            "PASS clean exit for $name"
        }
    } elseif ($Phase -eq 'Recover') {
        $baseline = $Revision - 2
        $reference = Join-Path $root "lab$baseline.msix"
        $repair = Join-Path $root "lab$Revision.msix"
        Assert-Fixture $reference "1.0.$baseline.0"
        Assert-Fixture $repair "1.0.$Revision.0"
        Add-AppxPackage -Path $repair
        $app = Confirm-Installed "1.0.$Revision.0"
        if ($app.PackageFamilyName -ne $state.family) { throw 'Family changed on recovery.' }
        Assert-Payload $app $reference
    } elseif ($Phase -eq 'Upgrade') {
        Assert-Fixture $old '1.0.1.0'
        Assert-Fixture $new '1.0.2.0'
        Add-AppxPackage -Path $new
        $app = Confirm-Installed '1.0.2.0'
        if ($app.PackageFamilyName -ne $state.family) { throw 'Family changed on update.' }
        try {
            Add-AppxPackage -Path $old
            throw 'Downgrade succeeded unexpectedly.'
        } catch {
            if ($_ -notmatch '0x80073D06') { throw }
            'PASS downgrade refused'
        }
        $app = Confirm-Installed '1.0.2.0'
    } else {
        Remove-AppxPackage -Package $app.PackageFullName
        if (Get-AppxPackage -Name $lab) { throw 'Package still installed.' }
        Remove-Item -LiteralPath $record
    }
}
if ((Get-Defaults) -ne $defaults) { throw 'Default browser changed.' }
"PASS $Phase $($app.PackageFullName) defaults $defaults"

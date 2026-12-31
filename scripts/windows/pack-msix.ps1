# Copyright 2026 Dandy Browser Authors.
# SPDX-License-Identifier: MPL-2.0
# Package a reviewed layout. Lab signing and Store submission are separate.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Layout,
    [Parameter(Mandatory)][string]$MakeAppx,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Layout).ProviderPath
$tool = (Resolve-Path -LiteralPath $MakeAppx).ProviderPath
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if ([IO.Path]::GetExtension($destination) -ne '.msix' -or (Test-Path -LiteralPath $destination) -or
    $destination.StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Choose a new .msix file outside the layout.'
}
$signature = Get-AuthenticodeSignature -LiteralPath $tool
if ([IO.Path]::GetFileName($tool) -ne 'makeappx.exe' -or
    $signature.Status -ne 'Valid' -or
    $signature.SignerCertificate.Subject -notmatch '(^|, )O=Microsoft Corporation(,|$)') {
    throw 'Expected the signed Windows SDK MakeAppx tool.'
}
$xml = [xml](Get-Content -LiteralPath (Join-Path $root 'AppxManifest.xml') -Raw -Encoding UTF8)
$id = $xml.Package.Identity
if ($id.ProcessorArchitecture -ne 'x64' -or $xml.Package.Applications.Application.Executable -ne 'Dandy\chrome.exe') {
    throw 'Unexpected application.'
}
foreach ($file in 'Dandy\chrome.exe','Dandy\chrome.dll','Dandy\chrome_elf.dll','Dandy\chrome_renderer.dll',
         'LICENSE','NOTICE.md','licenses\credits.html','Assets\Store.png','Assets\Small.png','Assets\Tile.png') {
    if (!(Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) { throw "Missing $file" }
}
$entries = Get-ChildItem -LiteralPath $root -Force -Recurse
foreach ($item in $entries) {
    if (($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $item.Name -match '(\.(pdb|cmd|bat|ps1|pfx|pem|key|zip|msix)|_test.exe)$') {
        throw "Unexpected package content $($item.Name)"
    }
}
# Compare the actual package to the staged files before exposing the output.
# Only the Windows SDK's two packaging metadata entries may be added.
function Test-Payload([string]$package) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $files = @{}
    foreach ($item in $entries) {
        if (!$item.PSIsContainer) {
            $files.Add($item.FullName.Substring($root.Length + 1), $item)
        }
    }
    $archive = [IO.Compression.ZipFile]::OpenRead($package)
    try {
        foreach ($entry in $archive.Entries) {
            $name = $entry.FullName.Replace('/', '\')
            if ($name -in 'AppxBlockMap.xml','[Content_Types].xml') { continue }
            if (!$files.ContainsKey($name)) { throw "Unexpected package entry $name" }
            $source = $files[$name]
            $stream = $entry.Open()
            try { $hash = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
            finally { $stream.Dispose() }
            if ($hash -ne (Get-FileHash -LiteralPath $source.FullName -Algorithm SHA256).Hash) {
                throw "Content changed in package for $name"
            }
            $files.Remove($name)
        }
        if ($files.Count) { throw "Package is missing $($files.Count) staged files" }
    } finally {
        $archive.Dispose()
    }
}

$tmp = Join-Path (Split-Path -Parent $destination) ("Dandy-" + [guid]::NewGuid() + ".msix")
try {
    & $tool pack /d $root /p $tmp
    if ($LASTEXITCODE -ne 0) { throw "MakeAppx failed ($LASTEXITCODE)" }
    Test-Payload $tmp
    [IO.File]::Move($tmp, $destination)
} finally {
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp }
}
Write-Output "Unsigned package $($id.Name) $($id.Version)"
Get-FileHash -LiteralPath $destination -Algorithm SHA256

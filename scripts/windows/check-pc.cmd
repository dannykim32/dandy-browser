@echo off
rem Copyright 2026 Dandy Browser Authors.
rem SPDX-License-Identifier: MPL-2.0
setlocal
echo Dandy Windows readiness check
echo Read-only. No account details, uploads or installs.
echo.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -Command ^
 "$ErrorActionPreference = 'Stop';" ^
 "$os = Get-CimInstance Win32_OperatingSystem;" ^
 "$cpu = Get-CimInstance Win32_Processor | Select-Object -First 1;" ^
 "$disk = Get-CimInstance Win32_LogicalDisk | Where-Object { $_.DeviceID -eq $env:SystemDrive };" ^
 "$arch = switch ($cpu.Architecture) { 9 {'x64'} 12 {'ARM64'} default {'Other'} };" ^
 "Write-Output ($os.Caption + ' build ' + $os.BuildNumber + ' / ' + $arch + ' / ' + $os.OSArchitecture);" ^
 "Write-Output ('Memory {0:N1} GiB usable, {1} logical processors' -f ($os.TotalVisibleMemorySize / 1MB), $cpu.NumberOfLogicalProcessors);" ^
 "Write-Output ('System disk {0:N0} GiB free, {1}' -f ($disk.FreeSpace / 1GB), $disk.FileSystem);" ^
 "$finder = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe';" ^
 "$cpp = (Test-Path -LiteralPath $finder) -and [bool](& $finder -products '*' -version '[18.0,19.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.ATLMFC -property installationVersion);" ^
 "$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\Include\10.0.28000.0\um\Windows.h';" ^
 "Write-Output ('VS 2026 x64 C++ and MFC/ATL detected = ' + $cpp);" ^
 "Write-Output ('Windows SDK 28000 header detected = ' + (Test-Path -LiteralPath $sdk));"
set "result=%errorlevel%"
echo.
if not "%result%"=="0" echo Check incomplete. Use Settings, System, About instead.
if /i not "%~1"=="--no-pause" pause
exit /b %result%

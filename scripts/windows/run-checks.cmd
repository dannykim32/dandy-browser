@echo off
rem Copyright 2026 Dandy Browser Authors.
rem SPDX-License-Identifier: MPL-2.0
setlocal
set "cpu=%PROCESSOR_ARCHITECTURE%"
if defined PROCESSOR_ARCHITEW6432 set "cpu=%PROCESSOR_ARCHITEW6432%"
set "target="
if /i "%cpu%"=="AMD64" set "target=x64"
if /i "%cpu%"=="ARM64" set "target=arm64"
if not defined target (
    echo These checks require x64 or ARM64 Windows.
    goto failed
)
echo Dandy offline checks for %target%
for %%T in (profile_directory windows_desktop organization_model organization_undo site_protection_list) do (
    echo Running %%T
    "%~dp0%target%\%%T_test.exe"
    if errorlevel 1 goto failed
    if not errorlevel 0 goto failed
)
echo PASS - All Dandy checks completed.
if /i not "%~1"=="--no-pause" pause
exit /b 0
:failed
echo Checks did not complete. If Windows blocked a program, leave protection enabled.
if /i not "%~1"=="--no-pause" pause
exit /b 1

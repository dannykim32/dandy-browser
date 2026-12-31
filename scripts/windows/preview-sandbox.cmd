@echo off
rem Copyright 2026 Dandy Browser Authors.
rem SPDX-License-Identifier: MPL-2.0
setlocal DisableDelayedExpansion
rem A ZIP does not carry the installer ACL. Mirror the two file capabilities
rem from chrome/installer/setup/configure_app_container_sandbox.cc at our pin.
rem Only the runtime gets read/execute. Profiles are always outside this tree.
if not exist "%~dp0..\Dandy\chrome.exe" exit /b 1
"%SystemRoot%\System32\icacls.exe" "%~dp0..\Dandy" /L /grant:r "*S-1-15-3-1024-3424233489-972189580-2057154623-747635277-1604371224-316187997-3786583170-1043257646:(OI)(CI)(RX)" "*S-1-15-3-1024-2302894289-466761758-1166120688-1039016420-2430351297-4240214049-4028510897-3317428798:(OI)(CI)(RX)" >nul
if errorlevel 1 (
    echo Could not set up the sandbox. Extract a fresh copy into a folder you own on NTFS.
    exit /b 1
)
exit /b 0

@echo off
rem Copyright 2026 Dandy Browser Authors.
rem SPDX-License-Identifier: MPL-2.0
setlocal DisableDelayedExpansion
call "%~dp0Checks\Prepare-Sandbox.cmd"
if errorlevel 1 goto failed
set "qa=%TEMP%\Dandy-Visual-%RANDOM%-%RANDOM%"
mkdir "%qa%" || goto failed
echo Using a new test profile in "%qa%"
start "" "%~dp0Dandy\chrome.exe" --user-data-dir="%qa%" --no-default-browser-check "%~dp0demo.html"
if errorlevel 1 goto failed
exit /b 0
:failed
echo Could not start the preview. Leave Windows protections enabled.
pause
exit /b 1

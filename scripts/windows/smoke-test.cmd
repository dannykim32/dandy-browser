@echo off
rem Copyright 2026 Dandy Browser Authors.
rem SPDX-License-Identifier: MPL-2.0
setlocal DisableDelayedExpansion
call "%~dp0Checks\Prepare-Sandbox.cmd"
if errorlevel 1 goto failed
call "%~dp0Checks\Run-Checks.cmd" --no-pause
if errorlevel 1 goto failed
set "qa=%TEMP%\Dandy-QA-%RANDOM%-%RANDOM%"
mkdir "%qa%" || goto failed
set "pages=%~dp0"
set "pages=%pages:\=/%"
echo Temporary test files in "%qa%"
for %%P in (demo second) do (
    "%~dp0Dandy\chrome.exe" --headless --disable-background-networking --no-first-run --no-default-browser-check --user-data-dir="%qa%\profile" --dump-dom "file:///%pages%%%P.html" > "%qa%\%%P.log" 2> "%qa%\%%P.err"
    if errorlevel 1 goto failed
    if not errorlevel 0 goto failed
)
findstr /l /c:"<h1>Dandy on Windows</h1>" "%qa%\demo.log" >nul || goto failed
findstr /l /c:"<h1>Second page</h1>" "%qa%\second.log" >nul || goto failed
echo PASS - Dandy loaded both test pages across two launches.
if /i not "%~1"=="--no-pause" pause
exit /b 0
:failed
echo FAIL - Windows smoke test did not complete. Leave Windows protections on.
if /i not "%~1"=="--no-pause" pause
exit /b 1

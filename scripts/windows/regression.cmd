@echo off
rem Copyright 2026 Dandy Browser Authors.
rem SPDX-License-Identifier: MPL-2.0
setlocal DisableDelayedExpansion
cd /d "%~dp0" || exit /b 1
set "qa=%TEMP%\DandyRegression%RANDOM%-%RANDOM%"
mkdir "%qa%" || exit /b 1
echo Results in "%qa%"
set "stage=sandbox setup"
call Checks\Prepare-Sandbox.cmd || goto failed
set "stage=native checks"
call Checks\Run-Checks.cmd --no-pause || goto failed
set "pages=%~dp0"
set "pages=%pages:\=/%"
for %%P in (first restart) do (
    set "stage=browser %%P"
    echo Starting browser %%P ...
    "Dandy\chrome.exe" --headless --disable-background-networking --no-first-run --no-default-browser-check --user-data-dir="%qa%\profile" --dump-dom "file:///%pages%regression.html?%%P" > "%qa%\%%P.log" 2> "%qa%\%%P.err"
    if errorlevel 1 goto failed
    if not errorlevel 0 goto failed
    findstr /l /c:"Dandy offline browser check" "%qa%\%%P.log" >nul || goto failed
    if "%%P"=="first" (
        findstr /l /c:">DANDY_INITIAL_OK</output>" "%qa%\first.log" >nul || goto failed
    ) else (
        findstr /l /c:">DANDY_RESTART_OK</output>" "%qa%\restart.log" >nul || goto failed
    )
    echo PASS browser %%P
)
echo {"status":"pass","native":5,"browser":2}>"%qa%\result.json"
echo PASS Dandy regression 5 native + 2 browser launches
exit /b 0
:failed
echo {"status":"fail","stage":"%stage%"}>"%qa%\result.json"
echo FAIL %stage%
exit /b 1

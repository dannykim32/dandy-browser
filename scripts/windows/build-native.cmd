@echo off
rem Copyright 2026 Dandy Browser Authors.
rem SPDX-License-Identifier: MPL-2.0
setlocal
set "arch="
if /i "%PROCESSOR_ARCHITECTURE%"=="AMD64" set "arch=x64"
if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" set "arch=arm64"
if not defined arch exit /b 1
if /i not "%~1"=="%arch%" exit /b 1
set "vs="
for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vs=%%I"
if not defined vs (
  echo Visual Studio C++ tools missing
  exit /b 1
)
call "%vs%\Common7\Tools\VsDevCmd.bat" -arch=%arch% -host_arch=%arch% || exit /b 1
pushd "%~dp0..\.." || exit /b 1
set "out=.build\windows\%arch%"
if not exist "%out%" mkdir "%out%" || exit /b 1
set "flags=/nologo /std:c++20 /utf-8 /EHsc /permissive- /Zc:__cplusplus /W4 /I. /Fo%out%\"
cl %flags% tests\windows_desktop_test.cc user32.lib /Fe%out%\windows_desktop_test.exe || goto failed
cl %flags% tests\profile_directory_test.cc /Fe%out%\profile_directory_test.exe || goto failed
cl %flags% tests\organization_model_test.cc personal\organization_model.cc personal\organization_drop.cc /Fe%out%\organization_model_test.exe || goto failed
cl %flags% tests\organization_undo_test.cc personal\organization_model.cc personal\organization_undo.cc /Fe%out%\organization_undo_test.exe || goto failed
cl %flags% tests\site_protection_list_test.cc personal\site_protection_list.cc personal\site_protection_store.cc personal\site_protection_policy.cc /Fe%out%\site_protection_list_test.exe || goto failed
copy /y scripts\windows\run-checks.cmd .build\windows\ >nul || goto failed
call .build\windows\run-checks.cmd --no-pause || goto failed
popd
exit /b 0
:failed
popd
exit /b 1

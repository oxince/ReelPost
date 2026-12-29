@echo off
rem Baut ReelPost.exe mit dem Microsoft-C++-Compiler (Visual Studio 2022 Build Tools oder Community).
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" ( echo Visual Studio wurde nicht gefunden. & exit /b 1 )
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR ( echo Der C++-Compiler von Visual Studio fehlt. & exit /b 1 )
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

cd /d "%~dp0"
if not exist build mkdir build
set IMGUI=third_party\imgui

rc /nologo /fo build\app.res src\app.rc || exit /b 1
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /MP /W3 ^
  /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /DIMGUI_USE_WCHAR32 ^
  /I%IMGUI% /I%IMGUI%\backends /Ithird_party /Fobuild\ /Fe..\ReelPost.exe ^
  src\main.cpp src\app.cpp src\ui.cpp src\engine.cpp src\emoji.cpp src\picker.cpp src\player.cpp ^
  %IMGUI%\imgui.cpp %IMGUI%\imgui_draw.cpp %IMGUI%\imgui_tables.cpp %IMGUI%\imgui_widgets.cpp ^
  %IMGUI%\backends\imgui_impl_win32.cpp %IMGUI%\backends\imgui_impl_dx11.cpp ^
  build\app.res ^
  /link /SUBSYSTEM:WINDOWS /INCREMENTAL:NO d3d11.lib dxgi.lib d3dcompiler.lib dwmapi.lib shell32.lib comdlg32.lib user32.lib gdi32.lib ole32.lib imm32.lib winmm.lib
if errorlevel 1 exit /b 1
echo.
echo Fertig: ..\ReelPost.exe

@echo off
rem Sets up ReelPost once after downloading: checks the requirements, installs the engine packages
rem and builds ReelPost.exe if it is missing. Can be run again at any time.
setlocal
chcp 65001 >nul
cd /d "%~dp0"

where node >nul 2>nul
if errorlevel 1 (
  echo [MISSING] Node.js was not found. Please install version 20.11 or newer: https://nodejs.org
  goto :failed
)
node -e "const [a,b]=process.versions.node.split('.').map(Number);process.exit(a>20||(a===20&&b>=11)?0:1)"
if errorlevel 1 (
  echo [MISSING] Node.js is too old. ReelPost needs version 20.11 or newer: https://nodejs.org
  goto :failed
)
echo [OK] Node.js

where ffmpeg >nul 2>nul
if errorlevel 1 (
  echo [NOTE] ffmpeg is missing. Uploading still works, but without player and thumbnail studio.
  echo        To install it: winget install Gyan.FFmpeg
) else echo [OK] ffmpeg

echo Installing the engine packages ...
pushd engine
call npm ci --no-audit --no-fund
if errorlevel 1 ( popd & echo [ERROR] npm ci failed. & goto :failed )
popd
echo [OK] Engine

node --input-type=module -e "import{findChrome}from'./engine/src/browser.js';findChrome()" >nul 2>nul
if errorlevel 1 (
  echo [NOTE] Google Chrome was not found. ReelPost cannot upload anything without it: https://www.google.com/chrome
) else echo [OK] Google Chrome

if exist ReelPost.exe goto :done
echo Building ReelPost.exe ...
call app\build.bat
if errorlevel 1 (
  echo [ERROR] ReelPost.exe could not be built. This needs Visual Studio 2022 with "Desktop development with C++".
  goto :failed
)

:done
echo.
echo Done. Start ReelPost.exe and sign in under "Konten" - accounts.
if not defined REELPOST_NOPAUSE pause
exit /b 0

:failed
echo.
if not defined REELPOST_NOPAUSE pause
exit /b 1

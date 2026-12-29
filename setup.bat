@echo off
rem Richtet ReelPost nach dem Herunterladen einmal ein: prueft die Voraussetzungen, laedt die Bausteine der Engine
rem und baut ReelPost.exe, falls sie fehlt. Kann jederzeit noch einmal gestartet werden.
setlocal
chcp 65001 >nul
cd /d "%~dp0"

where node >nul 2>nul
if errorlevel 1 (
  echo [FEHLT] Node.js wurde nicht gefunden. Bitte Version 20.11 oder neuer installieren: https://nodejs.org
  goto :fehler
)
node -e "const [a,b]=process.versions.node.split('.').map(Number);process.exit(a>20||(a===20&&b>=11)?0:1)"
if errorlevel 1 (
  echo [FEHLT] Node.js ist zu alt. ReelPost braucht Version 20.11 oder neuer: https://nodejs.org
  goto :fehler
)
echo [OK] Node.js

where ffmpeg >nul 2>nul
if errorlevel 1 (
  echo [HINWEIS] ffmpeg fehlt. Hochladen geht trotzdem, aber ohne Player und Thumbnail-Studio.
  echo           Nachinstallieren: winget install Gyan.FFmpeg
) else echo [OK] ffmpeg

echo Lade die Bausteine der Engine ...
pushd engine
call npm ci --no-audit --no-fund
if errorlevel 1 ( popd & echo [FEHLER] npm ci ist gescheitert. & goto :fehler )
popd
echo [OK] Engine

node --input-type=module -e "import{findChrome}from'./engine/src/browser.js';findChrome()" >nul 2>nul
if errorlevel 1 (
  echo [HINWEIS] Google Chrome wurde nicht gefunden. Ohne Chrome kann ReelPost nichts hochladen: https://www.google.com/chrome
) else echo [OK] Google Chrome

if exist ReelPost.exe goto :fertig
echo Baue ReelPost.exe ...
call app\build.bat
if errorlevel 1 (
  echo [FEHLER] ReelPost.exe konnte nicht gebaut werden. Benoetigt wird Visual Studio 2022 mit "Desktopentwicklung mit C++".
  goto :fehler
)

:fertig
echo.
echo Fertig. ReelPost.exe starten und unter "Konten" anmelden.
if not defined REELPOST_NOPAUSE pause
exit /b 0

:fehler
echo.
if not defined REELPOST_NOPAUSE pause
exit /b 1

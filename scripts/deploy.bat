@echo off
setlocal

set "SCRIPT_DIR=%~dp0"
for %%I in ("%SCRIPT_DIR%..") do set "ROOT=%%~fI"

set "GAME_DIR=%~1"
if "%GAME_DIR%"=="" set "GAME_DIR=%SW_GAME_DIR%"
if "%GAME_DIR%"=="" (
    echo Usage: scripts\deploy.bat "C:\path\to\Star Wolves"   ^(or set SW_GAME_DIR^)
    exit /b 1
)
if not exist "%GAME_DIR%\StarWolves.exe" (
    echo [ERROR] StarWolves.exe not found in "%GAME_DIR%"
    exit /b 1
)

set "CFG=%~2"
if "%CFG%"=="" set "CFG=Release"
set "OUT=%ROOT%\build\%CFG%"
if not exist "%OUT%\sw_mp.dll" set "OUT=%ROOT%\build"

copy /y "%OUT%\sw_mp.dll" "%GAME_DIR%\" >nul || exit /b 1
copy /y "%OUT%\sw_mp_starter.exe" "%GAME_DIR%\" >nul || exit /b 1
xcopy /e /i /y "%ROOT%\mod_data" "%GAME_DIR%\mod_data" >nul || exit /b 1

echo Deployed to "%GAME_DIR%". Run sw_mp_starter.exe twice for a local host/join test.
exit /b 0

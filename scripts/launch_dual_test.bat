@echo off
setlocal

set "SCRIPT_DIR=%~dp0"
for %%I in ("%SCRIPT_DIR%..") do set "ROOT=%%~fI"

set "LAUNCHER=%ROOT%\build\sw_mp_launcher.exe"
set "DLL=%ROOT%\build\sw_mp.dll"

set "GAME_EXE=%~1"
if "%GAME_EXE%"=="" set "GAME_EXE=%SW_GAME_EXE%"

if not exist "%LAUNCHER%" (
    echo [ERROR] Missing "%LAUNCHER%". Run scripts\build.bat first.
    exit /b 1
)
if not exist "%DLL%" (
    echo [ERROR] Missing "%DLL%". Run scripts\build.bat first.
    exit /b 1
)

set "GAME_ARG="
if not "%GAME_EXE%"=="" (
    if not exist "%GAME_EXE%" (
        echo [ERROR] StarWolves.exe not found at "%GAME_EXE%". Pass path as 1st argument.
        exit /b 1
    )
    set "GAME_ARG=--game "%GAME_EXE%""
)

echo === Launching Unified Client #1 (Host: Player1, UDP 27015) ===
start "" "%LAUNCHER%" %GAME_ARG% --dll "%DLL%" --role host --name Player1 --port 27015 --winpos 20,20

timeout /t 1 /nobreak > nul

echo === Launching Unified Client #2 (Client: Player2 -> 127.0.0.1:27015) ===
start "" "%LAUNCHER%" %GAME_ARG% --dll "%DLL%" --role join --name Player2 --ip 127.0.0.1 --port 27015 --winpos 200,80 --delay 1200

echo === Both Clients opened! Configure Hangar ^& Shop, mark READY, and click LAUNCH MISSION ===
exit /b 0

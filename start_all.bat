@echo off
title GameStream Launcher

set ADB=D:\LenovoSoftstore\code-soft\sdk\platform-tools\adb.exe
set EMU=D:\LenovoSoftstore\code-soft\sdk\emulator\emulator.exe
set APK=%USERPROFILE%\.trae-cn\work\6a17859bffb3227e01d1045a\apk_build\app-signed.apk

echo ======================================
echo  GameStream — 一键启动
echo ======================================
echo.

echo [1/3] Restart emulator...
taskkill /F /IM qemu-system-x86_64.exe >nul 2>&1
taskkill /F /IM emulator.exe          >nul 2>&1
timeout /t 3 /nobreak >nul
start "" "%EMU%" -avd Pixel -no-snapshot-load -gpu swiftshader_indirect -no-boot-anim

echo [2/3] Waiting for boot...
:wait
timeout /t 5 /nobreak >nul
%ADB% devices 2>nul | findstr "emulator.*device" >nul
if errorlevel 1 goto wait
echo     Online!

echo [3/3] Launch app + control panel...
%ADB% forward tcp:9999 tcp:9999
%ADB% install -r "%APK%"
start "" python "%~dp0control_panel\main.py"

echo.
echo ======================================
echo  Done! Panel is open.
echo   Transport tab -> Video (JPEG) -> START
echo ======================================
pause

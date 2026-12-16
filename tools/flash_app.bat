@echo off
setlocal
rem Usage: flash_app.bat [COM port, default COM3]
set PORT=%~1
if "%PORT%"=="" set PORT=COM3
echo Flashing Cardputer_FM_Radio_v2.bin to %PORT% at 0x10000 ...
python -m esptool --port %PORT% --chip esp32s3 --baud 921600 write-flash 0x10000 "%~dp0..\firmware\Cardputer_FM_Radio_v2.bin"
if errorlevel 1 (
  echo.
  echo Flash failed. Check: pip install esptool / correct COM port / cable.
) else (
  echo.
  echo Done! The board will reboot.
)
pause
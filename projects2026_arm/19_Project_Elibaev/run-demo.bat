@echo off
REM ============================================================================
REM  Apple Catch - the demo on Windows, in one go
REM
REM  1. builds Main.elf (build.bat);
REM  2. opens VS Code on this folder with three Chromium switches.  Without
REM     them Wokwi in VS Code slows to a few per cent as soon as its window is
REM     covered - by the station in full screen, say.  VS Code must be CLOSED
REM     first: a running VS Code ignores new switches.  Do not minimise it.
REM  3. waits for you to start Wokwi (F1, then Wokwi: Start Simulator);
REM  4. opens the station (the OLED large, keys a / b / arrows / s).
REM ============================================================================
tasklist /FI "IMAGENAME eq Code.exe" 2>nul | find /I "Code.exe" >nul
if not errorlevel 1 (
    echo VS Code is running.  Close it first, then run this again.
    pause
    exit /b 1
)

call "%~dp0build.bat"
if errorlevel 1 (
    echo Build failed - see the messages above.
    pause
    exit /b 1
)

call code --disable-renderer-backgrounding --disable-background-timer-throttling --disable-backgrounding-occluded-windows "%~dp0."

echo.
echo  In VS Code: F1, type  Wokwi: Start Simulator , Enter.
echo  When the board shows APPLE CATCH, come back here and
pause

cd /d "%~dp0..\.."
start "Apple Catch station" uv run tools\station\station.py --view apples

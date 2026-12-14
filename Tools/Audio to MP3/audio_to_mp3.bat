@echo off
rem Drag one or more .opus, .ogg or .m4a files onto this file to convert them to .mp3.
rem The .mp3 files are saved in this same folder.
rem Requires Python 3 and ffmpeg on your PATH.

if "%~1"=="" goto usage

rem One python run for the whole drop: the script handles the batch and keeps the
rem window open at the end (it waits for Enter), so there is no pause here unless
rem python itself is missing (errorlevel 9009), which would close it instantly.
python "%~dp0audio_to_mp3.py" %*
if errorlevel 9009 (
  echo.
  echo Python 3 was not found on PATH. Install it from https://www.python.org/downloads/
  pause
)
exit /b %errorlevel%

:usage
echo Drag one or more .opus, .ogg or .m4a files onto this file to convert them to .mp3.
echo The .mp3 files are saved in this folder.
pause
exit /b 0
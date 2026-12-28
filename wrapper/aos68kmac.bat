@echo off
rem Opens the window of wrapper.py with the first Python 3.7 or later that has tkinter with Tk 8.6 or later (Windows).
rem Such a Python answers the first line with 7; a name that is not found gives another number.
for %%P in ("py -3" python python3) do (
    %%~P -I -B -c "import sys, tkinter; sys.exit(7 if sys.version_info >= (3, 7) and tkinter.TkVersion >= 8.6 else 1)" >nul 2>nul
    if errorlevel 7 if not errorlevel 8 (
        %%~P -I -B "%~dp0wrapper.py" window || pause
        exit /b
    )
)
echo Not found: a Python 3.7 or later with tkinter and Tk 8.6 or later (from python.org)
pause

@echo off
rem Opens the window of aosmac.py with the first Python 3.7 or later that has tkinter with Tk 8.6 or later (Windows).
for %%P in ("py -3" python python3) do (
    %%~P -I -B -c "import sys, tkinter; sys.exit(sys.version_info < (3, 7) or tkinter.TkVersion < 8.6)" >nul 2>nul
    if not errorlevel 1 (
        %%~P -I -B "%~dp0aosmac.py" window || pause
        exit /b
    )
)
echo Not found: a Python 3.7 or later with tkinter and Tk 8.6 or later (from python.org)
pause

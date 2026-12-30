@echo off
rem Makes dist\SpudBuilder.exe on this PC, with the same steps as GitHub.
rem Run "bash build.sh" first, then double-click this file.
setlocal
cd /d "%~dp0"

if not exist app\spud.3dsx goto no_program

set "FINDPY=py -3"
%FINDPY% -c "import sys, tkinter, venv; sys.exit(sys.platform != 'win32')" >nul 2>&1
if not errorlevel 1 goto have_python
set "FINDPY=python"
%FINDPY% -c "import sys, tkinter, venv; sys.exit(sys.platform != 'win32')" >nul 2>&1
if errorlevel 1 goto no_python

:have_python
echo 1 of 4: running the self-checks
%FINDPY% -B tests.py
if errorlevel 1 goto failed

echo 2 of 4: getting the packing tool. This is slow the first time.
if not exist build\python\Scripts\python.exe %FINDPY% -m venv build\python
if errorlevel 1 goto failed
build\python\Scripts\python.exe -m pip install --quiet --disable-pip-version-check pyinstaller==6.22.3
if errorlevel 1 goto failed

echo 3 of 4: packing everything into one file
if not exist payload mkdir payload
copy /y app\spud.3dsx payload\ >nul
if errorlevel 1 goto failed
copy /y shortcut\spud.cia payload\ >nul
if errorlevel 1 goto failed
>payload\version.txt echo made on this PC, %DATE%
build\python\Scripts\python.exe -m PyInstaller --noconfirm --log-level WARN --onefile --windowed --name SpudBuilder --add-data "payload;payload" --add-data "settings.ini;." builder.py
if errorlevel 1 goto failed

echo 4 of 4: trying the finished program
if exist build\check.txt del build\check.txt
start "" /wait dist\SpudBuilder.exe --check build\check.txt
set "RESULT=%ERRORLEVEL%"
if exist build\check.txt type build\check.txt
if not "%RESULT%"=="0" goto failed

echo.
echo Done. Your program is dist\SpudBuilder.exe
pause
exit /b 0

:no_program
echo There is no app\spud.3dsx yet. Run "bash build.sh" first, then try again.
pause
exit /b 1

:no_python
echo Windows Python isn't installed yet. The one in MSYS2 can't make an exe.
echo Open a Command Prompt, run this, then double-click this file again:
echo     winget install Python.Python.3.13
pause
exit /b 1

:failed
echo.
echo That didn't work. Copy the text above into the chat.
pause
exit /b 1

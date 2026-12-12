@echo off
REM Starts the local composition service. The game runs this too (RecipeServiceExecutable), and so can you.
REM Works from the project (Tools\intent_model) and from a packaged build, which ships this folder next to the exe.
cd /d "%~dp0"

REM Python: the project's venv, then a venv beside this file, then the one setup_service.bat put in the user's profile,
REM then Python 3.12 from the py launcher, then python on PATH.
set "PY="
if exist "..\..\.venv\Scripts\python.exe" set "PY=..\..\.venv\Scripts\python.exe"
if not defined PY if exist ".venv\Scripts\python.exe" set "PY=.venv\Scripts\python.exe"
if not defined PY if exist "%LOCALAPPDATA%\WishCraft\intent_service\.venv\Scripts\python.exe" set "PY=%LOCALAPPDATA%\WishCraft\intent_service\.venv\Scripts\python.exe"
if not defined PY (
    py -3.12 -c "import sys" >nul 2>&1
    if not errorlevel 1 set "PY=py -3.12"
)
if not defined PY set "PY=python"

REM Log: the project's Saved folder when there is one, else logs\ beside this file, else the user's profile.
set "LOG=..\..\Saved\intent_service.log"
if not exist "..\..\Saved\" (
    if not exist "logs\" mkdir "logs" 2>nul
    if exist "logs\" (
        set "LOG=logs\intent_service.log"
    ) else (
        if not exist "%LOCALAPPDATA%\WishCraft\intent_service\logs" mkdir "%LOCALAPPDATA%\WishCraft\intent_service\logs" 2>nul
        set "LOG=%LOCALAPPDATA%\WishCraft\intent_service\logs\intent_service.log"
    )
)

%PY% -u -m uvicorn serve:app --host 127.0.0.1 --port 8077 >> "%LOG%" 2>&1

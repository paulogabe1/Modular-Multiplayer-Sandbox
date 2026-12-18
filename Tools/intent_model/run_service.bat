@echo off
REM Starts the local composition service. The game runs this too (RecipeServiceExecutable), and so can you.
REM Works from the project (Tools\intent_model) and from a packaged build, which ships this folder next to the exe.
cd /d "%~dp0"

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

REM Python: the project's venv, then a venv beside this file, then the one setup_service.bat put in the user's
REM profile, then Python 3.12 from the py launcher, then python on PATH. Every candidate has to import what
REM serve.py needs, not merely exist: a Python without torch starts uvicorn and dies on "No module named 'torch'",
REM which reads like the service crashed rather than like this machine was never set up.
set "PY="
call :probe "..\..\.venv\Scripts\python.exe"
call :probe ".venv\Scripts\python.exe"
call :probe "%LOCALAPPDATA%\WishCraft\intent_service\.venv\Scripts\python.exe"
if not defined PY call :probe_launcher py -3.12
if not defined PY call :probe_launcher python

if not defined PY (
    echo [%DATE% %TIME%] no Python with torch, fastapi and uvicorn was found >> "%LOG%"
    echo ERROR: no Python with the service packages was found.
    echo Run "Setup Model Service.bat" once on this machine, then start the game again.
    exit /b 1
)

echo [%DATE% %TIME%] service python: %PY% >> "%LOG%"
%PY% -u -m uvicorn serve:app --host 127.0.0.1 --port 8077 >> "%LOG%" 2>&1
exit /b %ERRORLEVEL%

REM Answers by setting PY. Nothing is printed: this runs from the game, which owns no console to print to.
:probe
if defined PY exit /b 0
if not exist "%~1" exit /b 0
"%~1" -c "import torch, fastapi, uvicorn" >nul 2>&1
if not errorlevel 1 set "PY=%~1"
exit /b 0

:probe_launcher
if defined PY exit /b 0
%~1 %2 -c "import torch, fastapi, uvicorn" >nul 2>&1
if not errorlevel 1 set "PY=%~1 %2"
exit /b 0

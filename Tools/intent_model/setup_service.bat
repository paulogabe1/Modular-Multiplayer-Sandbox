@echo off
setlocal EnableExtensions
cd /d "%~dp0"
title WishCraft intent service setup

REM --silent is for an installer: no pause at the end, so a hidden window cannot hang on a prompt.
set "SILENT="
if /i "%~1"=="--silent" set "SILENT=1"

echo WishCraft - intent service setup
echo.
echo This installs Python 3.12 and the service packages into your user profile,
echo so the game folder stays portable and is never modified.
echo The first run downloads a few hundred MB and needs internet access.
echo.

set "PY="
if exist ".venv\Scripts\python.exe" set "PY=.venv\Scripts\python.exe"
if not defined PY if exist "..\..\.venv\Scripts\python.exe" set "PY=..\..\.venv\Scripts\python.exe"
if not defined PY if exist "%LOCALAPPDATA%\WishCraft\intent_service\.venv\Scripts\python.exe" set "PY=%LOCALAPPDATA%\WishCraft\intent_service\.venv\Scripts\python.exe"

if defined PY (
    %PY% -c "import torch, fastapi, uvicorn" >nul 2>&1
    if not errorlevel 1 (
        echo Packages already installed.
        goto :health
    )
)

set "UV="
where uv >nul 2>&1 && set "UV=uv"
if not defined UV if exist "uv.exe" set "UV=%~dp0uv.exe"
if not defined UV (
    echo Downloading uv...
    powershell -NoProfile -ExecutionPolicy Bypass -Command "[Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; $ErrorActionPreference='Stop'; Invoke-WebRequest -Uri 'https://github.com/astral-sh/uv/releases/latest/download/uv-x86_64-pc-windows-msvc.zip' -OutFile 'uv.zip'; Expand-Archive -Path 'uv.zip' -DestinationPath '.uvtmp' -Force; Remove-Item 'uv.zip' -Force; Copy-Item '.uvtmp\uv.exe' 'uv.exe' -Force; Remove-Item '.uvtmp' -Recurse -Force"
    if errorlevel 1 (
        echo ERROR: could not download uv. Check the internet connection and try again.
          if not defined SILENT pause
        exit /b 1
    )
    set "UV=%~dp0uv.exe"
)

  REM The environment lives in the user profile, never beside the game, so a copied build stays self-contained.
  set "VENV=%LOCALAPPDATA%\WishCraft\intent_service\.venv"
  if exist "%VENV%\Scripts\python.exe" goto :havevenv

  echo Creating the service environment with Python 3.12...
  if not exist "%LOCALAPPDATA%\WishCraft\intent_service" mkdir "%LOCALAPPDATA%\WishCraft\intent_service" 2>nul
  "%UV%" venv --python 3.12 "%VENV%"
  if errorlevel 1 goto :venvfail

  :havevenv
  set "PY=%VENV%\Scripts\python.exe"
  
echo Installing packages. This can take a few minutes...
"%UV%" pip install --python "%PY%" -r requirements.txt
if errorlevel 1 goto :pipfail

%PY% -c "import torch, fastapi, uvicorn" >nul 2>&1
if errorlevel 1 goto :pipfail

:health
echo.
echo Starting the service once to check it...
powershell -NoProfile -ExecutionPolicy Bypass -Command "$p = Start-Process -FilePath '%~dp0run_service.bat' -WorkingDirectory '%~dp0' -WindowStyle Hidden -PassThru; $ok = $false; for ($i = 0; $i -lt 30; $i++) { Start-Sleep -Seconds 3; try { $r = Invoke-RestMethod -Uri 'http://127.0.0.1:8077/health' -TimeoutSec 5; $ok = $true; break } catch { } }; if ($ok) { Write-Host ('  healthy: ' + $r.status + ', recipe words ' + $r.recipe_vocab_words); exit 0 } else { Write-Host '  no answer on port 8077'; exit 1 }"
if errorlevel 1 goto :healthfail

powershell -NoProfile -ExecutionPolicy Bypass -Command "$c = Get-NetTCPConnection -LocalPort 8077 -State Listen -ErrorAction SilentlyContinue; if ($c) { Stop-Process -Id $c.OwningProcess -Force -ErrorAction SilentlyContinue }"
echo.
echo Setup complete. The host can now use the model service.
exit /b 0

:venvfail
echo ERROR: could not create the Python environment.
if not defined SILENT pause
exit /b 1

:pipfail
echo ERROR: the packages did not install. See the messages above.
if not defined SILENT pause
exit /b 1

:healthfail
powershell -NoProfile -ExecutionPolicy Bypass -Command "$c = Get-NetTCPConnection -LocalPort 8077 -State Listen -ErrorAction SilentlyContinue; if ($c) { Stop-Process -Id $c.OwningProcess -Force -ErrorAction SilentlyContinue }"
echo ERROR: the service did not answer on http://127.0.0.1:8077/health.
echo Check logs\intent_service.log (or the project's Saved\intent_service.log).
if not defined SILENT pause
exit /b 1

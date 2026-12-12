@echo off
setlocal
REM WishCraft - model service setup.
REM
REM Run this once on a PC that has not set the service up yet. It installs Python 3.12 and the
REM service packages into %LOCALAPPDATA%\WishCraft\intent_service, then starts the service once to
REM check it answers. The game folder is never modified, so a copied build stays portable.
REM
REM Pass --silent to run it without any prompt (for a script or an unattended setup).

call "%~dp0Tools\intent_model\setup_service.bat" %*
set "RC=%ERRORLEVEL%"

if /i "%~1"=="--silent" exit /b %RC%

echo.
if "%RC%"=="0" (
    echo Setup finished. You can start the game now.
) else (
    echo Setup did not finish; see the messages above.
)
pause
exit /b %RC%

@echo off
REM Starts the local composition service. The editor runs this too (RecipeServiceExecutable), and so can you.
REM Logs to Saved\intent_service.log.
cd /d "%~dp0"
"..\..\.venv\Scripts\python.exe" -u -m uvicorn serve:app --host 127.0.0.1 --port 8077 >> "..\..\Saved\intent_service.log" 2>&1

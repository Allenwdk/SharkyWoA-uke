@echo off
python "%~dp0generate_payload.py" %*
exit /b %errorlevel%

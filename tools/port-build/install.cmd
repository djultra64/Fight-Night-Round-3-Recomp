@echo off
rem Work by djultra64.
setlocal DisableDelayedExpansion
"%~dp0fnr3-launcher.exe" --install %*
set "result=%errorlevel%"
if not "%~1"=="" exit /b %result%
if defined RECOMPLAUNCHER_DATA exit /b %result%
if "%RECOMPLAUNCHER%"=="1" exit /b %result%
pause
exit /b %result%

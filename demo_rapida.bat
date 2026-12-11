@echo off
rem Demonstracao completa sem pausas.
cd /d "%~dp0"
if not exist "%~dp0bin\demo.exe" call "%~dp0compilar.bat" || goto :fim
"%~dp0bin\demo.exe" %*
:fim
echo.
pause

@echo off
rem Demonstracao para a apresentacao: pausa entre os casos (ENTER para seguir).
cd /d "%~dp0"
if not exist "%~dp0bin\demo.exe" call "%~dp0compilar.bat" || goto :fim
"%~dp0bin\demo.exe" --pausar %*
:fim
echo.
pause

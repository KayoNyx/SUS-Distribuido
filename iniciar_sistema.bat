@echo off
rem Sobe o sistema (23 processos), distribui o mes 1 e deixa no ar para uso manual
rem com bin\cidadao.exe e bin\painel.exe em OUTRA janela.
cd /d "%~dp0"
if not exist "%~dp0bin\demo.exe" call "%~dp0compilar.bat" || goto :fim
"%~dp0bin\demo.exe" --subir
:fim

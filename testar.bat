@echo off
rem Roda os testes unitarios e depois a demo completa como teste de integracao.
rem Feche a demo antes: a demo do teste usa as mesmas portas (config\rede.conf).
cd /d "%~dp0"
call "%~dp0compilar.bat" || goto :falhou
echo.
"%~dp0bin\testes.exe" || goto :falhou
echo.
echo ==== Teste de integracao (23 processos) ====
"%~dp0bin\demo.exe" --quieto || goto :falhou
echo.
echo TUDO CERTO: testes unitarios e de integracao passaram.
if "%1"=="" pause
exit /b 0
:falhou
echo.
echo ALGUM TESTE FALHOU.
if "%1"=="" pause
exit /b 1

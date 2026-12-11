@echo off
rem =====================================================================
rem  Compila todo o projeto (Windows + GCC MinGW-w64).
rem  Gera os programas na pasta bin\
rem =====================================================================
setlocal EnableDelayedExpansion
cd /d "%~dp0"

rem --- encontra o gcc (no PATH ou na instalacao do winget/WinLibs) ---
where gcc >nul 2>nul
if errorlevel 1 (
    for /d %%D in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*") do (
        if exist "%%D\mingw64\bin\gcc.exe" set "PATH=%%D\mingw64\bin;!PATH!"
    )
)
where gcc >nul 2>nul
if errorlevel 1 (
    echo [ERRO] Compilador gcc nao encontrado.
    echo        Instale com:  winget install BrechtSanders.WinLibs.POSIX.UCRT
    exit /b 1
)

if not exist bin mkdir bin
if not exist obj mkdir obj

set "CFLAGS=-std=gnu11 -O2 -Wall -Wextra -Isrc -D__USE_MINGW_ANSI_STDIO=1"
set "LIBS=-static -pthread -lws2_32"

echo Compilando modulos comuns...
set "OBJS="
for %%F in (src\comum\*.c) do (
    gcc %CFLAGS% -c "%%F" -o "obj\%%~nF.o" || goto :erro
    set "OBJS=!OBJS! obj\%%~nF.o"
)

for %%P in (federal estado municipio cidadao painel demo) do (
    echo Gerando bin\%%P.exe
    gcc %CFLAGS% "src\%%P.c" !OBJS! -o "bin\%%P.exe" %LIBS% || goto :erro
)
echo Gerando bin\testes.exe
gcc %CFLAGS% tests\testes.c !OBJS! -o bin\testes.exe %LIBS% || goto :erro

echo.
echo Compilado com sucesso. Programas em bin\
exit /b 0

:erro
echo.
echo [ERRO] A compilacao falhou.
exit /b 1

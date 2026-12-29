@echo off
setlocal
cd /d "%~dp0"

REM Crea la musica dinamica de PS2 y Wii a partir de tu main.pak (o mainmusic.mo3).
REM Uso:  build music.bat "ruta\main.pak" "ruta\carpeta sounds"
REM No hace falta si armas main.pak con tools\build_pak.py: ya los mete adentro.
REM Los .pvzb van en la carpeta sounds del pendrive, junto al ELF.
if "%~2"=="" (
    echo Uso: "%~nx0" "ruta\main.pak" "carpeta de salida"
    exit /b 2
)
set "CMAKE_EXE=C:\Program Files\CMake\bin\cmake.exe"
if not exist "%CMAKE_EXE%" (
    echo ERROR: Native Windows CMake was not found at "%CMAKE_EXE%".
    exit /b 1
)

"%CMAKE_EXE%" -S tools\musicbank -B build\musicbank
if errorlevel 1 exit /b 1
"%CMAKE_EXE%" --build build\musicbank --config Release
if errorlevel 1 exit /b 1

set "TOOL=build\musicbank\Release\musicbank.exe"
if not exist "%TOOL%" set "TOOL=build\musicbank\musicbank.exe"
if not exist "%~2" mkdir "%~2"
"%TOOL%" %*
if errorlevel 1 exit /b 1

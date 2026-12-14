@echo off
rem Compila y ejecuta las pruebas unitarias (Catch2). Tarda unos minutos.
setlocal EnableExtensions
cd /d "%~dp0"

set "GXXDIR="
where g++ >nul 2>nul && goto :have_gxx
if exist "%ProgramFiles(x86)%\Embarcadero\Dev-Cpp\TDM-GCC-64\bin\g++.exe" set "GXXDIR=%ProgramFiles(x86)%\Embarcadero\Dev-Cpp\TDM-GCC-64\bin"
if exist "%ProgramFiles%\Embarcadero\Dev-Cpp\TDM-GCC-64\bin\g++.exe" set "GXXDIR=%ProgramFiles%\Embarcadero\Dev-Cpp\TDM-GCC-64\bin"
if exist "C:\Dev-Cpp\TDM-GCC-64\bin\g++.exe" set "GXXDIR=C:\Dev-Cpp\TDM-GCC-64\bin"
if exist "%ProgramFiles(x86)%\Embarcadero\Dev-Cpp\MinGW64\bin\g++.exe" set "GXXDIR=%ProgramFiles(x86)%\Embarcadero\Dev-Cpp\MinGW64\bin"
if exist "%ProgramFiles%\Embarcadero\Dev-Cpp\MinGW64\bin\g++.exe" set "GXXDIR=%ProgramFiles%\Embarcadero\Dev-Cpp\MinGW64\bin"
if not defined GXXDIR goto :no_gxx
set "PATH=%GXXDIR%;%PATH%"
:have_gxx

echo Compilando jq_tests.exe (Catch2 es pesado: paciencia, 2 a 4 minutos)...
g++ -std=c++17 -O1 -Isrc -Ithird_party ^
  tests\test_main.cpp tests\test_sha256.cpp tests\test_job_types.cpp ^
  tests\test_journal.cpp tests\test_job_manager.cpp tests\test_api.cpp ^
  src\job.cpp src\logger.cpp src\sha256.cpp src\job_types.cpp src\journal.cpp ^
  src\job_manager.cpp src\api_server.cpp src\config.cpp ^
  -o jq_tests.exe -static -pthread -lws2_32 -lwsock32
if errorlevel 1 goto :failed

echo.
jq_tests.exe
exit /b %errorlevel%

:no_gxx
echo ERROR: no se encontro g++ (ver README.md).
exit /b 1
:failed
echo ERROR de compilacion de las pruebas.
exit /b 1

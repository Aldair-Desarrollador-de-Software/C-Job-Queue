@echo off
rem ============================================================
rem  Compila el servicio con el g++ de Embarcadero Dev-C++ (MinGW)
rem  Resultado: jobqueued.exe en esta misma carpeta
rem ============================================================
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

echo Compilador:
g++ --version | findstr /R "g++"
g++ -v 2>&1 | findstr /C:"Thread model"
echo.
echo Compilando jobqueued.exe (puede tardar 1 a 2 minutos)...

g++ -std=c++17 -O2 -Wall -Wextra -Isrc -Ithird_party ^
  src\main.cpp src\job.cpp src\logger.cpp src\sha256.cpp src\job_types.cpp ^
  src\journal.cpp src\job_manager.cpp src\api_server.cpp src\config.cpp ^
  -o jobqueued.exe -static -pthread -lws2_32 -lwsock32
if errorlevel 1 goto :failed

echo.
echo ==== LISTO ====  Ejecuta run.bat   (o:  jobqueued.exe --help)
exit /b 0

:no_gxx
echo ERROR: no se encontro g++. Instala Embarcadero Dev-C++ o agrega su carpeta
echo        TDM-GCC-64\bin al PATH. Ver README.md, seccion "Solucion de problemas".
exit /b 1

:failed
echo.
echo ERROR de compilacion. Si el mensaje dice que 'thread' no es miembro de 'std',
echo tu MinGW usa hilos "win32": ver README.md, seccion "Solucion de problemas".
exit /b 1

@echo off
cd /d "%~dp0"
if not exist jobqueued.exe (
  echo Primero compila el proyecto: build_windows.bat  o  abre JobQueue.dev en Dev-C++
  pause
  exit /b 1
)
start "" "http://127.0.0.1:8080/"
jobqueued.exe %*
pause

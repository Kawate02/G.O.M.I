@echo off
rem Builds the engine and the sample project, then opens the boss fight sample (ASCII only).
rem Extra arguments are passed to GomiEngine.exe.
setlocal
title G.O.M.I boss fight sample
set "CMAKE=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "ROOT=%~dp0."
set "LOG=%~dp0build\start-log.txt"

if not exist "%CMAKE%" (
  echo Visual Studio 2022 CMake was not found:
  echo   "%CMAKE%"
  pause
  exit /b 1
)
if not exist "%~dp0build" mkdir "%~dp0build"
if not exist "%~dp0build\CMakeCache.txt" (
  echo Preparing the build. The first time takes a few minutes...
  "%CMAKE%" -S "%ROOT%" -B "%~dp0build" -G "Visual Studio 17 2022" -A x64 > "%LOG%" 2>&1
  if errorlevel 1 goto failed
)
echo Building...
"%CMAKE%" --build "%~dp0build" --config Debug --parallel --target GomiEngine DemoGame > "%LOG%" 2>&1
if errorlevel 1 goto failed

echo.
echo   A / D : walk
echo   J     : attack
echo   K     : dodge
echo   L     : parry
echo.
echo   Orange boss = an attack is coming.
echo   HP 0 = the next loop starts from the beginning.
echo   Close the game window to quit.
echo.
cd /d "%~dp0build\Debug"
"%~dp0build\Debug\GomiEngine.exe" --project "%~dp0samples\Demo" --world Boss %*
if errorlevel 1 (
  echo.
  echo The game stopped with an error. See the lines above.
  pause
  exit /b 1
)
exit /b 0

:failed
echo.
echo Build failed. If the game is already open, close it and try again.
echo Log: "%LOG%"
pause
exit /b 1

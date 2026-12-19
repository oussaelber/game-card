@echo off
setlocal EnableExtensions
chcp 65001 >nul

rem run_tests.bat - build and run the project's self-tests.
rem Usage: tests\run_tests.bat [nopause]
rem Runs from any working dir; it switches to the project root.

set "ROOT=%~dp0.."
pushd "%ROOT%" >nul
if errorlevel 1 (
  echo FAIL - could not change to project root
  exit /b 1
)

set "FAILED=0"

echo === BUILD game.exe ===
g++ -std=c++17 -Wall -Wextra src/main.cpp -o game.exe
if errorlevel 1 (
  echo FAIL - game.exe build failed
  set "FAILED=1"
  goto :smoke_skip_build
)

echo === BUILD tests.exe ===
g++ -std=c++17 -Wall -Wextra -I src tests/run_tests.cpp -o tests.exe
if errorlevel 1 (
  echo FAIL - tests.exe build failed
  set "FAILED=1"
  goto :after_tests
)

echo === RUN tests.exe ===
tests.exe
if errorlevel 1 (
  echo FAIL - tests.exe reported failures
  set "FAILED=1"
)

:after_tests
echo === RUN smoke.ps1 ===
powershell -ExecutionPolicy Bypass -NoProfile -File tests\smoke.ps1
if errorlevel 1 (
  echo FAIL - smoke.ps1 reported failures
  set "FAILED=1"
)

:smoke_skip_build

rem Cleanup temp files created by this script (none besides build outputs; keep tests.exe/game.exe as build outputs)
rem tests.exe is a build output; do not delete unless asked. No other temp files.

if "%FAILED%"=="0" (
  echo.
  echo ALL TESTS PASSED
  popd >nul
  if /I not "%~1"=="nopause" pause
  exit /b 0
) else (
  echo.
  echo TESTS FAILED
  popd >nul
  if /I not "%~1"=="nopause" pause
  exit /b 1
)
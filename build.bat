@echo off
rem Windows Release 编译。Linux / HI3511C 在 WSL 里用 build.sh。
setlocal
cd /d "%~dp0"
if /I "%~1"=="linux" (
  echo Linux 请在 WSL 中执行 ./build.sh linux
  exit /b 1
)
if /I "%~1"=="hi3511c" (
  echo HI3511C 请在 WSL 中执行 ./build.sh hi3511c
  exit /b 1
)
if "%~1"=="" (set CFG=Release) else (set CFG=%~1)
if not exist build mkdir build
pushd build

cmake .. -DCMAKE_BUILD_TYPE=%CFG%
if errorlevel 1 goto fail

cmake --build . --config %CFG% --target sipCoreSample
if errorlevel 1 goto fail

popd
exit /b 0

:fail
set code=%ERRORLEVEL%
popd
exit /b %code%

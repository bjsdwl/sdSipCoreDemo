@echo off
setlocal
cd /d "%~dp0"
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

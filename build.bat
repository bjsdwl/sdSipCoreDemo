@echo off
rem Windows：在已打开的 VS 命令行里执行。Linux / HI3511C 用 build.sh。
cd /d "%~dp0"
cl /nologo /O2 /utf-8 /I include sample\sipCoreSample.c /Fe:windows\bin\sdSipCoreDemo.exe /link /LIBPATH:windows\lib sdsipcore.lib sd_os.lib
if errorlevel 1 exit /b 1
exit /b 0

@echo off
echo Building ShutterTesterApp...
set PATH=c:\Qt\6.11.0\mingw_64\bin;%PATH%;c:\Qt\Tools\Ninja;c:\Qt\Tools\mingw1310_64\bin
cmake --build build --config Debug --target all
if %errorlevel%==0 (
    echo Build succeeded!
) else (
    echo Build failed!
)
pause

@echo off
setlocal
set "QT_ROOT=C:\Qt\6.11.0\mingw_64"
call "%QT_ROOT%\bin\qtenv2.bat"
set "PATH=C:\Qt\Tools\Ninja;%PATH%"
cd /d "%~dp0\.."
if not exist "build\CMakeCache.txt" (
    echo Configuring build directory...
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="%QT_ROOT%" || exit /b 1
)
cmake --build build --config Release --target all

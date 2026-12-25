@echo off
echo Build with clean PATH...
set PATH=C:\Qt\6.11.0\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;C:\Program Files\CMake\bin;C:\Windows\system32;C:\Windows;C:\Windows\System32\Wbem
cd /d "%~dp0"
cmake --build build --config Debug --target all
pause

@echo off
rem Builds and runs the offline flight-math checks.
setlocal
set HERE=%~dp0
set OUT=%HERE%..\build\test
call "%HERE%..\..\common\build\setup.cmd" || exit /b 1
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /O2 /EHa /std:c++20 /W3 /Fo"%OUT%\\" /Fe"%OUT%\flight_test.exe" "%HERE%flight_test.cpp" "%HERE%..\src\flight.cpp" "%HERE%..\src\idlecam.cpp" || exit /b 1
"%OUT%\flight_test.exe" "%OUT%\curves.csv"

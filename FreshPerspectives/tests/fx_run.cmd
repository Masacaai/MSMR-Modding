@echo off
rem Builds and runs the offline screen-effect check:  tests\fx_run.cmd <picture 1280x720 raw RGBA> <output folder>
setlocal
set HERE=%~dp0
set OUT=%HERE%..\build\test
call "%HERE%..\..\common\build\setup.cmd" || exit /b 1
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /O2 /MT /EHa /std:c++20 /W3 /DNOMINMAX /I"%VCP%\include" /Fo"%OUT%\\" /Fe"%OUT%\fx_test.exe" "%HERE%fx_test.cpp" "%HERE%..\src\screenfx.cpp" /link /LIBPATH:"%VCP%\lib" minhook.x64.lib user32.lib d3d12.lib dxgi.lib d3dcompiler.lib || exit /b 1
"%OUT%\fx_test.exe" %1 %2

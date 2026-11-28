@echo off
rem Builds FreshPerspectives.dll and FreshPerspectives.script into build\ (shared toolchain, packing and Mods Library copy: common\build\). Math checks: tests\run.cmd
setlocal
set ROOT=%~dp0
call "%ROOT%..\common\build\setup.cmd" || exit /b 1
if not exist "%ROOT%build" mkdir "%ROOT%build"

cl /nologo /LD /O2 /MT /EHa /std:c++20 /W3 /Zi /DNDEBUG /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I"%VCP%\include" /I"%REPO%common" /I"%REPO%common\modmenu" /I"%REPO%common\game" /I"%ROOT%src" /Fo"%ROOT%build\\" /Fd"%ROOT%build\\" ^
   "%ROOT%src\*.cpp" "%REPO%common\log.cpp" "%REPO%common\memory.cpp" "%REPO%common\scan.cpp" "%REPO%common\gamethread.cpp" "%REPO%common\game\natives.cpp" "%REPO%common\game\entity.cpp" "%REPO%common\modmenu\modmenu.cpp" "%REPO%common\game\psinput.cpp" "%REPO%common\game\actions.cpp" /Fe"%ROOT%build\FreshPerspectives.dll" ^
   /link /LIBPATH:"%VCP%\lib" minhook.x64.lib user32.lib shell32.lib d3d12.lib dxgi.lib d3dcompiler.lib hid.lib setupapi.lib advapi32.lib /DEBUG /PDBALTPATH:FreshPerspectives.pdb /MAP /OPT:REF /OPT:ICF || exit /b 1

call "%REPO%common\build\finish.cmd" "%ROOT%"

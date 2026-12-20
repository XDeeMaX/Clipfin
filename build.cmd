@echo off
setlocal
cd /d "%~dp0"
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VST=%%i"
if not defined VST set "VST=%ProgramFiles%\Microsoft Visual Studio\2022\Community"
call "%VST%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
set "opts=/nologo /std:c++20 /EHsc /O2 /MT /W4 /wd4100 /wd4324 /permissive- /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX /Fo:build\ /Ibuild"
set "libs=user32.lib gdi32.lib shell32.lib shlwapi.lib ole32.lib oleaut32.lib dwmapi.lib advapi32.lib gdiplus.lib comctl32.lib uuid.lib dxgi.lib d3d11.lib mfplat.lib mfreadwrite.lib mfuuid.lib windowsapp.lib propsys.lib"
fxc /nologo /T vs_5_0 /E VS /Vn screenVS /Fh build\vs.h screen.hlsl || exit /b 1
fxc /nologo /T ps_5_0 /E PS /Vn screenPS /Fh build\ps.h screen.hlsl || exit /b 1
if /i "%1"=="test" goto test
if not exist Clipfin.ico (
 cl %opts% icons.cpp /Fe:build\icons.exe /link gdiplus.lib || exit /b 1
 build\icons.exe || exit /b 1
)
rc /nologo /fo build\app.res app.rc || exit /b 1
if /i "%1"=="preview" (
 cl %opts% /MP /DCLIPFIN_PREVIEW /DCLIPFIN_QA main.cpp capture.cpp compact.cpp build\app.res /Fe:build\preview.exe /link /SUBSYSTEM:WINDOWS %libs% d3dcompiler.lib
 exit /b
)
cl %opts% /MP main.cpp capture.cpp compact.cpp build\app.res /Fe:build\Clipfin.exe /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA %libs%
exit /b %errorlevel%
:test
cl %opts% /MP /DCLIPFIN_QA test.cpp capture.cpp compact.cpp /Fe:build\test.exe /link %libs%
exit /b %errorlevel%


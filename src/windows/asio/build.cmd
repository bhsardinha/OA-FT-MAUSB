@echo off
rem build.cmd x64|x86: builds the ASIO part in this folder's out-x64 or out-x86
cd /d "%~dp0"
for /f "usebackq delims=" %%V in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%V
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" %1 >nul || exit /b 1
if not exist out-%1 mkdir out-%1
rc /nologo /fo out-%1\asio.res asio.rc || exit /b 1
cl /nologo /std:c++20 /utf-8 /EHsc /W4 /O1 /GL /MT /LD /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0A00 Asio.cpp out-%1\asio.res /Foout-%1\ /Fe:"out-%1\OA FT MAUSB ASIO.dll" /link /DEF:asio.def /LTCG ole32.lib advapi32.lib user32.lib || exit /b 1
for %%F in ("out-%1\OA FT MAUSB ASIO.dll") do echo built %1: %%~zF bytes

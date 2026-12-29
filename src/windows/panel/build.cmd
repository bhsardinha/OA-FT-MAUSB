@echo off
rem build.cmd: builds the panel in this folder (Visual Studio with C++ and a Windows 10/11 SDK). Result: "OA FT MAUSB.exe"
cd /d "%~dp0"
for /f "usebackq delims=" %%V in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VS=%%V
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul || exit /b 1
taskkill /f /im "OA FT MAUSB.exe" >nul 2>&1
rc /nologo /fo panel.res panel.rc || exit /b 1
cl /nologo /std:c++20 /utf-8 /EHsc /W4 /O1 /GL /MT /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0A00 Panel.cpp panel.res /Fe:"OA FT MAUSB.exe" /link /SUBSYSTEM:WINDOWS /LTCG /MANIFEST:NO d2d1.lib dwrite.lib dwmapi.lib windowscodecs.lib user32.lib shell32.lib ole32.lib advapi32.lib || exit /b 1
del panel.res Panel.obj 2>nul
for %%F in ("OA FT MAUSB.exe") do echo built: %%~zF bytes

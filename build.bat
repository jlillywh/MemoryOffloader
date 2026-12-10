@echo off
rem -----------------------------------------------------------------------------
rem   build.bat
rem   Compilation Script for MemoryOffloader DLL using MSVC
rem   (c) 2026 Jason Lillywhite
rem -----------------------------------------------------------------------------

echo Looking for MSVC compiler...

set VS_PATH=

rem Any Visual Studio or Build Tools install with the C++ tools (vswhere ships with VS 2017+)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if exist "%%i\VC\Auxiliary\Build\vcvarsall.bat" set "VS_PATH=%%i\VC\Auxiliary\Build\vcvarsall.bat"
    )
)
if defined VS_PATH goto FOUND

rem Check VS 2022 paths
if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)
if exist "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)
if exist "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)
if exist "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)

rem Check VS 2019 paths
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\Enterprise\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files (x86)\Microsoft Visual Studio\2019\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VS_PATH=C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
    goto FOUND
)

echo Error: Could not locate Visual Studio (vcvarsall.bat).
echo Please run this batch script inside a Visual Studio Developer Command Prompt,
echo or ensure that Visual Studio 2017/2019/2022 is installed.
exit /b 1

:FOUND
echo Visual Studio found at: %VS_PATH%
echo Setting up environment for x64 build...
call "%VS_PATH%" x64

echo Compiling MemoryOffloader.cpp to MemoryOffloader.dll...
cl.exe /O2 /LD /EHsc MemoryOffloader.cpp /Fe:MemoryOffloader.dll /link /DLL

if %ERRORLEVEL% equ 0 (
    echo Compilation successful! Created MemoryOffloader.dll.
) else (
    echo Compilation failed. See errors above.
    exit /b 1
)

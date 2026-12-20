@echo off
setlocal
set OUT=%~dp0..\dist
if not exist %OUT% mkdir %OUT%

where cl >nul 2>&1
if %errorlevel% neq 0 (
    echo [INFO] cl.exe not in PATH, trying VS BuildTools...
    for /f "usebackq delims=" %%p in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath 2^>nul`) do (
        call "%%p\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul 2>&1
    )
)

cl /nologo /O2 /EHsc /W3 /Fe:"%OUT%\BoundaryForge.exe" /Fo:"%OUT%\\" ^
    "%~dp0BoundaryForge.cpp" ^
    /link /SUBSYSTEM:WINDOWS ^
    user32.lib gdi32.lib comctl32.lib shell32.lib advapi32.lib

if exist "%OUT%\BoundaryForge.exe" (
    echo [OK] %OUT%\BoundaryForge.exe
) else (
    echo [FAIL] build failed
    exit /b 1
)

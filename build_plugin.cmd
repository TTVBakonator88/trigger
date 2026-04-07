@echo off
setlocal

set "ROOT=%~dp0"
set "SDK=%APPDATA%\bakkesmod\bakkesmod\bakkesmodsdk"
set "OUTDIR=%ROOT%build"
set "PLUGIN_NAME=GoalReplayTrigger"
set "INSTALL_DIR=%APPDATA%\bakkesmod\bakkesmod\plugins"

if not "%~1"=="" (
    set "SDK=%~1"
)

if "%~1"=="" (
    if not exist "%SDK%\include\bakkesmod\plugin\bakkesmodplugin.h" (
        if exist "%ROOT%bakkesmod\bakkesmodsdk\include\bakkesmod\plugin\bakkesmodplugin.h" (
            set "SDK=%ROOT%bakkesmod\bakkesmodsdk"
        ) else if exist "%ROOT%external\BakkesModSDK\include\bakkesmod\plugin\bakkesmodplugin.h" (
            set "SDK=%ROOT%external\BakkesModSDK"
        )
    )
)

if not exist "%SDK%\include\bakkesmod\plugin\bakkesmodplugin.h" (
    echo BakkesMod SDK not found at:
    echo   %SDK%
    echo.
    echo The script checked:
    echo   %APPDATA%\bakkesmod\bakkesmod\bakkesmodsdk
    echo   %ROOT%bakkesmod\bakkesmodsdk
    echo   %ROOT%external\BakkesModSDK
    echo.
    echo Pass the SDK path as the first argument if your SDK is elsewhere.
    echo Example:
    echo   build_plugin.cmd "C:\path\to\bakkesmodsdk"
    exit /b 1
)

if not exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    echo Could not find vswhere.exe. Install Visual Studio with C++ desktop tools first.
    exit /b 1
)

for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set "VSINSTALL=%%i"
)

if not defined VSINSTALL (
    echo Could not find a Visual Studio installation with C++ build tools.
    exit /b 1
)

call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1

if not exist "%OUTDIR%" mkdir "%OUTDIR%"

pushd "%OUTDIR%"
cl /nologo /std:c++17 /EHsc /LD /I "%SDK%\include" "%ROOT%GoalReplayTrigger.cpp" "%SDK%\lib\pluginsdk.lib" /Fe:%PLUGIN_NAME%.dll
if errorlevel 1 (
    popd
    exit /b 1
)

if exist "%INSTALL_DIR%" (
    copy /Y "%PLUGIN_NAME%.dll" "%INSTALL_DIR%\%PLUGIN_NAME%.dll" >nul
    echo Installed %PLUGIN_NAME%.dll to:
    echo   %INSTALL_DIR%
) else (
    echo Build succeeded, but the BakkesMod plugins folder was not found.
    echo Copy this file manually:
    echo   %OUTDIR%\%PLUGIN_NAME%.dll
)

popd
echo Build completed successfully.

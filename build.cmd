@echo off
REM OpenMagic Build Script — for use from EWDK build environment
REM
REM Usage:
REM   1. Mount the EWDK ISO
REM   2. Run LaunchBuildEnv.cmd from the mounted drive
REM   3. cd to the OpenMagic folder
REM   4. build.cmd [debug|release] [clean]
REM
REM Examples:
REM   build.cmd              — Build all, Debug config
REM   build.cmd release      — Build all, Release config
REM   build.cmd clean        — Clean all outputs
REM   build.cmd release clean — Clean Release outputs

setlocal

set CONFIG=Debug
if /i "%1"=="release" set CONFIG=Release
if /i "%2"=="release" set CONFIG=Release

if /i "%1"=="clean" goto :clean
if /i "%2"=="clean" goto :clean

echo.
echo ========================================
echo  OpenMagic — Building %CONFIG%
echo ========================================
echo.

msbuild OpenMagic.sln /p:Configuration=%CONFIG% /p:Platform=x64 /m /v:minimal

if %errorlevel% neq 0 (
    echo.
    echo BUILD FAILED
    exit /b 1
)

echo.
echo ========================================
echo  Build succeeded
echo ========================================
echo.
echo Outputs:
echo   Drivers: build\%CONFIG%\driver\
echo   Service: build\%CONFIG%\service\
echo   Apps:    build\%CONFIG%\app\
echo.
echo Next: test-sign drivers, enable testsigning, install with pnputil
goto :end

:clean
echo Cleaning %CONFIG%...
msbuild OpenMagic.sln /p:Configuration=%CONFIG% /p:Platform=x64 /t:Clean /v:minimal
if exist build\%CONFIG% rmdir /s /q build\%CONFIG%
if exist build\obj rmdir /s /q build\obj
echo Done.

:end
endlocal

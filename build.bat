@echo off
REM OpenMagic Build Script â€” EWDK direct compilation
REM
REM Prerequisites: EWDK ISO mounted (e.g. at D:\)
REM
REM Usage:
REM   build.bat              â€” Build all 5 targets
REM   build.bat clean        â€” Remove build outputs
REM   build.bat driver       â€” Build drivers only
REM   build.bat app          â€” Build apps + service only

setlocal enabledelayedexpansion
cd /d "%~dp0"

if /i "%1"=="clean" (
    echo Cleaning build outputs...
    if exist build\Debug rmdir /s /q build\Debug
    if exist build\obj   rmdir /s /q build\obj
    echo Done.
    goto :end
)

REM --- Locate EWDK ---
set "EWDK="
for %%d in (D E F G H) do (
    if exist "%%d:\BuildEnv\SetupBuildEnv.cmd" set "EWDK=%%d:"
)
if "%EWDK%"=="" (
    echo ERROR: EWDK not found. Mount the EWDK ISO first.
    exit /b 1
)

call "%EWDK%\BuildEnv\SetupBuildEnv.cmd" amd64

REM --- Paths ---
set "WDKROOT=%EWDK%\Program Files\Windows Kits\10"
set "SDKVER=10.0.28000.0"
for /d %%v in ("%EWDK%\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\*") do set "VCDIR=%%v"

REM --- Include / Lib sets ---
set "UM_INC=/I"%WDKROOT%\Include\%SDKVER%\ucrt" /I"%WDKROOT%\Include\%SDKVER%\um" /I"%WDKROOT%\Include\%SDKVER%\shared""
set "UM_LIB=/LIBPATH:"%WDKROOT%\Lib\%SDKVER%\ucrt\x64" /LIBPATH:"%WDKROOT%\Lib\%SDKVER%\um\x64" /LIBPATH:"%VCDIR%\lib\x64""
set "KM_INC=/I"%WDKROOT%\Include\%SDKVER%\km" /I"%WDKROOT%\Include\%SDKVER%\shared" /I"%WDKROOT%\Include\wdf\kmdf\1.15" /I"%WDKROOT%\Include\%SDKVER%\ucrt" /I"%VCDIR%\include""
set "KM_LIB=/LIBPATH:"%WDKROOT%\Lib\%SDKVER%\km\x64" /LIBPATH:"%WDKROOT%\Lib\wdf\kmdf\x64\1.15" /LIBPATH:"%VCDIR%\lib\x64""
set "KM_LIBS=ntoskrnl.lib hal.lib wmilib.lib wdmsec.lib WdfDriverEntry.lib WdfLdr.lib bufferoverflowfastfailk.lib"

REM --- Output dirs ---
if not exist build\Debug mkdir build\Debug
if not exist build\obj\mouse mkdir build\obj\mouse
if not exist build\obj\kb mkdir build\obj\kb
if not exist build\obj\svc mkdir build\obj\svc
if not exist build\obj\drv mkdir build\obj\drv

set PASS=0
set FAIL=0
set TOTAL=0

REM ===================================================================
if /i "%1"=="driver" goto :drivers
if /i "%1"=="app"    goto :apps

:apps
REM --- [1/5] Service ---
echo.
echo [1/5] Service
set /a TOTAL+=1
cl /nologo /W3 /DUNICODE /D_UNICODE %UM_INC% /Fo"build\obj\svc\\" /c service\service.c 2>&1
if !errorlevel! neq 0 (echo   [FAIL] compile & set /a FAIL+=1 & goto :do_mouse_app)
link /nologo /OUT:"build\Debug\OpenMagicService.exe" build\obj\svc\*.obj %UM_LIB% advapi32.lib 2>&1
if !errorlevel! neq 0 (echo   [FAIL] link & set /a FAIL+=1) else (echo   [OK] OpenMagicService.exe & set /a PASS+=1)

:do_mouse_app
REM --- [2/5] Mouse App ---
echo.
echo [2/5] Mouse App
set /a TOTAL+=1
del /q build\obj\mouse\*.obj 2>nul
cl /nologo /W3 /DUNICODE /D_UNICODE %UM_INC% /I"app\common" /Fo"build\obj\mouse\\" /c app\mouse\mouse_app.c app\mouse\gesture_engine.c app\common\device_monitor.c app\common\tray.c app\common\about.c 2>&1
if !errorlevel! neq 0 (echo   [FAIL] compile & set /a FAIL+=1 & goto :do_kb_app)
link /nologo /OUT:"build\Debug\OpenMagicMouse.exe" build\obj\mouse\*.obj %UM_LIB% setupapi.lib hid.lib user32.lib advapi32.lib comctl32.lib shell32.lib gdi32.lib /SUBSYSTEM:WINDOWS 2>&1
if !errorlevel! neq 0 (echo   [FAIL] link & set /a FAIL+=1) else (echo   [OK] OpenMagicMouse.exe & set /a PASS+=1)

:do_kb_app
REM --- [3/5] Keyboard App ---
echo.
echo [3/5] Keyboard App
set /a TOTAL+=1
del /q build\obj\kb\*.obj 2>nul
cl /nologo /W3 /DUNICODE /D_UNICODE %UM_INC% /I"app\common" /I"driver\common" /Fo"build\obj\kb\\" /c app\keyboard\keyboard_app.c app\common\device_monitor.c app\common\tray.c app\common\about.c 2>&1
if !errorlevel! neq 0 (echo   [FAIL] compile & set /a FAIL+=1 & goto :check_drv)
link /nologo /OUT:"build\Debug\OpenMagicKeyboard.exe" build\obj\kb\*.obj %UM_LIB% setupapi.lib hid.lib user32.lib advapi32.lib comctl32.lib shell32.lib gdi32.lib comdlg32.lib /SUBSYSTEM:WINDOWS 2>&1
if !errorlevel! neq 0 (echo   [FAIL] link & set /a FAIL+=1) else (echo   [OK] OpenMagicKeyboard.exe & set /a PASS+=1)

:check_drv
if /i "%1"=="app" goto :summary

:drivers
REM --- [4/5] Mouse Driver ---
echo.
echo [4/5] Mouse Driver (KMDF)
set /a TOTAL+=1
cl /nologo /W3 /we4013 /we4312 /kernel /GS- /Gy /Zp8 /D_AMD64_ /DAMD64 /DNTDDI_VERSION=0x0A000000 /DWINVER=0x0A00 %KM_INC% /I"driver\common" /Fo"build\obj\drv\magicmouse.obj" /c driver\mouse\magicmouse.c 2>&1
if !errorlevel! neq 0 (echo   [FAIL] compile & set /a FAIL+=1 & goto :do_kb_drv)
link /nologo /DRIVER:WDM /SUBSYSTEM:NATIVE /ENTRY:FxDriverEntry /NODEFAULTLIB /OUT:"build\Debug\OpenMagicMouse.sys" build\obj\drv\magicmouse.obj %KM_LIB% %KM_LIBS% 2>&1
if !errorlevel! neq 0 (echo   [FAIL] link & set /a FAIL+=1) else (echo   [OK] OpenMagicMouse.sys & set /a PASS+=1)

:do_kb_drv
REM --- [5/5] Keyboard Driver ---
echo.
echo [5/5] Keyboard Driver (KMDF)
set /a TOTAL+=1
cl /nologo /W3 /we4013 /we4312 /kernel /GS- /Gy /Zp8 /D_AMD64_ /DAMD64 /DNTDDI_VERSION=0x0A000000 /DWINVER=0x0A00 %KM_INC% /I"driver\common" /Fo"build\obj\drv\magickeyboard.obj" /c driver\keyboard\magickeyboard.c 2>&1
if !errorlevel! neq 0 (echo   [FAIL] compile & set /a FAIL+=1 & goto :summary)
link /nologo /DRIVER:WDM /SUBSYSTEM:NATIVE /ENTRY:FxDriverEntry /NODEFAULTLIB /OUT:"build\Debug\OpenMagicKeyboard.sys" build\obj\drv\magickeyboard.obj %KM_LIB% %KM_LIBS% 2>&1
if !errorlevel! neq 0 (echo   [FAIL] link & set /a FAIL+=1) else (echo   [OK] OpenMagicKeyboard.sys & set /a PASS+=1)

:summary
echo.
echo ========================================
echo  Build complete: !PASS!/!TOTAL! succeeded
echo ========================================
echo.
echo Outputs in build\Debug\:
for %%f in (OpenMagicService.exe OpenMagicMouse.exe OpenMagicKeyboard.exe OpenMagicMouse.sys OpenMagicKeyboard.sys) do (
    if exist "build\Debug\%%f" (echo   %%f) else (echo   %%f  [MISSING])
)
echo.
if !FAIL! gtr 0 (
    echo !FAIL! target^(s^) failed.
    exit /b 1
)
echo Next steps:
echo   1. Test-sign drivers:  signtool sign /a /v /s PrivateCertStore /n "OpenMagic" build\Debug\*.sys
echo   2. Enable test signing: bcdedit /set testsigning on
echo   3. Install driver:     pnputil /add-driver driver\mouse\magicmouse.inf /install

:end
endlocal

; OpenMagic Installer
; NSIS 3.x script
; Installs kernel drivers, service, and user-mode apps for Apple Magic Mouse & Keyboard on Windows

!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"

; ---------------------------------------------------------------------------
; Metadata
; ---------------------------------------------------------------------------
!define PRODUCT_NAME        "OpenMagic"
!define PRODUCT_VERSION     "1.0.0.0"
!define PRODUCT_PUBLISHER   "OpenMagic"
!define PRODUCT_WEB_SITE    "https://github.com/openmagic"
!define PRODUCT_UNINST_KEY  "Software\Microsoft\Windows\CurrentVersion\Uninstall\${PRODUCT_NAME}"
!define PRODUCT_DIR_REGKEY  "Software\${PRODUCT_NAME}"

!define SERVICE_NAME        "OpenMagicService"
!define MAGIC_UTILS_UNINST  "Software\Microsoft\Windows\CurrentVersion\Uninstall\MagicUtilities"

; Build output paths (relative to this .nsi file)
!define BUILD_DIR           "..\build\Release"
!define DRIVER_DIR          "${BUILD_DIR}\driver"
!define SERVICE_DIR         "${BUILD_DIR}\service"
!define APP_DIR             "${BUILD_DIR}\app"
!define INF_MOUSE_DIR       "..\driver\mouse"
!define INF_KB_DIR          "..\driver\keyboard"

; ---------------------------------------------------------------------------
; Installer attributes
; ---------------------------------------------------------------------------
Name "${PRODUCT_NAME} ${PRODUCT_VERSION}"
OutFile "OpenMagic-${PRODUCT_VERSION}-Setup.exe"
InstallDir "$PROGRAMFILES64\${PRODUCT_NAME}"
InstallDirRegKey HKLM "${PRODUCT_DIR_REGKEY}" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "${PRODUCT_NAME} ${PRODUCT_VERSION}"
ShowInstDetails show
ShowUnInstDetails show

; ---------------------------------------------------------------------------
; Modern UI settings
; ---------------------------------------------------------------------------
!define MUI_ABORTWARNING
!define MUI_ICON "${NSISDIR}\Contrib\Graphics\Icons\modern-install.ico"
!define MUI_UNICON "${NSISDIR}\Contrib\Graphics\Icons\modern-uninstall.ico"

; Installer pages
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "license.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

; Uninstaller pages
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

; Language
!insertmacro MUI_LANGUAGE "English"

; ---------------------------------------------------------------------------
; Version info resource
; ---------------------------------------------------------------------------
VIProductVersion "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductName"     "${PRODUCT_NAME}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "ProductVersion"  "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "CompanyName"     "${PRODUCT_PUBLISHER}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileDescription" "${PRODUCT_NAME} Installer"
VIAddVersionKey /LANG=${LANG_ENGLISH} "FileVersion"     "${PRODUCT_VERSION}"
VIAddVersionKey /LANG=${LANG_ENGLISH} "LegalCopyright"  "Copyright (c) 2026 ${PRODUCT_PUBLISHER}"

; ---------------------------------------------------------------------------
; Installer init — pre-flight checks
; ---------------------------------------------------------------------------
Function .onInit
    ; Must be 64-bit Windows
    ${IfNot} ${RunningX64}
        MessageBox MB_OK|MB_ICONSTOP "${PRODUCT_NAME} requires 64-bit Windows."
        Abort
    ${EndIf}

    ; Must be Windows 10+
    ${IfNot} ${AtLeastWin10}
        MessageBox MB_OK|MB_ICONSTOP "${PRODUCT_NAME} requires Windows 10 or later."
        Abort
    ${EndIf}

    ; Check for Magic Utilities conflict
    ReadRegStr $0 HKLM "${MAGIC_UTILS_UNINST}" "DisplayName"
    ${If} $0 != ""
        MessageBox MB_YESNO|MB_ICONEXCLAMATION \
            "Magic Utilities is currently installed.$\n$\n\
            Both products use HID lower filter drivers on the same devices. \
            Running both simultaneously will cause conflicts.$\n$\n\
            Please uninstall Magic Utilities before continuing.$\n$\n\
            Continue anyway?" \
            IDYES magic_utils_continue
        Abort
        magic_utils_continue:
    ${EndIf}

    ; Check for running OpenMagic processes
    nsExec::ExecToStack 'tasklist /FI "IMAGENAME eq OpenMagicMouse.exe" /NH'
    Pop $0
    Pop $1
    ${If} $0 == 0
        StrCpy $2 $1 20
        ${If} $2 != "INFO: No tasks"
            nsExec::Exec 'taskkill /IM OpenMagicMouse.exe /F'
        ${EndIf}
    ${EndIf}

    nsExec::ExecToStack 'tasklist /FI "IMAGENAME eq OpenMagicKeyboard.exe" /NH'
    Pop $0
    Pop $1
    ${If} $0 == 0
        StrCpy $2 $1 20
        ${If} $2 != "INFO: No tasks"
            nsExec::Exec 'taskkill /IM OpenMagicKeyboard.exe /F'
        ${EndIf}
    ${EndIf}
FunctionEnd

; ---------------------------------------------------------------------------
; Main install section
; ---------------------------------------------------------------------------
Section "Install" SecInstall
    SetOutPath "$INSTDIR"

    ; --- Copy application executables ---
    File "${APP_DIR}\OpenMagicMouse.exe"
    File "${APP_DIR}\OpenMagicKeyboard.exe"

    ; --- Copy service ---
    SetOutPath "$INSTDIR\Service"
    File "${SERVICE_DIR}\OpenMagicService.exe"

    ; --- Copy drivers ---
    SetOutPath "$INSTDIR\DriverMouse"
    File "${DRIVER_DIR}\OpenMagicMouse.sys"
    File "${INF_MOUSE_DIR}\magicmouse.inf"

    SetOutPath "$INSTDIR\DriverKeyboard"
    File "${DRIVER_DIR}\OpenMagicKeyboard.sys"
    File "${INF_KB_DIR}\magickeyboard.inf"

    ; --- Copy drivers to System32\drivers ---
    CopyFiles /SILENT "$INSTDIR\DriverMouse\OpenMagicMouse.sys" "$SYSDIR\drivers\OpenMagicMouse.sys"
    CopyFiles /SILENT "$INSTDIR\DriverKeyboard\OpenMagicKeyboard.sys" "$SYSDIR\drivers\OpenMagicKeyboard.sys"

    ; --- Copy license ---
    SetOutPath "$INSTDIR"
    File "license.txt"

    ; --- Write registry defaults (mouse user settings) ---
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrolling"              1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrollingSmooth"         1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrollingInverseVerti"   1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrollingInverseHori"    1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrollOrthogonalOnly"    1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrollingNoHorizontal"   1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrollAccelerated"       1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usScrollSpeed"             65
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usSwipeNavigateLeft"       1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usSwipeNavigateRight"      1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usSwapNavigate"            1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "m1TapToClick"              0
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "usBasePointerSpeed"        2
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "dsLeftHanded"              0
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\UserSettings" "dsLeftRightButtonSplit"    55

    ; --- Write registry defaults (mouse engine tuning) ---
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esSwipeHoriOffset"       75
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esSwipeVertiOffset"      45
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esScrollStepFactor"      120
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esScrollHoriOffset"      46
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esScrollVertiOffset"     46
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esTapDelay"              200
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esTapOffsetAllowed"      80
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esTapSense"              7
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esDoubleTapDragMinDelay" 100
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esDoubleTapDragMaxDelay" 200
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esBlockTimeAfterReset"   80
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esSwipeNaviBlockTime"    300
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esIgnoreSideTouchesLeft" 150
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esIgnoreSideTouchesRight" 150
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esIgnoreBottomTouches"   900
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esTapToClickFromTop"     1600
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esMiddleClick1Start"     819
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esMiddleClick1End"       1638
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicMouse\EngineSettings" "esStopScrollMoveOffset"  2

    ; --- Write registry defaults (keyboard settings) ---
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "DirectFKeys"      1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "IsoSwapKeys"      1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "SleepShortcut"    1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "EjectMapping"     1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "F13PrintScreen"   1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "F14ScrollLock"    1
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "F15PauseBreak"    1
    ; Modifier mapping: Command Left -> Ctrl Left (3)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkCommandLeft"    3
    ; Command Right -> Win Right (8)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkCommandRight"   8
    ; Control Left -> Win Left (7)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkControlLeft"    7
    ; Control Right -> Ctrl Right (4)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkControlRight"   4
    ; Option Left -> Alt Left (5)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkOptionLeft"     5
    ; Option Right -> Alt Right (6)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkOptionRight"    6
    ; Shift Left -> Shift Left (1)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkShiftLeft"      1
    ; Shift Right -> Shift Right (2)
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "mkShiftRight"     2
    ; F16-F19 app launch paths
    WriteRegStr   HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "F16App"           "explorer.exe"
    WriteRegStr   HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "F17App"           "calc.exe"
    WriteRegStr   HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "F18App"           "notepad.exe"
    WriteRegStr   HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "F19App"           "taskmgr.exe"
    WriteRegDWORD HKCU "Software\${PRODUCT_NAME}\MagicKeyboard" "KeyboardLayout"   0

    ; --- Write registry defaults (driver settings) ---
    WriteRegDWORD HKLM "Software\${PRODUCT_NAME}\Driver" "BthDirectSdp"        1
    WriteRegDWORD HKLM "Software\${PRODUCT_NAME}\Driver" "BthSmoothScrolling"  1
    WriteRegDWORD HKLM "Software\${PRODUCT_NAME}\Driver" "BthKeepAlive"        0
    WriteRegDWORD HKLM "Software\${PRODUCT_NAME}\Driver" "BthKeepAlivePeriod"  2000

    ; --- Install the Windows service ---
    DetailPrint "Installing ${SERVICE_NAME}..."
    nsExec::ExecToLog 'sc query ${SERVICE_NAME}'
    Pop $0
    ${If} $0 == 0
        ; Service exists — stop and delete first
        nsExec::ExecToLog 'sc stop ${SERVICE_NAME}'
        Sleep 2000
        nsExec::ExecToLog 'sc delete ${SERVICE_NAME}'
        Sleep 1000
    ${EndIf}

    nsExec::ExecToLog 'sc create ${SERVICE_NAME} binPath= "$INSTDIR\Service\OpenMagicService.exe" start= auto obj= LocalSystem DisplayName= "OpenMagic Service"'
    Pop $0
    ${If} $0 != 0
        DetailPrint "WARNING: Service creation returned $0"
    ${EndIf}

    nsExec::ExecToLog 'sc description ${SERVICE_NAME} "Bridges OpenMagic kernel drivers with user-mode applications for Apple Magic Mouse and Magic Keyboard."'
    nsExec::ExecToLog 'sc start ${SERVICE_NAME}'
    Pop $0
    DetailPrint "Service start returned: $0"

    ; --- Install drivers via pnputil ---
    DetailPrint "Installing Magic Mouse driver..."
    nsExec::ExecToLog 'pnputil /add-driver "$INSTDIR\DriverMouse\magicmouse.inf" /install'
    Pop $0
    ${If} $0 != 0
        DetailPrint "Mouse driver install returned $0 (may need device connected or reboot)"
    ${EndIf}

    DetailPrint "Installing Magic Keyboard driver..."
    nsExec::ExecToLog 'pnputil /add-driver "$INSTDIR\DriverKeyboard\magickeyboard.inf" /install'
    Pop $0
    ${If} $0 != 0
        DetailPrint "Keyboard driver install returned $0 (may need device connected or reboot)"
    ${EndIf}

    ; --- Auto-start entries ---
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" \
        "OpenMagicMouse" '"$INSTDIR\OpenMagicMouse.exe"'
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" \
        "OpenMagicKeyboard" '"$INSTDIR\OpenMagicKeyboard.exe"'

    ; --- Add/Remove Programs entry ---
    WriteRegStr   HKLM "${PRODUCT_UNINST_KEY}" "DisplayName"     "${PRODUCT_NAME}"
    WriteRegStr   HKLM "${PRODUCT_UNINST_KEY}" "DisplayVersion"  "${PRODUCT_VERSION}"
    WriteRegStr   HKLM "${PRODUCT_UNINST_KEY}" "Publisher"       "${PRODUCT_PUBLISHER}"
    WriteRegStr   HKLM "${PRODUCT_UNINST_KEY}" "URLInfoAbout"    "${PRODUCT_WEB_SITE}"
    WriteRegStr   HKLM "${PRODUCT_UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr   HKLM "${PRODUCT_UNINST_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegDWORD HKLM "${PRODUCT_UNINST_KEY}" "NoModify"        1
    WriteRegDWORD HKLM "${PRODUCT_UNINST_KEY}" "NoRepair"        1

    ; Compute installed size
    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    IntFmt $0 "0x%08X" $0
    WriteRegDWORD HKLM "${PRODUCT_UNINST_KEY}" "EstimatedSize" $0

    ; Store install directory
    WriteRegStr HKLM "${PRODUCT_DIR_REGKEY}" "InstallDir" "$INSTDIR"

    ; --- Create uninstaller ---
    WriteUninstaller "$INSTDIR\Uninstall.exe"

    ; --- Create Start Menu shortcuts ---
    CreateDirectory "$SMPROGRAMS\${PRODUCT_NAME}"
    CreateShortcut "$SMPROGRAMS\${PRODUCT_NAME}\Mouse Settings.lnk" "$INSTDIR\OpenMagicMouse.exe"
    CreateShortcut "$SMPROGRAMS\${PRODUCT_NAME}\Keyboard Settings.lnk" "$INSTDIR\OpenMagicKeyboard.exe"
    CreateShortcut "$SMPROGRAMS\${PRODUCT_NAME}\Uninstall.lnk" "$INSTDIR\Uninstall.exe"

    ; --- Launch apps ---
    DetailPrint "Starting OpenMagic applications..."
    Exec '"$INSTDIR\OpenMagicMouse.exe"'
    Exec '"$INSTDIR\OpenMagicKeyboard.exe"'

    DetailPrint "Installation complete."
SectionEnd

; ---------------------------------------------------------------------------
; Uninstaller
; ---------------------------------------------------------------------------
Section "Uninstall"
    ; --- Kill running apps ---
    nsExec::Exec 'taskkill /IM OpenMagicMouse.exe /F'
    nsExec::Exec 'taskkill /IM OpenMagicKeyboard.exe /F'
    Sleep 1000

    ; --- Stop and remove service ---
    DetailPrint "Stopping ${SERVICE_NAME}..."
    nsExec::ExecToLog 'sc stop ${SERVICE_NAME}'
    Sleep 3000
    nsExec::ExecToLog 'sc delete ${SERVICE_NAME}'
    Sleep 1000

    ; --- Remove drivers ---
    DetailPrint "Removing Magic Mouse driver..."
    ; Find and remove the OEM inf for our driver
    nsExec::ExecToStack 'pnputil /enum-drivers'
    Pop $0
    Pop $1
    ; Remove by INF — pnputil will find the matching OEM inf
    nsExec::ExecToLog 'pnputil /delete-driver "$INSTDIR\DriverMouse\magicmouse.inf" /uninstall /force'
    nsExec::ExecToLog 'pnputil /delete-driver "$INSTDIR\DriverKeyboard\magickeyboard.inf" /uninstall /force'

    ; --- Remove driver files from System32 ---
    Delete "$SYSDIR\drivers\OpenMagicMouse.sys"
    Delete "$SYSDIR\drivers\OpenMagicKeyboard.sys"

    ; --- Remove auto-start entries ---
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "OpenMagicMouse"
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "OpenMagicKeyboard"

    ; --- Remove registry keys ---
    DeleteRegKey HKCU "Software\${PRODUCT_NAME}"
    DeleteRegKey HKLM "Software\${PRODUCT_NAME}"
    DeleteRegKey HKLM "${PRODUCT_UNINST_KEY}"
    DeleteRegKey HKLM "${PRODUCT_DIR_REGKEY}"

    ; --- Remove Start Menu shortcuts ---
    Delete "$SMPROGRAMS\${PRODUCT_NAME}\Mouse Settings.lnk"
    Delete "$SMPROGRAMS\${PRODUCT_NAME}\Keyboard Settings.lnk"
    Delete "$SMPROGRAMS\${PRODUCT_NAME}\Uninstall.lnk"
    RMDir  "$SMPROGRAMS\${PRODUCT_NAME}"

    ; --- Remove program files ---
    Delete "$INSTDIR\OpenMagicMouse.exe"
    Delete "$INSTDIR\OpenMagicKeyboard.exe"
    Delete "$INSTDIR\license.txt"
    Delete "$INSTDIR\Service\OpenMagicService.exe"
    RMDir  "$INSTDIR\Service"
    Delete "$INSTDIR\DriverMouse\OpenMagicMouse.sys"
    Delete "$INSTDIR\DriverMouse\magicmouse.inf"
    RMDir  "$INSTDIR\DriverMouse"
    Delete "$INSTDIR\DriverKeyboard\OpenMagicKeyboard.sys"
    Delete "$INSTDIR\DriverKeyboard\magickeyboard.inf"
    RMDir  "$INSTDIR\DriverKeyboard"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir  "$INSTDIR"

    DetailPrint "Uninstallation complete. A reboot may be required to fully unload drivers."
SectionEnd

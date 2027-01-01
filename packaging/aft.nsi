!include "WinMessages.nsh"

!define APP_NAME "AFT"
!define APP_VERSION "1.0.0"
!define APP_PUBLISHER "AFT"
!define INSTALL_DIR "$PROGRAMFILES64\AFT"

Name "${APP_NAME} ${APP_VERSION}"
OutFile "..\dist\aft-${APP_VERSION}-windows-x64-setup.exe"
InstallDir "${INSTALL_DIR}"
InstallDirRegKey HKLM "Software\AFT" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

Section "AFT (required)"
    SectionIn RO
    SetOutPath "$INSTDIR\bin"
    File "stage\aft-cli.exe"
    File "stage\aft.exe"

    SetOutPath "$INSTDIR\include\aft"
    File "stage\aft_transpiler.h"
    File "stage\aft_config.h"

    SetOutPath "$INSTDIR"
    File "stage\README.md"

    WriteRegStr HKLM "Software\AFT" "InstallDir" "$INSTDIR"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\AFT" "DisplayName" "${APP_NAME} ${APP_VERSION}"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\AFT" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\AFT" "Publisher" "${APP_PUBLISHER}"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\AFT" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\AFT" "NoModify" 1
    WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\AFT" "NoRepair" 1

    WriteUninstaller "$INSTDIR\Uninstall.exe"

    CreateDirectory "$SMPROGRAMS\AFT"
    CreateShortcut "$SMPROGRAMS\AFT\AFT Editor.lnk" "$INSTDIR\bin\aft.exe"
    CreateShortcut "$SMPROGRAMS\AFT\Uninstall AFT.lnk" "$INSTDIR\Uninstall.exe"

    ; Add $INSTDIR\bin (aft.exe and aft-cli.exe) to system PATH without truncating long PATH values
    nsExec::ExecToLog 'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "$$dir = \"$INSTDIR\bin\"; $$cur = [Environment]::GetEnvironmentVariable(\"Path\", \"Machine\"); $$parts = @($$cur -split \";\" | Where-Object { $$_ -ne \"\" }); if (-not ($$parts | Where-Object { $$_ -ieq $$dir })) { $$parts += $$dir; [Environment]::SetEnvironmentVariable(\"Path\", ($$parts -join \";\"), \"Machine\") }"'
    SendMessage ${HWND_BROADCAST} ${WM_WININICHANGE} 0 "STR:Environment" /TIMEOUT=5000
SectionEnd

Section "Uninstall"
    ; Remove $INSTDIR\bin from system PATH
    nsExec::ExecToLog 'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "$$dir = \"$INSTDIR\bin\"; $$cur = [Environment]::GetEnvironmentVariable(\"Path\", \"Machine\"); $$parts = @($$cur -split \";\" | Where-Object { $$_ -ne \"\" -and $$_ -ine $$dir }); [Environment]::SetEnvironmentVariable(\"Path\", ($$parts -join \";\"), \"Machine\")"'
    SendMessage ${HWND_BROADCAST} ${WM_WININICHANGE} 0 "STR:Environment" /TIMEOUT=5000

    Delete "$SMPROGRAMS\AFT\AFT Editor.lnk"
    Delete "$SMPROGRAMS\AFT\Uninstall AFT.lnk"
    RMDir "$SMPROGRAMS\AFT"

    Delete "$INSTDIR\bin\aft-cli.exe"
    Delete "$INSTDIR\bin\aft.exe"
    RMDir "$INSTDIR\bin"

    Delete "$INSTDIR\include\aft\aft_transpiler.h"
    Delete "$INSTDIR\include\aft\aft_config.h"
    RMDir "$INSTDIR\include\aft"
    RMDir "$INSTDIR\include"

    Delete "$INSTDIR\README.md"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"

    DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\AFT"
    DeleteRegKey HKLM "Software\AFT"
SectionEnd

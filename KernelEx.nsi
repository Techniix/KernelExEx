  ;ANSI installer: Unicode NSIS installers do not run on Windows 9x
  Unicode false

  ;KernelExEx 1.0.0 (README decision 44). _VERSION_CODE is the KernelEx
  ;compatibility level (common/version.h VERSION_CODE), for the downgrade check
  !define _VERSION '1.0.0'
  !ifdef TESTBUILD
    !define /redef _VERSION '1.0.0 test build ${TESTBUILD}'
  !endif
  !define _VERSION_CODE 0x04070000
  
  !ifndef _DEBUG
    !define FLAVOUR 'Release'
    !define VERSION '${_VERSION}'
  !else
    !define FLAVOUR 'Debug'
    !define VERSION '${_VERSION} Debug'
  !endif

;--------------------------------
;KernelEx net modules (clang/lld build): copy beside KernelEx and map the
;DLL name through KernelEx's KnownDLLs so every process finds it.

;A file a running program may hold open (an .exe, .cpl, .dll or VxD): copy
;to a temporary name, then replace now, or at the restart if it is in use.
!macro KexUpd src dir name
  SetOutPath "${dir}"
  GetTempFileName $0 "${dir}"
  File /oname=$0 "${src}"
  Delete "${dir}\${name}"
  Rename /REBOOTOK $0 "${dir}\${name}"
!macroend

!macro NetModule name KEY
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 net-out\${name}.dll
  Delete "$INSTDIR\${name}.dll"
  Rename /REBOOTOK $0 "$INSTDIR\${name}.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" "${KEY}" "${KEY}.DLL"
!macroend

;--------------------------------
;Includes

  !include "Sections.nsh"
!include "FileFunc.nsh"
!include "MUI2.nsh"
  !include "UpdateDLL.nsh"
  !include "WinVer.nsh"
  !include "nsDialogs.nsh"
  !include "WordFunc.nsh"
  !include "TextFunc.nsh"
  !include "drivers\chipset\kexchip_ids.nsh"
  !include "apisets.nsh"

;--------------------------------
;General

  SetCompressor /SOLID lzma
  
  ;Name and file
  Name "KernelExEx"
  Caption "KernelExEx ${VERSION} Setup"
  OutFile "KernelEx-dev.exe"

  ;Default installation folder
  InstallDir "$WINDIR\KernelEx"

  ;Get installation folder from registry if available
  InstallDirRegKey HKLM "Software\KernelEx" "InstallDir"

;--------------------------------
;Variables

  Var ENABLEBUTTON
  Var WARNING_TEXT
  Var StartMenuFolder
  Var KexReinstallAll

;--------------------------------
;Install types. "Recommended": the software (TLS, APIs, clock sync, XInput),
;the drivers for USB devices (they only load when one is plugged in), and
;the PCI drivers for hardware found on this PC. Never by default: the disk
;driver (it replaces Windows' own IDE driver) and Protoweb.
;"Full" is every component but Protoweb.

  InstType "Recommended"
  InstType "Full (everything except the Protoweb proxy)"
  InstType "KernelEx only"

;--------------------------------
;Interface Settings

  !define MUI_ICON "docs\logo\kexex.ico"
  !define MUI_UNICON "docs\logo\kexex.ico"
  !define MUI_WELCOMEFINISHPAGE_BITMAP "docs\logo\installer-welcome.bmp"
  !define MUI_UNWELCOMEFINISHPAGE_BITMAP "docs\logo\installer-welcome.bmp"
  !define MUI_HEADERIMAGE
  !define MUI_HEADERIMAGE_RIGHT
  !define MUI_HEADERIMAGE_BITMAP "docs\logo\installer-header.bmp"
  !define MUI_HEADERIMAGE_UNBITMAP "docs\logo\installer-header.bmp"
  !define MUI_COMPONENTSPAGE_SMALLDESC
  BrandingText "KernelExEx ${VERSION}"
  !define MUI_ABORTWARNING
;  !define MUI_FINISHPAGE_NOAUTOCLOSE
;  !define MUI_UNFINISHPAGE_NOAUTOCLOSE

;--------------------------------
;Pages

  !define MUI_WELCOMEPAGE_TITLE "Welcome to KernelExEx ${VERSION}"
  !define MUI_WELCOMEPAGE_TEXT "KernelExEx lets Windows 98 SE and ME run newer programs, and adds drivers for hardware Windows 98 never knew: big disks, USB 2.0 and USB storage, network cards, Wi-Fi with WPA2, and more.$\r$\n$\r$\nYou choose which parts to install on the Components page; each driver is only used when Windows finds its device.$\r$\n$\r$\nClose other programs before you continue."
  !insertmacro MUI_PAGE_WELCOME
  !insertmacro MUI_PAGE_LICENSE "License.txt"

  ;Start Menu Folder Page Configuration
  !define MUI_STARTMENUPAGE_REGISTRY_ROOT "HKLM" 
  !define MUI_STARTMENUPAGE_REGISTRY_KEY "Software\KernelEx" 
  !define MUI_STARTMENUPAGE_REGISTRY_VALUENAME "SMDir"
  !insertmacro MUI_PAGE_STARTMENU Application $StartMenuFolder

  !define MUI_COMPONENTSPAGE_TEXT_TOP "Tick what to install. Items marked $\"found on this PC$\" are for hardware setup found in this computer. Point at an item to read what it does."
  !insertmacro MUI_PAGE_COMPONENTS
  !insertmacro MUI_PAGE_INSTFILES
  Page custom PageDefConfig PageLeaveDefConfig
  !insertmacro MUI_PAGE_FINISH

  !insertmacro MUI_UNPAGE_WELCOME
  !insertmacro MUI_UNPAGE_CONFIRM
  !insertmacro MUI_UNPAGE_INSTFILES
  !insertmacro MUI_UNPAGE_FINISH

;--------------------------------
;Languages

  !insertmacro MUI_LANGUAGE "English"
  
  LangString DESC_SHORTPRODUCT ${LANG_ENGLISH} "Microsoft Layer for Unicode"
  LangString DESC_LONGPRODUCT ${LANG_ENGLISH} "Microsoft Layer for Unicode on Windows 95, 98, and Me Systems, 1.1.3790.0"
  LangString DESC_PRODUCT_DECISION ${LANG_ENGLISH} "$(DESC_SHORTPRODUCT) is required.$\nIt is strongly \
    advised that you install$\n$(DESC_SHORTPRODUCT) before continuing.$\nIf you choose to continue, \
    you will need to connect$\nto the internet before proceeding.$\nWould you like to continue with \
    the installation?"
  LangString SEC_PRODUCT ${LANG_ENGLISH} "$(DESC_SHORTPRODUCT) "
  LangString DESC_INSTALLING ${LANG_ENGLISH} "Installing"
  LangString DESC_DOWNLOADING1 ${LANG_ENGLISH} "Downloading"
  LangString DESC_USING_KEXUNI ${LANG_ENGLISH} "Microsoft Layer for Unicode not found: using KernelExEx's own (kexuni.dll)"
  LangString ERROR_PRODUCT_INVALID_PATH ${LANG_ENGLISH} "The $(DESC_SHORTPRODUCT) Installation$\n\
    was not found in the following location:$\n"
  LangString ERROR_PRODUCT_FATAL ${LANG_ENGLISH} "A fatal error occurred during the installation$\n\
    of the $(DESC_SHORTPRODUCT)."
  LangString DESC_SETTINGS_PRESERVE ${LANG_ENGLISH} "Do you want to preserve custom settings?"

;--------------------------------
;Functions

Function PageDefConfig

  nsDialogs::Create /NOUNLOAD 1018
  Pop $0

  !insertmacro MUI_HEADER_TEXT "Default configuration" "Choose default configuration of KernelExEx."
  nsDialogs::CreateItem /NOUNLOAD STATIC ${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS} 0 0 0 100% 40 "You can choose default KernelEx configuration here. This configuration will be used for all applications for which no other configuration is specified."
  Pop $R0
  
  nsDialogs::CreateItem /NOUNLOAD BUTTON ${BS_AUTORADIOBUTTON}|${BS_VCENTER}|${BS_MULTILINE}|${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS}|${WS_GROUP}|${WS_TABSTOP} 0 10 75 100% 30 "Enable KernelEx extensions for all applications (recommended)"
  Pop $ENABLEBUTTON
  ${NSD_OnClick} $ENABLEBUTTON ToggleWarning
  
  nsDialogs::CreateItem /NOUNLOAD BUTTON ${BS_AUTORADIOBUTTON}|${BS_TOP}|${BS_MULTILINE}|${WS_VISIBLE}|${WS_CHILD}|${WS_CLIPSIBLINGS} 0 10 105 100% 30 "Disable KernelEx extensions"
  Pop $R0
  ${NSD_OnClick} $R0 ToggleWarning
  
  nsDialogs::CreateItem /NOUNLOAD STATIC ${WS_CHILD}|${WS_CLIPSIBLINGS} 0 0 175 100% 40 "If you choose to disable KernelEx extensions, programs you run won't get extended API functions by default. You will have to enable KernelEx extensions individually for applications which require newer Windows versions. This choice is better if you're paranoid."
  Pop $WARNING_TEXT

  SendMessage $ENABLEBUTTON ${BM_SETCHECK} 1 0

  nsDialogs::Show

FunctionEnd

Function PageLeaveDefConfig

  SendMessage $ENABLEBUTTON ${BM_GETCHECK} 0 0 $R0
  ${If} $R0 == 1
	WriteRegDWORD HKLM "Software\KernelEx" "DisableExtensions" 0
  ${Else}
	WriteRegDWORD HKLM "Software\KernelEx" "DisableExtensions" 1
  ${EndIf}

FunctionEnd

Function ToggleWarning

	Pop $R0
	${If} $R0 == $ENABLEBUTTON
		ShowWindow $WARNING_TEXT ${SW_HIDE}
	${Else}
		ShowWindow $WARNING_TEXT ${SW_SHOW}
	${EndIf}

FunctionEnd

;--------------------------------
;Installer Section

Section "-MSLU" SECPRODUCT
  SectionIn RO

  IfFileExists $SYSDIR\unicows.dll 0 lbl_download
  
  ;check version
  GetDllVersion $SYSDIR\unicows.dll $R0 $R1
  IntOp $R2 $R0 / 0x00010000
  IntOp $R3 $R0 & 0x0000FFFF
  IntOp $R4 $R1 / 0x00010000
  IntOp $R5 $R1 & 0x0000FFFF
  StrCmp "1.1.3790.0" "$R2.$R3.$R4.$R5" lbl_Skip
  
  lbl_download:
  ;Microsoft no longer offers MSLU for download. KernelExEx brings its own
  ;implementation (kexuni.dll), so MSLU is optional: install it only when
  ;unicows.exe (the Microsoft redistributable) is next to this installer.
  IfFileExists "$EXEDIR\unicows.exe" 0 lbl_kexuni
  DetailPrint "Using $EXEDIR\unicows.exe"
  CopyFiles /SILENT "$EXEDIR\unicows.exe" "$TEMP\unicows.exe"
  Goto lbl_continue
  lbl_kexuni:
  DetailPrint "$(DESC_USING_KEXUNI)"
  Goto lbl_Skip

  lbl_continue:
  DetailPrint "$(DESC_INSTALLING) $(DESC_SHORTPRODUCT)..."
  Banner::show /NOUNLOAD "$(DESC_INSTALLING) $(DESC_SHORTPRODUCT)..."
  CreateDirectory "$INSTDIR\MSLU"
  ExecWait '"$TEMP\unicows.exe" /t:$INSTDIR\MSLU' $0
  Banner::destroy
  Delete "$TEMP\unicows.exe"
   
  ; obtain any error code and inform the user ($0)
  ; If nsExec is unable to execute the process,
  ; it will return "error"
  ; If the process timed out it will return "timeout"
  ; else it will return the return code from the executed process.
  StrCmp $0 "" lbl_Error
  StrCmp $0 "0" lbl_NoError
  ; all others are fatal
  DetailPrint "$(ERROR_PRODUCT_FATAL)[$0]"
  Goto lbl_commonError
 
  lbl_Error:
  DetailPrint "$(ERROR_PRODUCT_INVALID_PATH)"
  Goto lbl_commonError
  
  lbl_commonError:
  RMDir /r "$INSTDIR"
  Abort
 
  lbl_NoError:
  CopyFiles /SILENT "$INSTDIR\MSLU\unicows.dll" "$INSTDIR\mslu.tmp"
  Rename /REBOOTOK "$INSTDIR\mslu.tmp" "$SYSDIR\unicows.dll"

  lbl_Skip:

SectionEnd

Section "-Install"
  SectionIn RO

  SetDetailsView show
  
  SetOutPath "$INSTDIR"
  
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot" ""

  ;Revert KERNEL32.DLL file patch in case of upgrade
  IfFileExists "$WINDIR\SYSBCKUP\KERNEL32.DLL" 0 +7
    GetTempFileName $0 "$SYSDIR"
    Delete $0
    Rename /REBOOTOK "$WINDIR\SYSBCKUP\KERNEL32.DLL" $0
    Rename /REBOOTOK $0 "$SYSDIR\kernel32.dll"
    Delete "$INSTDIR\kernel32.bak"
    Goto Revert_Done

  IfFileExists "$INSTDIR\kernel32.bak" 0 +6
    GetTempFileName $0 "$SYSDIR"
    Delete $0
    Rename /REBOOTOK "$INSTDIR\kernel32.bak" $0
    Rename /REBOOTOK $0 "$SYSDIR\kernel32.dll"
    Goto Revert_Done
  
  Revert_Done:
  
  Delete /REBOOTOK "$INSTDIR\setupkex.exe"

  ;Files to install
  
  ;UpdateDLL_Func params:
  ;$R4 - target; $R5 - tempdir; $R6 - register?; $R7 - source
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "Core\${FLAVOUR}\KernelEx.dll"
  StrCpy $R4 "$INSTDIR\KernelEx.dll"
  StrCpy $R6 "0"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "apilibs\kexbases\${FLAVOUR}\kexbases.dll"
  StrCpy $R4 "$INSTDIR\kexbases.dll"
  StrCpy $R6 "0"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "apilibs\kexbasen\${FLAVOUR}\kexbasen.dll"
  StrCpy $R4 "$INSTDIR\kexbasen.dll"
  StrCpy $R6 "0"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  ;KernelExEx's Unicode layer, used when MSLU (unicows.dll) is absent
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "net-out\kexuni.dll"
  StrCpy $R4 "$INSTDIR\kexuni.dll"
  StrCpy $R6 "0"
  StrCpy $R7 $0
  Call UpgradeDLL_Func

  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "sheet\${FLAVOUR}\sheet.dll"
  StrCpy $R4 "$INSTDIR\sheet.dll"
  StrCpy $R6 "1"
  StrCpy $R7 $0
  Call UpgradeDLL_Func
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "kexCOM\${FLAVOUR}\kexCOM.dll"
  StrCpy $R4 "$INSTDIR\kexCOM.dll"
  StrCpy $R6 "1"
  StrCpy $R7 $0
  Call UpgradeDLL_Func

  SetOverwrite on
  
  File apilibs\core.ini
  File apilibs\settings.reg
  File license.txt
  File "Release Notes.txt"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 "vxd\${FLAVOUR}\VKrnlEx.vxd"
  Delete "$INSTDIR\VKrnlEx.vxd"
  Rename /REBOOTOK $0 "$INSTDIR\VKrnlEx.vxd"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\msimg32.dll
  Delete "$INSTDIR\msimg32.dll"
  Rename /REBOOTOK $0  "$INSTDIR\msimg32.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "MSIMG32" "MSIMG32.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\pdh.dll
  Delete "$INSTDIR\pdh.dll"
  Rename /REBOOTOK $0  "$INSTDIR\pdh.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "PDH" "PDH.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\psapi.dll
  Delete "$INSTDIR\psapi.dll"
  Rename /REBOOTOK $0  "$INSTDIR\psapi.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "PSAPI" "PSAPI.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\uxtheme.dll
  Delete "$INSTDIR\uxtheme.dll"
  Rename /REBOOTOK $0  "$INSTDIR\uxtheme.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "UXTHEME" "UXTHEME.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\wtsapi32.dll
  Delete "$INSTDIR\wtsapi32.dll"
  Rename /REBOOTOK $0  "$INSTDIR\wtsapi32.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "WTSAPI32" "WTSAPI32.DLL"
  
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 auxiliary\userenv.dll
  Delete "$INSTDIR\userenv.dll"
  Rename /REBOOTOK $0  "$INSTDIR\userenv.dll"
  WriteRegStr HKLM "Software\KernelEx\KnownDLLs" \
    "USERENV" "USERENV.DLL"
  
  ;KernelEx net: crypto + TLS (kextls), CNG subset (bcrypt), WinHTTP (winhttp)
  ;built by net/tools/build_win9x.py (staged in net-out by toolchain/build_installer.py)
  !insertmacro NetModule kextls KEXTLS
  !insertmacro NetModule bcrypt BCRYPT
  !insertmacro NetModule winhttp WINHTTP
  ;dbghelp (on 98's imagehlp), normaliz (IdnToAscii), dnsapi (DnsQuery): DLLs newer
  ;programs import (98 has none of them)
  !insertmacro NetModule dbghelp DBGHELP
  !insertmacro NetModule normaliz NORMALIZ
  !insertmacro NetModule dnsapi DNSAPI
  ;api-ms-win-*.dll forwarders for Visual C++ 2015+ programs (net/apisets): the ones such
  ;programs ship cannot load on 9x (fixed address, no relocations)
  SetOutPath "$INSTDIR"
  !insertmacro KexApiSets
  ;kexrt is an API library only (loaded by the resolver, not by name); in
  ;use while an older version runs, so replaced at the restart like the rest
  GetTempFileName $0 "$INSTDIR"
  File /oname=$0 net-out\kexrt.dll
  Delete "$INSTDIR\kexrt.dll"
  Rename /REBOOTOK $0 "$INSTDIR\kexrt.dll"
  CreateDirectory "$INSTDIR\certs"
  CreateDirectory "$INSTDIR\certs\local"
  File /oname=certs\roots.pem net\certs\roots.pem
  
  SetOverwrite lastused
  
  ExecWait '"$WINDIR\regedit.exe" /s "$INSTDIR\settings.reg"'
  Delete "$INSTDIR\settings.reg"
  
  CreateDirectory $WINDIR\AppPatch\Custom
  File /oname=$WINDIR\AppPatch\Custom\KernelEx.sdb "util\sdbcreate\sdbdb\KernelEx.sdb"  
  File "util\sdbcreate\sdbdb\kexsdb.i.reg"
  ExecWait '"$WINDIR\regedit.exe" /s "$INSTDIR\kexsdb.i.reg"'
  Delete "$INSTDIR\kexsdb.i.reg"

  ;Store installation folder
  WriteRegStr HKLM "Software\KernelEx" "InstallDir" $INSTDIR
  
  ;Store run key
  WriteRegStr HKLM "System\CurrentControlSet\Services\VxD\VKRNLEX" "StaticVxD" "$INSTDIR\VKrnlEx.vxd"
  WriteRegStr HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx" "DLLName" "$INSTDIR\KernelEx.dll"
  WriteRegStr HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx" "EntryPoint" "_MprStart@4"
  WriteRegDWORD HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx" "StackSize" 0x1000
  
  ;Store uninstaller key
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\KernelEx" "DisplayName" "KernelExEx ${VERSION}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\KernelEx" "DisplayIcon" "$INSTDIR\uninstall.exe,0"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\KernelEx" "UninstallString" '"$INSTDIR\uninstall.exe"'
  
  ;Write verifier
  !insertmacro KexUpd "verify\${FLAVOUR}\verify.exe" "$INSTDIR" "verify.exe"
  SetOutPath "$INSTDIR"
  SetOverWrite on
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" \
    "KexVerify" "$INSTDIR\verify.exe"
  SetOverwrite lastused
  
  ;Create uninstaller
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  ;Create shortcuts
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
    CreateDirectory "$SMPROGRAMS\$StartMenuFolder"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Release Notes.lnk" "$INSTDIR\Release Notes.txt"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Verify Installation.lnk" "$INSTDIR\verify.exe"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\KernelExEx Home Page.lnk" "https://github.com/Techniix/KernelExEx"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  !insertmacro MUI_STARTMENU_WRITE_END

  SetRebootFlag true

SectionEnd

;--------------------------------
;Optional: game controllers

!define DEVPATH_KEY "Software\Microsoft\Windows\CurrentVersion\Setup"

;a driver folder in DevicePath, so Windows finds its INF when it finds the device
!macro KexDevicePath dir
  ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
  StrCmp $0 "" 0 +2
    StrCpy $0 "$WINDIR\INF"
  ClearErrors
  ${WordFind} "$0" "${dir}" "E+1{" $1
  IfErrors 0 +2
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" "$0;${dir}"
!macroend



;Devices of ours that Windows found no driver for (Other devices) are
;forgotten, so Windows finds them again at the next start, with our INFs.
;Devices that work are left alone. (A device whose wizard was cancelled is
;not kept at all: Windows asks again at every start and finds our INF.)
Function KexChipRedetect
  Push $R0
  Push $R1
  Push $R2
  Push $R3
  Push $R5
  Push $R6
  Push $R7
  StrCpy $R0 0
  kcr_loop:
    EnumRegKey $R1 HKLM "Enum\PCI" $R0
    StrCmp $R1 "" kcr_done
    IntOp $R0 $R0 + 1
    StrCpy $R2 $R1 13
    StrCmp $R2 "VEN_8086&DEV_" 0 kcr_loop
    StrCpy $R3 $R1 4 13
    ClearErrors
    ${WordFind} "${KEXCHIP_IDS0}" ";$R3;" "E+1{" $R2
    IfErrors 0 kcr_ours
    ClearErrors
    ${WordFind} "${KEXCHIP_IDS1}" ";$R3;" "E+1{" $R2
    IfErrors 0 kcr_ours
    !if ${KEXCHIP_NCHUNKS} > 2
    ClearErrors
    ${WordFind} "${KEXCHIP_IDS2}" ";$R3;" "E+1{" $R2
    IfErrors 0 kcr_ours
    !endif
    !if ${KEXCHIP_NCHUNKS} > 3
    ClearErrors
    ${WordFind} "${KEXCHIP_IDS3}" ";$R3;" "E+1{" $R2
    IfErrors 0 kcr_ours
    !endif
    !if ${KEXCHIP_NCHUNKS} > 4
      !error "kexchip_ids.nsh: more than 4 chunks, extend KexChipRedetect"
    !endif
    Goto kcr_loop
  kcr_ours:
    StrCpy $R6 0
    kcr_inst:
      EnumRegKey $R5 HKLM "Enum\PCI\$R1" $R6
      StrCmp $R5 "" kcr_loop
      ReadRegStr $R7 HKLM "Enum\PCI\$R1\$R5" "Class"
      ;no driver: no class yet, or "Unknown" (Other devices, "do not install")
      StrCmp $R7 "" +2
      StrCmp $R7 "Unknown" 0 kcr_keep
        DetailPrint "Will detect again: PCI\$R1"
        DeleteRegKey HKLM "Enum\PCI\$R1\$R5"
        Goto kcr_inst
      kcr_keep:
      IntOp $R6 $R6 + 1
      Goto kcr_inst
  kcr_done:
  Pop $R7
  Pop $R6
  Pop $R5
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd

;Every IDE channel device node (MF\GOODPRIMARY / MF\GOODSECONDARY) that runs
;ESDI_506.PDR gets kexata.mpd instead ($R9 "on"), or back ($R9 "off"); the
;old values are kept beside the new ones. Takes effect at the next start.
!macro KEXATA_SWITCH un
Function ${un}KexAtaSwitch
  Push $R0
  Push $R1
  Push $R2
  Push $R3
  Push $R4
  Push $R5
  StrCpy $R0 0
  kas_child:
    EnumRegKey $R1 HKLM "Enum\MF" $R0
    StrCmp $R1 "" kas_done
    IntOp $R0 $R0 + 1
    StrCpy $R2 0
    kas_inst:
      EnumRegKey $R3 HKLM "Enum\MF\$R1" $R2
      StrCmp $R3 "" kas_child
      IntOp $R2 $R2 + 1
      ReadRegStr $R4 HKLM "Enum\MF\$R1\$R3" "HardwareID"
      ClearErrors
      ${${un}WordFind} "$R4" "GOODPRIMARY" "E+1{" $R5
      IfErrors 0 kas_ide
      ClearErrors
      ${${un}WordFind} "$R4" "GOODSECONDARY" "E+1{" $R5
      IfErrors kas_inst
    kas_ide:
      ReadRegStr $R4 HKLM "Enum\MF\$R1\$R3" "Driver"
      StrCmp $R4 "" kas_inst
      StrCpy $R4 "System\CurrentControlSet\Services\Class\$R4"
      StrCmp $R9 "on" 0 kas_off
        ReadRegStr $R5 HKLM $R4 "PortDriver"
        StrCmp $R5 "ESDI_506.pdr" +2
        StrCmp $R5 "esdi_506.pdr" 0 kas_inst
        DetailPrint "IDE channel $R1: kexata.mpd"
        WriteRegStr HKLM $R4 "KexOldPortDriver" $R5
        ReadRegStr $R5 HKLM $R4 "DriverDesc"
        WriteRegStr HKLM $R4 "KexOldDriverDesc" $R5
        ReadRegStr $R5 HKLM $R4 "InfPath"
        WriteRegStr HKLM $R4 "KexOldInfPath" $R5
        ReadRegStr $R5 HKLM $R4 "InfSection"
        WriteRegStr HKLM $R4 "KexOldInfSection" $R5
        WriteRegStr HKLM $R4 "PortDriver" "kexata.mpd"
        WriteRegStr HKLM $R4 "DriverDesc" "IDE channel (KernelExEx, 48-bit LBA)"
        WriteRegStr HKLM $R4 "InfPath" "KEXATA.INF"
        WriteRegStr HKLM $R4 "InfSection" "KexAta"
        Goto kas_inst
      kas_off:
        ReadRegStr $R5 HKLM $R4 "KexOldPortDriver"
        StrCmp $R5 "" kas_inst
        DetailPrint "IDE channel $R1: $R5"
        WriteRegStr HKLM $R4 "PortDriver" $R5
        ReadRegStr $R5 HKLM $R4 "KexOldDriverDesc"
        WriteRegStr HKLM $R4 "DriverDesc" $R5
        ReadRegStr $R5 HKLM $R4 "KexOldInfPath"
        WriteRegStr HKLM $R4 "InfPath" $R5
        ReadRegStr $R5 HKLM $R4 "KexOldInfSection"
        WriteRegStr HKLM $R4 "InfSection" $R5
        DeleteRegValue HKLM $R4 "KexOldPortDriver"
        DeleteRegValue HKLM $R4 "KexOldDriverDesc"
        DeleteRegValue HKLM $R4 "KexOldInfPath"
        DeleteRegValue HKLM $R4 "KexOldInfSection"
        Goto kas_inst
  kas_done:
  Pop $R5
  Pop $R4
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd
!macroend
!insertmacro KEXATA_SWITCH ""
!insertmacro KEXATA_SWITCH "un."

;USB 2.0 controllers Windows found no driver for are forgotten, so Windows
;finds them again at the next start, with our INF (as KexChipRedetect does).
Function KexEhciRedetect
  Push $R0
  Push $R1
  Push $R2
  Push $R5
  Push $R6
  Push $R7
  StrCpy $R0 0
  ker_loop:
    EnumRegKey $R1 HKLM "Enum\PCI" $R0
    StrCmp $R1 "" ker_done
    IntOp $R0 $R0 + 1
    StrCpy $R6 0
    ker_inst:
      EnumRegKey $R5 HKLM "Enum\PCI\$R1" $R6
      StrCmp $R5 "" ker_loop
      ReadRegStr $R2 HKLM "Enum\PCI\$R1\$R5" "CompatibleIDs"
      ClearErrors
      ${WordFind} "$R2" "CC_0C0320" "E+1{" $R7
      IfErrors ker_keep
      ReadRegStr $R7 HKLM "Enum\PCI\$R1\$R5" "Class"
      StrCmp $R7 "" +2
      StrCmp $R7 "Unknown" 0 ker_keep
        DetailPrint "Will detect again: PCI\$R1"
        DeleteRegKey HKLM "Enum\PCI\$R1\$R5"
        Goto ker_inst
      ker_keep:
      IntOp $R6 $R6 + 1
      Goto ker_inst
  ker_done:
  Pop $R7
  Pop $R6
  Pop $R5
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd



LangString DESC_GRPHW ${LANG_ENGLISH} "Drivers for hardware Windows 98 has none for, or drives badly. Each one is only used when Windows finds the device it is for."
LangString DESC_GRPSTOR ${LANG_ENGLISH} "Big hard disks, USB 2.0 and USB storage."
LangString DESC_GRPCHIP ${LANG_ENGLISH} "Chipset device names and onboard sound."
LangString DESC_GRPWIFI ${LANG_ENGLISH} "Wi-Fi with WPA2 for USB adapters, with a taskbar icon and a Control Panel icon to choose a network and type its password."
LangString DESC_GRPVM ${LANG_ENGLISH} "For running Windows 98 in a virtual machine."
LangString DESC_KEXVIO ${LANG_ENGLISH} "The virtio network adapter of QEMU/KVM, Proxmox and VirtualBox (virtio-net): faster than an emulated network card. OpenBSD's vio driver."
LangString DESC_KEXAHCIBOOT ${LANG_ENGLISH} "Also runs the disk Windows starts from through the AHCI driver instead of the slow BIOS route (MS-DOS compatibility mode): faster disk access. Advanced: if Windows then no longer starts, choose Command prompt only in the start menu (F8) and type DEL C:\WINDOWS\SYSTEM\IOSUBSYS\KEXAHCI.MPD"
LangString DESC_USBWDMCOM ${LANG_ENGLISH} "USB serial adapters (CDC-ACM and common adapter chips) as COM ports, for terminal programs, modems, microcontroller boards. usb-wdm-free by yeokm1 (GPLv2+)."
LangString DESC_USBWDMPRN ${LANG_ENGLISH} "USB printers and USB-to-parallel cables as printer ports USB001, USB002 ...; then add the printer by hand (Add Printer, port USB001). Most current printers have no Windows 98 driver. usb-wdm-free by yeokm1 (GPLv2+)."
LangString DESC_USBWDMNET ${LANG_ENGLISH} "Realtek RTL8152/8153/8156/8157, ASIX AX88179/AX88772 and CoreChips SR9700/SR9800 USB Ethernet adapters, with their own chip drivers. usb-wdm-free by yeokm1 (GPLv2+)."
LangString DESC_USBWDMUVC ${LANG_ENGLISH} "USB webcams (USB Video Class), such as most laptop cameras. On Windows' own USB ports and, from test build 41 (first try), through KernelExEx's USB 2.0 driver. usb-wdm-free by yeokm1 (GPLv2+)."
LangString DESC_USBWDMAUD ${LANG_ENGLISH} "USB Audio Class 2.0 sound devices and USB MIDI keyboards and interfaces (USB Audio 1.0 devices use Windows' own driver). Audio needs isochronous USB transfers: Windows' own USB ports and, from test build 41 (first try), KernelExEx's USB 2.0 driver. usb-wdm-free by yeokm1 (GPLv2+)."
LangString DESC_USBWDMABS ${LANG_ENGLISH} "Absolute pointing devices such as the USB tablet of QEMU and other virtual machines: the pointer follows the host's mouse. usb-wdm-free by yeokm1 (GPLv2+)."
LangString DESC_USBWDMLIBUSB ${LANG_ENGLISH} "libusb-win32 0.1.12.2, the driver and library some programs use to talk to USB devices directly. usb-wdm-free by yeokm1 (GPLv2+)."
LangString DESC_GRPUSBWDM ${LANG_ENGLISH} "USB class drivers from the usb-wdm-free project by yeokm1 (GPL-2.0-or-later), shipped as that project built them: serial adapters, printers, more USB Ethernet adapters, webcams, USB audio 2.0 and MIDI, absolute pointers, libusb."
LangString DESC_KEXAHCI ${LANG_ENGLISH} "SATA hard disks, SSDs and DVD drives on boards whose SATA controller is in AHCI mode (most boards since 2008; Windows 98 does not see those disks at all). Not needed when the BIOS has the controller in IDE mode."
LangString DESC_KEXSDHC ${LANG_ENGLISH} "Built-in SD card readers (Ricoh, O2Micro, JMicron, TI, Intel and other standard SD host controllers, such as the Latitude E6510's): SD, SDHC and SDXC cards appear as a removable drive. Not MMC cards, not USB card readers (those use USB mass storage)."
LangString DESC_KEXNVME ${LANG_ENGLISH} "NVMe SSDs: M.2 NVMe drives and PCIe SSD cards (Windows 98 does not see them at all). For a second drive: booting Windows 98 from an NVMe SSD needs a BIOS that can boot from it."
LangString DESC_KEXACPI ${LANG_ENGLISH} "For laptops: shows the battery's charge and time left on the taskbar, warns when it runs low, and can shut down when it is nearly empty or turn the screen off when the lid closes. For laptops whose battery Windows 98 cannot read (most from 2005 on). Not needed on a desktop."
LangString DESC_KEXTOUCH ${LANG_ENGLISH} "For laptops: ALPS touchpads get tap-to-click, two-finger and edge scrolling; TrackPoints scroll with the middle button; other PS/2 mice get the wheel. Replaces the standard PS/2 mouse driver (uninstalling puts it back). Settings in the Start menu."
LangString DESC_KEXINFO ${LANG_ENGLISH} "A hardware report (Start menu: Hardware report): every device with its IDs, driver, problems and resources, the firmware, and the KernelExEx driver logs, in C:\KEXINFO.TXT for bug reports."
LangString DESC_KEXRES ${LANG_ENGLISH} "For laptops with Intel graphics whose video BIOS does not offer the screen's own resolution (such as 1366x768 or 1600x900): at every start, before Windows, KEXRES.EXE adds it to the BIOS's mode list in memory, so WINVBE, Velocity9x and DOS programs can use it. Nothing is written to any chip; on other computers it does nothing. Its report is C:\KEXRES.TXT."
LangString DESC_KEXV9X ${LANG_ENGLISH} "Velocity9x by Michael Dale: a display driver for Intel GMA and HD Graphics (including the Dell Latitude E6510's Intel HD) that uses the chip itself for DirectDraw, Direct3D, OpenGL and Glide games, instead of WINVBE's software drawing. Experimental on Intel HD laptops; the panel's own resolution needs its video BIOS to list it. If the screen stays black after the restart: start in Safe Mode (F8) and follow drivers\display\velocity9x\RECOVER.TXT."
LangString DESC_KEXGUEST ${LANG_ENGLISH} "For Windows 98 in a virtual machine (QEMU, VirtualBox, VMware, 86Box...): shares the clipboard with the host, copies files both ways (Send To > Host), and lets the host run programs, through the first serial port connected to kexguest_host.py on the host (see kexguest\README.TXT). Does nothing on a real computer."
LangString DESC_KEXD3D ${LANG_ENGLISH} "Wine9x by JHRobotics: Direct3D 8 and 9 (games from about 2001 to 2006) drawn through the display driver's OpenGL, e.g. WINVBE's. Most games also need the DirectX 9.0c runtime (from Microsoft). Install DirectX before or after KernelExEx: Microsoft's files are not changed. A program can be sent back to them under HKLM\Software\D9Switcher (e.g. game.exe = system). Software rendering: older and simpler games run best."
LangString DESC_KEXIDLE ${LANG_ENGLISH} "Lets the processor rest when Windows has nothing to do (Windows 98 keeps it busy otherwise): a cooler, quieter computer and a longer battery life. Runs kexidle.exe at start-up; kexidle /stop ends it."
LangString DESC_KEXKEYS ${LANG_ENGLISH} "Makes laptop Fn volume/mute keys and USB keyboard media keys work: volume up/down and mute change the master volume; play/stop/next/previous control Winamp."
LangString DESC_KEXMEMX ${LANG_ENGLISH} "Lets Windows 98 SE use up to 2 GB of RAM by patching its memory manager (VMM32.VXD; the original is kept and comes back when this is removed). Builds on Rudolph R. Loew's PATCHMEM. Experimental, tested in an emulator: if Windows does not start afterwards, start from the KernelExEx install stick, which offers to undo it."
LangString DESC_KEXMEMA ${LANG_ENGLISH} "Like 'Use up to 2 GB', but for all the RAM Windows can address: up to about 3.5 GB (a 32-bit PC maps the rest above 4 GB). Tested in an emulator with 2, 3 and 3.5 GB. Same patch, same undo."
LangString DESC_KEXRAM ${LANG_ENGLISH} "Makes a RAM disk (drive Z:) from the RAM Windows 98 cannot use: above the memory limit (see the options above) and above 4 GB, and puts the swap file on it. Useful with more RAM than Windows can address (e.g. 4-8 GB): needs at least 1.125 GB unused (the swap file is limited to 1 GB). Its contents are lost at every restart. Experimental, tested in an emulator; needs a CPU with PSE-36 for RAM above 4 GB (Pentium III and later)."
LangString DESC_KEXMEM ${LANG_ENGLISH} "For computers with more than 1 GB of RAM: Windows 98 and ME crash or say 'Insufficient memory' at start-up with that much. This makes Windows use the first 1 GB (adds KEXMEM.SYS to CONFIG.SYS). Takes effect after a restart."
LangString DESC_KEXFAT ${LANG_ENGLISH} "Reads SD cards, USB sticks and disks formatted exFAT (cards over 32 GB come that way): they get a drive letter and open in Explorer and in programs. Read-only for now: copying files onto them is not possible yet. Experimental."
LangString DESC_KEXVMM ${LANG_ENGLISH} "The mouse pointer moves in and out of the virtual machine's window freely, with no need to click into it or press keys to release it. For QEMU (the default PC machine) and VMware. Does nothing on a real PC."
LangString DESC_GRPINET ${LANG_ENGLISH} "Internet helpers."
LangString DESC_KEXCHIP ${LANG_ENGLISH} "Names every part of Intel chipsets newer than Windows 98 (ICH2 to ICH10: SMBus, LPC, USB, IDE/SATA, bridges) so Device Manager shows no unknown devices, and sets them up with Windows' own drivers."
LangString DESC_KEXATA ${LANG_ENGLISH} "Hard disks over 128 GB on IDE and SATA (in IDE mode) ports. Windows 98's own IDE driver goes wrong past 128 GB and can overwrite the start of the disk. This replaces it on every IDE channel, the Windows disk included, and also runs CD and DVD drives. Uninstalling puts Windows' driver back."
LangString DESC_KEXUMASS ${LANG_ENGLISH} "USB flash drives, USB hard disks, card readers and USB CD/DVD drives, with no driver disk: Windows 98 has none for them. Works on USB 1.1 ports and, with the USB 2.0 driver, at USB 2.0 speed. Windows may ask for the Windows 98 CD the first time."
LangString DESC_KEXEHCI ${LANG_ENGLISH} "USB 2.0 speed for the USB 2.0 ports of any EHCI controller (the Intel ICH4 to ICH10 and later chipsets, VIA, NEC and other add-in cards). Windows 98 runs them at USB 1.1 speed only. USB 1.1 mice, keyboards and printers stay on Windows' own drivers."
LangString DESC_KEXAC97 ${LANG_ENGLISH} "Sound for onboard AC'97 audio (Intel ICH to ICH7, nVidia nForce 1 to 4, AMD-8111) with any AC'97 codec, such as the Realtek ALC655 on the MSI 848P Neo2-V. Windows 98 has no driver for these."
LangString DESC_KEXVESA ${LANG_ENGLISH} "WINVBE by ages2001: a display driver for graphics cards Windows 98 has no driver for (e.g. Intel HD Graphics in the Dell Latitude E6510), through the card's VESA BIOS: the panel's own resolution (also on Intel HD panels the BIOS does not list), resolution changes without a restart, DirectDraw, software Direct3D 7 and OpenGL 2.1. Cards with their maker's driver are left alone. Takes effect after a restart; if the screen stays black, start in Safe Mode and pick another driver."
LangString DESC_KEXHDA ${LANG_ENGLISH} "Sound for Intel High Definition Audio (most PCs and laptops from 2005 on, e.g. the Dell Vostro 1440 with its IDT codec): speaker, headphones and line out, with volume control. Windows 98 has no driver for these."
LangString DESC_NETDRV ${LANG_ENGLISH} "Drivers for network adapters Windows 98 has none for, from the BSD systems."
LangString DESC_KEXRNDIS ${LANG_ENGLISH} "USB network adapters that speak RNDIS, including USB tethering from an Android phone, with OpenBSD's urndis driver."
LangString DESC_KEXCDCE ${LANG_ENGLISH} "USB Ethernet adapters that follow the CDC Ethernet standard (many USB-C and Realtek RTL8152/8153 adapters)."
LangString DESC_KEXRTWN ${LANG_ENGLISH} "Wi-Fi with WPA2 for Realtek USB adapters: RTL8188CU/EU/FU, RTL8192CU/EU, RTL8723BU, RTL8812AU and RTL8821AU, including TP-Link Archer T2U, T2U Plus and T2U Nano, TL-WN722N v2/v3 and TL-WN725N. FreeBSD's rtwn driver with OpenBSD's wireless stack. Choose the network from the Wi-Fi icon on the taskbar or in Control Panel."
LangString DESC_KEXURTWN ${LANG_ENGLISH} "Wi-Fi with WPA2 for the Realtek USB adapters FreeBSD's rtwn does not list, with OpenBSD's urtwn driver and wireless stack."
LangString DESC_KEXRL ${LANG_ENGLISH} "Realtek RTL8139, RTL8139C/C+/D, RTL8100/8100C and RTL8101L 10/100 adapters, onboard or on a card (D-Link DFE-530TX+/538TX, SMC 1211TX and many others). Our own driver: Windows 98 has none for these."
LangString DESC_KEXEM ${LANG_ENGLISH} "Intel PRO/1000 gigabit adapters (82540 to I350, ICH/PCH onboard), with OpenBSD's em driver. Windows uses it when it finds one."
LangString DESC_KEXATHN ${LANG_ENGLISH} "Atheros 802.11n Wi-Fi cards inside laptops and PCs (AR9285 in the Dell Latitude E6510, AR9280, AR9287, AR5416/5418, AR9160, AR9227, AR2427), with OpenBSD's athn driver. No firmware needed."

LangString DESC_GAMEPAD ${LANG_ENGLISH} "Support for modern game controllers."
LangString DESC_XINPUT ${LANG_ENGLISH} "XInput (xinput1_3.dll) for games that need it. Works with any controller Windows sees; layouts follow the SDL controller database."
LangString DESC_KEXPAD ${LANG_ENGLISH} "Driver for Xbox 360 and compatible USB pads (8BitDo, PowerA, PDP, Hori and others). Windows uses it when you plug one in."

LangString DESC_TIMESYNC ${LANG_ENGLISH} "Sets the clock from internet time servers every 6 hours. Secure websites need a correct clock. Settings: HKLM\Software\KernelEx\TimeSync."

;--------------------------------
;Optional: Protoweb proxy (off unless the user ticks it)
;Sends plain HTTP and FTP through Protoweb's archive proxy. HTTPS is left
;direct, so the TLS stack still reaches the real web. The previous settings
;are saved and put back on uninstall.

!define PW_PROXY "http=wayback.protoweb.org:7851;ftp=wayback.protoweb.org:7851"

LangString DESC_PROTOWEB ${LANG_ENGLISH} "Browse restored 1990s websites. Plain HTTP and FTP go through wayback.protoweb.org:7851; HTTPS stays direct. Your old proxy settings are restored on uninstall."
;--------------------------------
;The Wi-Fi program: taskbar icon and window (kexwifi.exe) and its Control
;Panel icon (kexwifi.cpl), installed with either Wi-Fi driver.

Function KexWifiProgram
  ;the tray icon and an open Control Panel hold these files open
  !insertmacro KexUpd "kexwifi\kexwifi.exe" "$INSTDIR" "kexwifi.exe"
  !insertmacro KexUpd "kexwifi\kexwifi.cpl" "$SYSDIR" "kexwifi.cpl"
  ;the .cpl finds kexwifi.exe beside itself: a copy in SYSTEM too
  !insertmacro KexUpd "kexwifi\kexwifi.exe" "$SYSDIR" "kexwifi.exe"
  SetOutPath "$INSTDIR"
  ReadRegDWORD $0 HKLM "Software\KernelEx\WiFi" "TrayIcon"
  StrCmp $0 "0" +2
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexWifi" '"$SYSDIR\kexwifi.exe" /tray'
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
    CreateDirectory "$SMPROGRAMS\$StartMenuFolder"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Wi-Fi.lnk" "$SYSDIR\kexwifi.exe"
  !insertmacro MUI_STARTMENU_WRITE_END
  WriteRegStr HKLM "Software\KernelEx\Components" "KexWifi" "1"
FunctionEnd

;--------------------------------
;Driver INFs for Windows' INF folder, made by toolchain/infother.py at build time

!include "infother.nsh"

;--------------------------------
;Optional components, grouped as the components page shows them

SectionGroup "Hardware drivers" SECGRPHW

SectionGroup "Disks and USB" SECGRPSTOR
Section /o "Disks over 128 GB (IDE and SATA in IDE mode)" SECKEXATA
  SectionIn 2
  ;an NT SCSI miniport for Windows 98's SCSIPORT, in place of ESDI_506.PDR on
  ;every IDE channel: Windows' own driver wraps around past 128 GB and
  ;overwrites the start of the disk
  SetOutPath "$SYSDIR\IOSUBSYS"
  File "drivers\storage\kexata.mpd"
  SetOutPath "$INSTDIR\drivers\storage"
  File "drivers\storage\kexata.mpd"
  File "drivers\storage\kexata.inf"
  SetOutPath "$WINDIR\INF"
  File "drivers\storage\kexata.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\storage"
  StrCpy $R9 "on"
  Call KexAtaSwitch
  WriteRegStr HKLM "Software\KernelEx\Components" "KexAta" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexata
SectionEnd

Section /o "SATA disks in AHCI mode" SECKEXAHCI
  SectionIn 2
  ;an NT SCSI miniport for Windows 98's SCSIPORT: Windows 98 has no driver at all
  ;for SATA controllers in AHCI mode, the default on most boards since 2008
  SetOutPath "$INSTDIR\drivers\storage"
  File "drivers\storage\kexahci.mpd"
  File "drivers\storage\kexahci.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\storage"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexAhci" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexahci
SectionEnd

Section /o "Boot disk through the AHCI driver too (advanced)" SECKEXAHCIBOOT
  ;Windows 98 starts from an AHCI disk through the BIOS (MS-DOS compatibility mode:
  ;slow, and every disk access stops the system). Windows met the AHCI controller
  ;before KernelExEx and never offers it a driver again; kexinfo /reinstall /ahci makes
  ;it forget the AHCI controllers too, so at the next start kexahci takes the boot
  ;disk over (tested in QEMU: Windows starts from an AHCI disk and runs it through
  ;kexahci). Recovery if Windows no longer starts: Command prompt only (F8), then
  ;DEL C:\WINDOWS\SYSTEM\IOSUBSYS\KEXAHCI.MPD
  SetOutPath "$INSTDIR\drivers\storage"
  File "drivers\storage\kexahci.mpd"
  File "drivers\storage\kexahci.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\storage"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexAhci" "1"
  !insertmacro KexInfOther_kexahci
  StrCpy $KexReinstallAll "/ahci"
SectionEnd

Section /o "NVMe SSDs (M.2, PCIe)" SECKEXNVME
  SectionIn 2
  ;an NT SCSI miniport for Windows 98's SCSIPORT: Windows 98 has no NVMe driver
  SetOutPath "$INSTDIR\drivers\storage"
  File "drivers\storage\kexnvme.mpd"
  File "drivers\storage\kexnvme.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\storage"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexNvme" "1"
  !insertmacro KexInfOther_kexnvme
SectionEnd

Section /o "SD card readers (built-in, PCI)" SECKEXSDHC
  SectionIn 2
  ;an NT SCSI miniport for SCSIPORT, as NVMe: the card is a removable disk
  SetOutPath "$INSTDIR\drivers\storage"
  File "drivers\storage\kexsdhc.mpd"
  File "drivers\storage\kexsdhc.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\storage"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexSdhc" "1"
  !insertmacro KexInfOther_kexsdhc
SectionEnd

Section /o "USB 2.0 speed" SECKEXEHCI
  SectionIn 2
  ;a WDM bus driver: Windows finds it in this folder when it finds the USB 2.0 controller
  SetOutPath "$INSTDIR\drivers\usb2"
  File "drivers\usb2\kexehci.sys"
  File "drivers\usb2\kexehci.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usb2"
  Call KexEhciRedetect
  WriteRegStr HKLM "Software\KernelEx\Components" "KexEhci" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexehci
SectionEnd

Section /o "USB flash drives, disks and card readers" SECKEXUMASS
  SectionIn 1 2
  ;function driver for USB mass storage; Windows' own NTMAP (from the
  ;Windows 98 SE CD) connects the disks to Windows
  SetOutPath "$INSTDIR\drivers\usbstor"
  File "drivers\usbstor\kexumass.sys"
  File "drivers\usbstor\kexumass.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbstor"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexUmass" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexumass
SectionEnd

Section /o "exFAT drives (read-only, experimental)" SECKEXFAT
  ;not ticked by any install type yet: reading is tested, writing is not done
  ;KEXFAT.VXD: a file system driver for exFAT (SD cards over 32 GB, most
  ;sticks sold today); it also gives exFAT partitions a drive letter, which
  ;Windows 98 does not. It is loaded at boot as a static VxD.
  !insertmacro KexUpd "fs\exfat\KEXFAT.VXD" "$INSTDIR" "KEXFAT.VXD"
  SetOutPath "$INSTDIR"
  WriteRegStr HKLM "System\CurrentControlSet\Services\VxD\KEXFAT" "StaticVxD" "$INSTDIR\KEXFAT.VXD"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexFat" "1"
  SetRebootFlag true
SectionEnd

SectionGroupEnd

SectionGroup "Chipset and sound" SECGRPCHIP
Section /o "Intel chipsets (names every device)" SECKEXCHIP
  SectionIn 2
  ;INFs only: they name the chipset's devices and load Windows' own drivers
  SetOutPath "$INSTDIR\drivers\chipset"
  File "drivers\chipset\kexchip.inf"
  File "drivers\chipset\kexide.inf"
  File "drivers\chipset\kexuhci.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\chipset"
  Call KexChipRedetect
  WriteRegStr HKLM "Software\KernelEx\Components" "KexChip" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexchip
  !insertmacro KexInfOther_kexide
  !insertmacro KexInfOther_kexuhci
SectionEnd

Section /o "AC'97 onboard sound" SECKEXAC97
  SectionIn 2
  ;a WDM audio driver: Windows finds it in this folder when it finds the audio device
  SetOutPath "$INSTDIR\drivers\audio"
  File "drivers\audio\kexac97.sys"
  File "drivers\audio\kexac97.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\audio"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexAc97" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexac97
  ;Windows' WDM audio files (PortCls and friends) come from the Windows CD
  IfFileExists "$WINDIR\system32\drivers\portcls.sys" ac97_wdm_ok
    Call KexAc97Repair
    MessageBox MB_ICONINFORMATION|MB_OK "Your PC has not had a WDM sound driver before. When Windows sets up the sound card (after the restart), it asks for the Windows 98 CD for its sound system files (portcls.sys and others). Have the CD ready, or point Windows to the folder that holds its setup files (for example C:\WINDOWS\OPTIONS\CABS)." /SD IDOK
  ac97_wdm_ok:
SectionEnd

Section /o "HD Audio onboard sound (Intel, laptops)" SECKEXHDA
  SectionIn 2
  ;a WDM audio driver for Intel High Definition Audio (ICH6 and later) with any
  ;HD Audio codec: speaker, headphones (they silence the speaker) and line out
  SetOutPath "$INSTDIR\drivers\audio"
  File "drivers\audio\kexhda.sys"
  File "drivers\audio\kexhda.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\audio"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexHda" "1"
  !insertmacro KexInfOther_kexhda
  IfFileExists "$WINDIR\system32\drivers\portcls.sys" hda_wdm_ok
    MessageBox MB_ICONINFORMATION|MB_OK "Your PC has not had a WDM sound driver before. When Windows sets up the sound card (after the restart), it asks for the Windows 98 CD for its sound system files (portcls.sys and others). Have the CD ready, or point Windows to the folder that holds its setup files (for example C:\WINDOWS\OPTIONS\CABS)." /SD IDOK
  hda_wdm_ok:
SectionEnd

Section /o "VESA display driver: WINVBE (any graphics card, DirectDraw, Direct3D, OpenGL)" SECKEXVESA
  ;WINVBE by ages2001 (GPLv3, a separate program shipped beside KernelExEx; source:
  ;drivers/display/build_winvbe.sh): a DIB engine display driver through the card's
  ;VESA BIOS, with a DirectDraw HAL, a software Direct3D 7 HAL and an OpenGL 2.1 ICD
  ;(Mesa), plus our Intel HD panel native resolution (winvbe/kex-intel.patch).
  ;It replaces the vesamini driver of our earlier builds.
  SetOutPath "$INSTDIR\drivers\display\winvbe"
  File "drivers\display\winvbe\winvbe.inf"
  File "drivers\display\winvbe\WINVBE.DRV"
  File "drivers\display\winvbe\WINVBE.386"
  File "drivers\display\winvbe\915PATCH.VXD"
  File "drivers\display\winvbe\WVBDD32.DLL"
  File "drivers\display\winvbe\WVBGL32.DLL"
  File "drivers\display\winvbe\WVBGLX.DLL"
  File "drivers\display\winvbe\WVBGLS.DLL"
  File "drivers\display\winvbe\WINVBECF.EXE"
  File "drivers\display\winvbe\WVBPOWER.SCR"
  File "drivers\display\winvbe\LICENSE.TXT"
  File "drivers\display\winvbe\MESA.TXT"
  File "drivers\display\winvbe\X86EMU.TXT"
  File "drivers\display\winvbe\README.TXT"
  SetOutPath "$INSTDIR"
  ;our earlier vesamini package: its INF would still win for the cards it names
  Delete "$WINDIR\INF\KernelExExkexvesa.inf"
  Delete "$WINDIR\INF\KernelExExkexvesa.PNF"
  Delete "$WINDIR\INF\OTHER\KernelExExkexvesa.inf"
  Delete "$INSTDIR\drivers\display\kexvesa.inf"
  Delete "$INSTDIR\drivers\display\vesamini.drv"
  Delete "$INSTDIR\drivers\display\vesamini.vxd"
  Delete "$INSTDIR\drivers\display\LICENSE.vesa.txt"
  !insertmacro KexDevicePath "$INSTDIR\drivers\display\winvbe"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexVesa" "1"
  !insertmacro KexInfOther_winvbe
  Call KexVesaRedetect
SectionEnd

;Velocity9x by Michael Dale (GPL-3.0, a separate program shipped beside KernelExEx; its
;release zip, pinned and checked: toolchain/fetch_velocity9x.py): an accelerated display
;driver for Intel GMA and HD Graphics (the E6510's 8086:0046 among them): DirectDraw,
;Direct3D, OpenGL and Glide on the chip's own engines. Its INF names the chips exactly,
;so Windows prefers it to WINVBE's class match for them.
Section /o "Accelerated display for Intel graphics: Velocity9x (experimental)" SECKEXV9X
  SetOutPath "$INSTDIR\drivers\display\velocity9x"
  File "drivers\display\velocity9x\ATI3DCIF.DLL"
  File "drivers\display\velocity9x\FIRSTBOOT.TXT"
  File "drivers\display\velocity9x\GLIDE2X.DLL"
  File "drivers\display\velocity9x\GLIDE3X.DLL"
  File "drivers\display\velocity9x\INSTALL.TXT"
  File "drivers\display\velocity9x\MANIFEST.TXT"
  File "drivers\display\velocity9x\NOTICES.TXT"
  File "drivers\display\velocity9x\RECOVER.TXT"
  File "drivers\display\velocity9x\SHA256.TXT"
  File "drivers\display\velocity9x\SOURCE.TXT"
  File "drivers\display\velocity9x\V9X16LD.EXE"
  File "drivers\display\velocity9x\V9X3D.BAT"
  File "drivers\display\velocity9x\V9XARM.BAT"
  File "drivers\display\velocity9x\V9XARM5.BAT"
  File "drivers\display\velocity9x\V9XARM6.BAT"
  File "drivers\display\velocity9x\V9XCOPY.BAT"
  File "drivers\display\velocity9x\V9XDDP.EXE"
  File "drivers\display\velocity9x\V9XDISP.DRV"
  File "drivers\display\velocity9x\V9XFIX.BAT"
  File "drivers\display\velocity9x\V9XGDI.EXE"
  File "drivers\display\velocity9x\V9XGL.DLL"
  File "drivers\display\velocity9x\V9XHAL.DLL"
  File "drivers\display\velocity9x\V9XMINI.VXD"
  File "drivers\display\velocity9x\V9XMSW.EXE"
  File "drivers\display\velocity9x\V9XPAL.EXE"
  File "drivers\display\velocity9x\V9XPROBE.VXD"
  File "drivers\display\velocity9x\V9XPWR.EXE"
  File "drivers\display\velocity9x\V9XSET.EXE"
  File "drivers\display\velocity9x\V9XSETP.DLL"
  File "drivers\display\velocity9x\V9XSTAGE.EXE"
  File "drivers\display\velocity9x\V9XTRACE.EXE"
  File "drivers\display\velocity9x\V9XUPD.EXE"
  File "drivers\display\velocity9x\V9XWND.EXE"
  File "drivers\display\velocity9x\VELOCITY9X.INF"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\display\velocity9x"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexV9X" "1"
  !insertmacro KexInfOther_velocity9x
  Call KexVesaRedetect
SectionEnd

;KEXRES.EXE (ours; mode-table formats from 915resolution, public domain): run from
;AUTOEXEC.BAT before Windows, it rewrites a too-big mode of each colour depth in the
;RAM copy of an Intel video BIOS to the panel's native resolution (EDID/VBT), so
;WINVBE, Velocity9x and DOS programs are offered it. Nothing is written to any chip;
;it does nothing on other graphics or when the BIOS already lists the size.
Section /o "Native panel resolution for Intel graphics (video BIOS mode patch)" SECKEXRES
  !insertmacro KexUpd "media\KEXRES.EXE" "$WINDIR" "KEXRES.EXE"
  SetOutPath "$INSTDIR"
  StrCpy $R9 $WINDIR 3
  StrCpy $R8 "0"
  StrCpy $R5 ""
  ClearErrors
  FileOpen $R0 "$R9AUTOEXEC.BAT" r
  IfErrors kexres_add
  kexres_scan:
    FileRead $R0 $R1
    IfErrors kexres_scanned
    StrCpy $R5 $R1
    ${WordFind} "$R1" "KEXRES.EXE" "E+1{" $R2
    IfErrors kexres_scan
    StrCpy $R8 "1"
  kexres_scanned:
  FileClose $R0
  kexres_add:
  StrCmp $R8 "1" kexres_done
  SetFileAttributes "$R9AUTOEXEC.BAT" NORMAL
  FileOpen $R0 "$R9AUTOEXEC.BAT" a
  FileSeek $R0 0 END
  ;the last line may lack its line end
  StrCpy $R2 $R5 1 -1
  StrCmp $R5 "" kexres_line
  StrCmp $R2 "$\n" kexres_line
  FileWrite $R0 "$\r$\n"
  kexres_line:
  FileWrite $R0 "$WINDIR\KEXRES.EXE$\r$\n"
  FileClose $R0
  kexres_done:
  WriteRegStr HKLM "Software\KernelEx\Components" "KexRes" "1"
  SetRebootFlag true
SectionEnd

;Direct3D 8 and 9 through OpenGL: JHRobotics' Wine9x (LGPL-2.1-or-later, a port of
;Wine 1.7.55's WineD3D; source: toolchain/build_wine9x.sh). Its switcher DLLs go in as
;kexd3d8.dll/kexd3d9.dll and KnownDLLs maps the names d3d8.dll/d3d9.dll to them, so
;Microsoft's own files (from the DirectX runtime) are never moved or changed and
;installing DirectX before or after KernelExEx makes no difference. A full path still
;loads Microsoft's: the switcher's "system" setting per program (HKLM\Software\
;D8Switcher, D9Switcher). DirectDraw and Direct3D 7 stay with the display driver.
!define KNOWNDLLS_KEY "System\CurrentControlSet\Control\SessionManager\KnownDLLs"
!macro KexD3DSwitch N
  ;test build 39 moved Microsoft's d3dN.dll to msd3dN.dll and put the switcher there:
  ;undo that (the switcher is ~60 KB, Microsoft's over 1 MB)
  ReadRegStr $R0 HKLM "Software\KernelEx\Wine9x" "MovedD3D${N}"
  StrCmp $R0 "1" 0 kd${N}_new
  IfFileExists "$SYSDIR\msd3d${N}.dll" 0 kd${N}_new
    StrCpy $R1 0
    ClearErrors
    FileOpen $R0 "$SYSDIR\d3d${N}.dll" r
    IfErrors +3
      FileSeek $R0 0 END $R1
      FileClose $R0
    ClearErrors
    IntCmp $R1 300000 0 0 kd${N}_keepnew
      Delete "$SYSDIR\d3d${N}.dll"
      Rename "$SYSDIR\msd3d${N}.dll" "$SYSDIR\d3d${N}.dll"
      Goto kd${N}_undone
    kd${N}_keepnew:
      ;DirectX was reinstalled since: its new d3dN.dll stays, the old copy goes
      Delete "$SYSDIR\msd3d${N}.dll"
    kd${N}_undone:
    DeleteRegValue HKLM "Software\KernelEx\Wine9x" "MovedD3D${N}"
  kd${N}_new:
  SetOutPath "$SYSDIR"
  File "/oname=kexd3d${N}.dll" "drivers\display\wine9x\d3d${N}_98.dll"
  WriteRegStr HKLM "${KNOWNDLLS_KEY}" "D3D${N}" "kexd3d${N}.dll"
!macroend

!macro un.KexD3DSwitch N
  ReadRegStr $R0 HKLM "${KNOWNDLLS_KEY}" "D3D${N}"
  StrCmp $R0 "kexd3d${N}.dll" 0 +2
    DeleteRegValue HKLM "${KNOWNDLLS_KEY}" "D3D${N}"
  Delete /REBOOTOK "$SYSDIR\kexd3d${N}.dll"
!macroend

Section /o "Direct3D 8 and 9 for games: Wine9x (over the display driver's OpenGL)" SECKEXD3D
  Push $R0
  Push $R1
  SetOutPath "$INSTDIR\drivers\display\wine9x"
  File "drivers\display\wine9x\LICENSE.TXT"
  File "drivers\display\wine9x\NOCRT.TXT"
  File "drivers\display\wine9x\PTHREAD9X.TXT"
  File "drivers\display\wine9x\README.TXT"
  SetOutPath "$SYSDIR"
  File "drivers\display\wine9x\wined3d.dll"
  File "drivers\display\wine9x\wined8.dll"
  File "drivers\display\wine9x\wined9.dll"
  File "drivers\display\wine9x\winedd.dll"
  !insertmacro KexD3DSwitch 8
  !insertmacro KexD3DSwitch 9
  SetOutPath "$INSTDIR"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexD3D" "1"
  Pop $R1
  Pop $R0
SectionEnd

;Graphics cards on Windows' standard VGA driver (or ones our INF names) are
;forgotten, so Windows finds them again at the restart and sets them up from
;WINVBE's INF (and cards on our earlier vesamini). A card with its maker's driver is left alone.
Function KexVesaRedetect
  Push $R0
  Push $R1
  Push $R2
  Push $R3
  Push $R4
  Push $R5
  StrCpy $R0 0
  kvr_loop:
    EnumRegKey $R1 HKLM "Enum\PCI" $R0
    StrCmp $R1 "" kvr_done
    IntOp $R0 $R0 + 1
    StrCpy $R2 0
    kvr_inst:
      EnumRegKey $R3 HKLM "Enum\PCI\$R1" $R2
      StrCmp $R3 "" kvr_loop
      IntOp $R2 $R2 + 1
      ReadRegStr $R4 HKLM "Enum\PCI\$R1\$R3" "Class"
      StrCmp $R4 "DISPLAY" 0 kvr_inst
      ReadRegStr $R4 HKLM "Enum\PCI\$R1\$R3" "Driver"
      StrCpy $R5 ""
      StrCmp $R4 "" +2
        ReadRegStr $R5 HKLM "System\CurrentControlSet\Services\Class\$R4\DEFAULT" "drv"
      StrCmp $R5 "winvbe.drv" kvr_inst
      StrCmp $R5 "vesamini.drv" kvr_forget
      StrCmp $R5 "" kvr_forget
      StrCmp $R5 "vga.drv" kvr_forget
      StrCmp $R5 "framebuf.drv" kvr_forget
      StrCmp $R5 "supervga.drv" kvr_forget
      Goto kvr_inst
      kvr_forget:
        DetailPrint "Will set up again: PCI\$R1"
        DeleteRegKey HKLM "Enum\PCI\$R1\$R3"
        IntOp $R2 $R2 - 1
        Goto kvr_inst
  kvr_done:
  Pop $R5
  Pop $R4
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd

;A sound device that our earlier builds set up without Windows' WDM audio
;files cannot start (Code 2). Detect it again at the restart, so it is set
;up again from the new INF, which brings those files along.
Function KexAc97Repair
  Push $R0
  Push $R1
  Push $R2
  Push $R3
  Push $R4
  StrCpy $R0 0
  kar_loop:
    EnumRegKey $R1 HKLM "Enum\PCI" $R0
    StrCmp $R1 "" kar_done
    IntOp $R0 $R0 + 1
    StrCpy $R2 0
    kar_inst:
      EnumRegKey $R3 HKLM "Enum\PCI\$R1" $R2
      StrCmp $R3 "" kar_loop
      IntOp $R2 $R2 + 1
      ReadRegStr $R4 HKLM "Enum\PCI\$R1\$R3" "Driver"
      StrCmp $R4 "" kar_inst
      ReadRegStr $R4 HKLM "System\CurrentControlSet\Services\Class\$R4" "NTMPDriver"
      StrCmp $R4 "kexac97.sys" 0 kar_inst
        DetailPrint "Will set up again: PCI\$R1"
        DeleteRegKey HKLM "Enum\PCI\$R1\$R3"
        IntOp $R2 $R2 - 1
        Goto kar_inst
  kar_done:
  Pop $R4
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd

Section /o "Laptop battery (ACPI)" SECKEXACPI
  ;KEXACPI.VXD reads the battery, the AC adapter and the lid from the
  ;firmware's ACPI methods (ACPICA inside); Windows loads it from SYSTEM when
  ;kexpower.exe first asks. kexpower.exe: the taskbar icon and window;
  ;kexpower.cpl: the Control Panel icon (it finds kexpower.exe beside itself)
  !insertmacro KexUpd "drivers\acpi\KEXACPI.VXD" "$SYSDIR" "KEXACPI.VXD"
  !insertmacro KexUpd "kexpower\kexpower.exe" "$SYSDIR" "kexpower.exe"
  !insertmacro KexUpd "kexpower\kexpower.cpl" "$SYSDIR" "kexpower.cpl"
  SetOutPath "$INSTDIR"
  ;on a machine without a battery or lid it exits at once
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexPower" '"$SYSDIR\kexpower.exe" /tray'
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
    CreateDirectory "$SMPROGRAMS\$StartMenuFolder"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Battery.lnk" "$SYSDIR\kexpower.exe"
  !insertmacro MUI_STARTMENU_WRITE_END
  WriteRegStr HKLM "Software\KernelEx\Components" "KexAcpi" "1"
SectionEnd

Section "Hardware report tool" SECKEXINFO
  ;in "Recommended" too: a section in no install type is unticked by SetCurInstType 0
  ;in .onInit, so setup /S and the wizard's default never installed it (ramtest,
  ;2026-12-15). Read-only, so ticked by default as intended.
  SectionIn 1 2
  ;kexinfo.exe: writes C:\KEXINFO.TXT (devices, IDs, resources, firmware, driver
  ;logs) for bug reports. KEXDIAG.VXD (loaded only while kexinfo runs) reads
  ;graphics registers and PCI configuration for it, read only; KEXVBE.COM lists
  ;the VESA BIOS's modes
  !insertmacro KexUpd "kexinfo\kexinfo.exe" "$INSTDIR" "kexinfo.exe"
  !insertmacro KexUpd "kexinfo\KEXVBE.COM" "$INSTDIR" "KEXVBE.COM"
  !insertmacro KexUpd "kexinfo\KEXRES.EXE" "$INSTDIR" "KEXRES.EXE"
  !insertmacro KexUpd "kexinfo\KEXDIAG.VXD" "$SYSDIR" "KEXDIAG.VXD"
  SetOutPath "$INSTDIR"
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
    CreateDirectory "$SMPROGRAMS\$StartMenuFolder"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Hardware report.lnk" "$INSTDIR\kexinfo.exe"
  !insertmacro MUI_STARTMENU_WRITE_END
  WriteRegStr HKLM "Software\KernelEx\Components" "KexInfo" "1"
SectionEnd

Section /o "Touchpad and TrackPoint (PS/2)" SECKEXTOUCH
  ;KEXTOUCH.VXD replaces MSMOUSE.VXD for the PS/2 mouse (VMOUSE minidriver):
  ;ALPS touchpads get tapping and scrolling, other PS/2 mice and touchpads
  ;work as IntelliMouse. kextouch.exe: wheel events and the settings window.
  !insertmacro KexUpd "drivers\touch\KEXTOUCH.VXD" "$SYSDIR" "kextouch.vxd"
  !insertmacro KexUpd "drivers\touch\kextouch.exe" "$SYSDIR" "kextouch.exe"
  SetOutPath "$INSTDIR"
  ;the PS/2 mouse's driver key: MouseType PS2 under Class\Mouse
  StrCpy $R0 0
  StrCpy $R2 ""
  kextouch_enum:
    EnumRegKey $R1 HKLM "System\CurrentControlSet\Services\Class\Mouse" $R0
    StrCmp $R1 "" kextouch_enum_done
    IntOp $R0 $R0 + 1
    ReadRegStr $R3 HKLM "System\CurrentControlSet\Services\Class\Mouse\$R1" "MouseType"
    StrCmp $R3 "PS2" 0 kextouch_enum
    StrCpy $R2 $R1
  kextouch_enum_done:
  StrCmp $R2 "" 0 kextouch_found
    MessageBox MB_ICONINFORMATION|MB_OK "No PS/2 mouse or touchpad is installed in Windows, so the touchpad driver was copied but not switched on." /SD IDOK
    Goto kextouch_end
  kextouch_found:
  ReadRegStr $R3 HKLM "System\CurrentControlSet\Services\Class\Mouse\$R2" "MouseDriver"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexTouchKey" $R2
  WriteRegStr HKLM "Software\KernelEx\Components" "KexTouchOldDriver" $R3
  WriteRegStr HKLM "System\CurrentControlSet\Services\Class\Mouse\$R2" "MouseDriver" "kextouch.vxd"
  ReadINIStr $R3 "$WINDIR\system.ini" "386Enh" "mouse"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexTouchOldIni" $R3
  WriteINIStr "$WINDIR\system.ini" "386Enh" "mouse" "*vmouse"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexTouch" '"$SYSDIR\kextouch.exe"'
  !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
    CreateDirectory "$SMPROGRAMS\$StartMenuFolder"
    CreateShortCut "$SMPROGRAMS\$StartMenuFolder\Touchpad settings.lnk" "$SYSDIR\kextouch.exe" "/settings"
  !insertmacro MUI_STARTMENU_WRITE_END
  WriteRegStr HKLM "Software\KernelEx\Components" "KexTouch" "1"
  SetRebootFlag true
  kextouch_end:
SectionEnd

Section /o "CPU idle (cooler, quieter, longer on battery)" SECKEXIDLE
  ;in no install type before, so never ticked in practice (SetCurInstType 0 in .onInit
  ;unticks it): "Full" only, as it has really behaved; ticking it by default is a
  ;decision for its own tests (2026-12-15)
  SectionIn 2
  ;KEXIDLE.VXD + kexidle.exe: an idle-priority thread halts the CPU (HLT) through the
  ;VxD whenever nothing else runs; Windows 98 without ACPI power management spins
  ;instead (drivers/power/kexidle.c)
  !insertmacro KexUpd "kexidle\KEXIDLE.VXD" "$SYSDIR" "KEXIDLE.VXD"
  !insertmacro KexUpd "kexidle\kexidle.exe" "$SYSDIR" "kexidle.exe"
  SetOutPath "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexIdle" '"$SYSDIR\kexidle.exe"'
  Exec '"$SYSDIR\kexidle.exe"'
  WriteRegStr HKLM "Software\KernelEx\Components" "KexIdle" "1"
SectionEnd

Section /o "Virtual machine integration (clipboard, files)" SECKEXGUEST
  ;in no install type before, so never ticked in practice (SetCurInstType 0 in .onInit
  ;unticks it): "Full" only, as it has really behaved; ticking it by default is a
  ;decision for its own tests (2026-12-15)
  SectionIn 2
  ;kexguest.exe: in a virtual machine (CPUID's hypervisor bit; on real hardware it exits
  ;at once) a guest agent on COM1: clipboard both ways, files, programs, with
  ;kexguest_host.py on the host (kexguest/kexguest.c)
  !insertmacro KexUpd "kexguest\kexguest.exe" "$SYSDIR" "kexguest.exe"
  SetOutPath "$INSTDIR\kexguest"
  File "kexguest\kexguest_host.py"
  File "kexguest\README.TXT"
  SetOutPath "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexGuest" '"$SYSDIR\kexguest.exe"'
  CreateShortCut "$SENDTO\Host (virtual machine).lnk" "$SYSDIR\kexguest.exe" "/send"
  Exec '"$SYSDIR\kexguest.exe"'
  WriteRegStr HKLM "Software\KernelEx\Components" "KexGuest" "1"
SectionEnd

Section /o "Multimedia keys (volume, mute, media)" SECKEXKEYS
  ;kexkeys.exe + kexkeyh.dll: laptop Fn keys and USB keyboard media keys ->
  ;master volume / mute, and play/stop/next/previous for Winamp
  !insertmacro KexUpd "kexkeys\kexkeys.exe" "$SYSDIR" "kexkeys.exe"
  !insertmacro KexUpd "kexkeys\kexkeyh.dll" "$SYSDIR" "kexkeyh.dll"
  SetOutPath "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexKeys" '"$SYSDIR\kexkeys.exe"'
  Exec '"$SYSDIR\kexkeys.exe"'
  WriteRegStr HKLM "Software\KernelEx\Components" "KexKeys" "1"
SectionEnd

Section /o "More than 1 GB of RAM (memory limit)" SECKEXMEM
  ;Windows 98/ME crash at start-up with much more than 1 GB of RAM. KEXMEM.SYS,
  ;first in CONFIG.SYS, makes the BIOS report at most 1 GB to DOS, HIMEM and
  ;Windows (nothing in Windows is patched) and resets CPU control registers some
  ;CSM BIOSes leave set. MaxFileCache keeps VCACHE inside the system arena.
  !insertmacro KexUpd "media\KEXMEM.SYS" "$WINDIR" "KEXMEM.SYS"
  SetOutPath "$INSTDIR"
  StrCpy $R9 $WINDIR 3
  StrCpy $R8 "0"
  ClearErrors
  FileOpen $R0 "$R9CONFIG.SYS" r
  IfErrors kexmem_write
  kexmem_scan:
    FileRead $R0 $R1
    IfErrors kexmem_scanned
    ${WordFind} "$R1" "KEXMEM.SYS" "E+1{" $R2
    IfErrors kexmem_scan
    StrCpy $R8 "1"
  kexmem_scanned:
  FileClose $R0
  kexmem_write:
  StrCmp $R8 "1" kexmem_ini
  ;new CONFIG.SYS = our line + the old one
  GetTempFileName $R3
  FileOpen $R4 $R3 w
  FileWrite $R4 "DEVICE=$WINDIR\KEXMEM.SYS$\r$\n"
  ClearErrors
  FileOpen $R0 "$R9CONFIG.SYS" r
  IfErrors kexmem_copied
  kexmem_copy:
    FileRead $R0 $R1
    IfErrors kexmem_copydone
    FileWrite $R4 $R1
    Goto kexmem_copy
  kexmem_copydone:
  FileClose $R0
  kexmem_copied:
  FileClose $R4
  SetFileAttributes "$R9CONFIG.SYS" NORMAL
  CopyFiles /SILENT "$R9CONFIG.SYS" "$R9CONFIG.KEX"
  CopyFiles /SILENT $R3 "$R9CONFIG.SYS"
  Delete $R3
  kexmem_ini:
  ReadINIStr $R1 "$WINDIR\system.ini" "vcache" "MaxFileCache"
  StrCmp $R1 "" 0 +2
    WriteINIStr "$WINDIR\system.ini" "vcache" "MaxFileCache" "262144"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexMem" "1"
  SetRebootFlag true
SectionEnd

;Rewrite (or add) the KEXMEM.SYS line of CONFIG.SYS with options $R7 ("" or " /MAX=2048")
;$R7: KEXMEM options. With a /MAX above 1 GB, HIMEM also gets 128 handles: Windows'
;loader takes RAM in 64 MB XMS blocks, one handle each, and HIMEM's default 32 run out
;at about 2.75 GB (PATCHMEM's manual has the same advice).
Function KexMemLine
  StrCpy $R9 $WINDIR 3
  GetTempFileName $R3
  FileOpen $R4 $R3 w
  StrCpy $R8 "0"
  StrCpy $R6 "0"
  ClearErrors
  FileOpen $R0 "$R9CONFIG.SYS" r
  IfErrors kml_end
  kml_copy:
    FileRead $R0 $R1
    IfErrors kml_done
    ClearErrors
    ${WordFind} "$R1" "KEXMEM.SYS" "E+1{" $R2
    IfErrors kml_himem
      StrCmp $R8 "1" kml_copy
      FileWrite $R4 "DEVICE=$WINDIR\KEXMEM.SYS$R7$\r$\n"
      StrCpy $R8 "1"
      Goto kml_copy
    kml_himem:
    ClearErrors
    ${WordFind} "$R1" "HIMEM.SYS" "E+1{" $R2
    IfErrors kml_keep
      StrCpy $R6 "1"
      StrCmp $R7 "" kml_keep
      ClearErrors
      ${WordFind} "$R1" "NUMHANDLES" "E+1{" $R2
      IfErrors 0 kml_keep
      ${TrimNewLines} "$R1" $R1
      FileWrite $R4 "$R1 /NUMHANDLES=128$\r$\n"
      Goto kml_copy
    kml_keep:
    FileWrite $R4 $R1
    Goto kml_copy
  kml_done:
  FileClose $R0
  kml_end:
  FileClose $R4
  StrCmp $R8 "1" kml_install
    ;no KEXMEM line yet: ours first, then the rest
    GetTempFileName $R5
    FileOpen $R4 $R5 w
    FileWrite $R4 "DEVICE=$WINDIR\KEXMEM.SYS$R7$\r$\n"
    FileOpen $R0 $R3 r
    kml_cat:
      FileRead $R0 $R1
      IfErrors kml_catdone
      FileWrite $R4 $R1
      Goto kml_cat
    kml_catdone:
    FileClose $R0
    FileClose $R4
    Delete $R3
    StrCpy $R3 $R5
  kml_install:
  ;no HIMEM line: Windows loads HIMEM by itself, with 32 handles; add ours after KEXMEM
  StrCmp $R7 "" kml_write
  StrCmp $R6 "1" kml_write
    GetTempFileName $R5
    FileOpen $R4 $R5 w
    FileOpen $R0 $R3 r
    kml_hcat:
      FileRead $R0 $R1
      IfErrors kml_hdone
      FileWrite $R4 $R1
      ClearErrors
      ${WordFind} "$R1" "KEXMEM.SYS" "E+1{" $R2
      IfErrors kml_hcat
      FileWrite $R4 "DEVICE=$WINDIR\HIMEM.SYS /NUMHANDLES=128$\r$\n"
      Goto kml_hcat
    kml_hdone:
    FileClose $R0
    FileClose $R4
    Delete $R3
    StrCpy $R3 $R5
  kml_write:
  SetFileAttributes "$R9CONFIG.SYS" NORMAL
  IfFileExists "$R9CONFIG.KEX" +2
    CopyFiles /SILENT "$R9CONFIG.SYS" "$R9CONFIG.KEX"
  CopyFiles /SILENT $R3 "$R9CONFIG.SYS"
  Delete $R3
FunctionEnd

Section /o "Use all RAM, up to about 3.5 GB (experimental: patches Windows)" SECKEXMEMA
  StrCpy $R7 " /MAX=4095"
  Call KexMemXOn
SectionEnd

Section /o "Use up to 2 GB of RAM (experimental: patches Windows)" SECKEXMEMX
  ;"all RAM" above wins when both are ticked
  SectionGetFlags ${SECKEXMEMA} $0
  IntOp $0 $0 & ${SF_SELECTED}
  StrCmp $0 "0" 0 +3
    StrCpy $R7 " /MAX=2048"
    Call KexMemXOn
SectionEnd

;kexpatch.exe patches VMM32.VXD (original kept as VMM32.KEX) so Windows 98 SE can use
;more than 1 GB; KEXMEM (options in $R7) then reports RAM up to that limit.
Function KexMemXOn
  !insertmacro KexUpd "media\KEXMEM.SYS" "$WINDIR" "KEXMEM.SYS"
  SetOutPath "$INSTDIR"
  File "kexpatch\kexpatch.exe"
  ExecWait '"$INSTDIR\kexpatch.exe" /mem on' $0
  StrCmp $0 "0" memx_ok
  StrCmp $0 "1" memx_ok
    MessageBox MB_ICONINFORMATION|MB_OK "This copy of Windows could not be patched to use more than 1 GB of RAM (kexpatch error $0: another Windows version, or VMM32.VXD changed by another program). Windows keeps using 1 GB." /SD IDOK
    Return
  memx_ok:
  Call KexMemLine
  ;Setup's 1 GB limit in SYSTEM.INI would still apply
  DeleteINIStr "$WINDIR\system.ini" "386Enh" "MaxPhysPage"
  ReadINIStr $R1 "$WINDIR\system.ini" "vcache" "MaxFileCache"
  StrCmp $R1 "" 0 +2
    WriteINIStr "$WINDIR\system.ini" "vcache" "MaxFileCache" "262144"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexMemX" "1"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexMem" "1"
  SetRebootFlag true
FunctionEnd

;KEXRAM.VXD: a RAM disk (Z:) made of the RAM Windows does not use (above KEXMEM's
;limit, and above 4 GB), with the swap file on it. KEXMEM keeps the BIOS memory map
;for it. Loaded as a static VxD from the registry (no SYSTEM.INI device= line).
Section /o "Swap file in unused RAM (RAM disk Z:, experimental)" SECKEXRAM
  !insertmacro KexUpd "media\KEXMEM.SYS" "$WINDIR" "KEXMEM.SYS"
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexMem"
  StrCmp $0 "1" kexram_mem
    StrCpy $R7 ""
    Call KexMemLine
    WriteRegStr HKLM "Software\KernelEx\Components" "KexMem" "1"
  kexram_mem:
  !insertmacro KexUpd "ramdisk\KEXRAM.VXD" "$SYSDIR" "KEXRAM.VXD"
  WriteRegStr HKLM "System\CurrentControlSet\Services\VxD\KEXRAM" "StaticVxD" "$SYSDIR\KEXRAM.VXD"
  WriteINIStr "$WINDIR\system.ini" "386Enh" "PagingDrive" "Z:"
  ;Windows sizes the swap file by its RAM and hangs at start-up if the drive is too
  ;small; KEXRAM only makes Z: when it holds 1 GB and more
  WriteINIStr "$WINDIR\system.ini" "386Enh" "MaxPagingFileSize" "1048576"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexRam" "1"
  SetRebootFlag true
SectionEnd


SectionGroupEnd

SectionGroup "Network adapters" SECNETDRV
Section /o "Realtek RTL8139 / RTL8100 (10/100)" SECKEXRL
  SectionIn 2
  ;kexrl.sys, kexbsd.sys and the INF stay together in one folder added to
  ;DevicePath, so Windows offers the driver when it finds a Realtek RTL8139 family adapter.
  SetOutPath "$INSTDIR\drivers\kexrl"
  File "drivers\kexnet\kexrl.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexrl.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexrl"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexRl" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexrl
SectionEnd

Section /o "Intel PRO/1000 (gigabit)" SECKEXEM
  SectionIn 2
  ;kexem.sys, kexbsd.sys and the INF stay together in one folder added to
  ;DevicePath, so Windows offers the driver when it finds an Intel adapter.
  SetOutPath "$INSTDIR\drivers\kexem"
  File "drivers\kexnet\kexem.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexem.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexem"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexEm" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexem
SectionEnd

Section /o "USB Ethernet adapters (CDC Ethernet)" SECKEXCDCE
  ;(Realtek RTL8152/8153 adapters: "More USB Ethernet adapters", their own driver)
  SectionIn 1 2
  SetOutPath "$INSTDIR\drivers\kexcdce"
  File "drivers\kexnet\kexcdce.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexcdce.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexcdce"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexCdce" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexcdce
SectionEnd

Section /o "USB tethering (Android) and RNDIS adapters" SECKEXRNDIS
  SectionIn 1 2
  SetOutPath "$INSTDIR\drivers\kexrndis"
  File "drivers\kexnet\kexrndis.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexrndis.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexrndis"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexRndis" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexrndis
SectionEnd

SectionGroupEnd

SectionGroup "Wi-Fi" SECGRPWIFI
Section /o "Atheros Wi-Fi cards (AR9285, AR9280, AR5416 and others; PCI/PCIe)" SECKEXATHN
  SectionIn 2
  ;no firmware: these chips run from the driver alone
  SetOutPath "$INSTDIR\drivers\kexathn"
  File "drivers\kexnet\kexathn.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexathn.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexathn"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexAthn" "1"
  ;the Wi-Fi program (taskbar icon, window, Control Panel), shared by the Wi-Fi drivers
  Call KexWifiProgram
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexathn
SectionEnd

Section /o "Realtek USB Wi-Fi (TP-Link Archer T2U family and others)" SECKEXRTWN
  SectionIn 1 2
  SetOutPath "$INSTDIR\drivers\kexrtwn"
  File "drivers\kexnet\kexrtwn.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexrtwn.inf"
  ;Realtek firmware, redistributable in binary form (LICENSE.TXT)
  File "drivers\kexnet\rtwn-fw\RW88EU.FW"
  File "drivers\kexnet\rtwn-fw\RW88EE.FW"
  File "drivers\kexnet\rtwn-fw\RW88FU.FW"
  File "drivers\kexnet\rtwn-fw\RW92CE.FW"
  File "drivers\kexnet\rtwn-fw\RW92CEB.FW"
  File "drivers\kexnet\rtwn-fw\RW92CT.FW"
  File "drivers\kexnet\rtwn-fw\RW92CU.FW"
  File "drivers\kexnet\rtwn-fw\RW92EU.FW"
  File "drivers\kexnet\rtwn-fw\RW23BU.FW"
  File "drivers\kexnet\rtwn-fw\RW12AU.FW"
  File "drivers\kexnet\rtwn-fw\RW21AU.FW"
  File "drivers\kexnet\rtwn-fw\LICENSE.TXT"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexrtwn"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexRtwn" "1"
  ;the Wi-Fi program (taskbar icon, window, Control Panel), shared by the Wi-Fi drivers
  Call KexWifiProgram
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexrtwn
SectionEnd

Section /o "Realtek USB Wi-Fi, older adapters" SECKEXURTWN
  SectionIn 1 2
  SetOutPath "$INSTDIR\drivers\kexurtwn"
  File "drivers\kexnet\kexurtwn.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexurtwn.inf"
  ;Realtek firmware, redistributable in binary form (LICENSE.TXT)
  File "drivers\kexnet\urtwn-fw\8188EU.FW"
  File "drivers\kexnet\urtwn-fw\8192CU.FW"
  File "drivers\kexnet\urtwn-fw\8192CT.FW"
  File "drivers\kexnet\urtwn-fw\8192EU.FW"
  File "/oname=FWLICENSE.TXT" "drivers\kexnet\urtwn-fw\LICENSE.TXT"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexurtwn"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexUrtwn" "1"
  ;the Wi-Fi program (taskbar icon, window, Control Panel), shared by the Wi-Fi drivers
  Call KexWifiProgram
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexurtwn
SectionEnd

SectionGroupEnd

SectionGroupEnd

SectionGroup "More USB devices (usb-wdm-free)" SECGRPUSBWDM
Section /o "USB serial adapters as COM ports" SECUSBWDMCOM
  ;usb-wdm-free by yeokm1 (GPL-2.0-or-later), its own builds (toolchain/fetch_usbwdm.py)
  SetOutPath "$INSTDIR\drivers\usbwdm"
  File "drivers\usbwdm\LICENSE.TXT"
  File "drivers\usbwdm\README.TXT"
  SetOutPath "$INSTDIR\drivers\usbwdm\usbcom"
  File "drivers\usbwdm\usbcom\USBCOM.SYS"
  File "drivers\usbwdm\usbcom\usbcom.inf"
  File "drivers\usbwdm\usbcom\USBCOMV.VXD"
  File "drivers\usbwdm\usbcom\usbcomp.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\usbcom"
  SetOutPath "$INSTDIR"
  !insertmacro KexInfOther_usbcom
  !insertmacro KexInfOther_usbcomp
  WriteRegStr HKLM "Software\KernelEx\Components" "USBWDMCOM" "1"
SectionEnd

Section /o "USB printers" SECUSBWDMPRN
  ;usb-wdm-free by yeokm1 (GPL-2.0-or-later), its own builds (toolchain/fetch_usbwdm.py)
  SetOutPath "$INSTDIR\drivers\usbwdm"
  File "drivers\usbwdm\LICENSE.TXT"
  File "drivers\usbwdm\README.TXT"
  SetOutPath "$INSTDIR\drivers\usbwdm\usbprn"
  File "drivers\usbwdm\usbprn\USBPRN.SYS"
  File "drivers\usbwdm\usbprn\USBPRNMN.DLL"
  File "drivers\usbwdm\usbprn\usbprn.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\usbprn"
  SetOutPath "$INSTDIR"
  !insertmacro KexInfOther_usbprn
  WriteRegStr HKLM "Software\KernelEx\Components" "USBWDMPRN" "1"
SectionEnd

Section /o "More USB Ethernet adapters (Realtek, ASIX, CoreChips)" SECUSBWDMNET
  ;usb-wdm-free by yeokm1 (GPL-2.0-or-later), its own builds (toolchain/fetch_usbwdm.py)
  SetOutPath "$INSTDIR\drivers\usbwdm"
  File "drivers\usbwdm\LICENSE.TXT"
  File "drivers\usbwdm\README.TXT"
  SetOutPath "$INSTDIR\drivers\usbwdm\rtl815x"
  File "drivers\usbwdm\rtl815x\RTL815X.SYS"
  File "drivers\usbwdm\rtl815x\rtl81598.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\rtl815x"
  SetOutPath "$INSTDIR\drivers\usbwdm\ax88179"
  File "drivers\usbwdm\ax88179\AX179F.SYS"
  File "drivers\usbwdm\ax88179\ax179f98.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\ax88179"
  SetOutPath "$INSTDIR\drivers\usbwdm\ax88772"
  File "drivers\usbwdm\ax88772\AX772F.SYS"
  File "drivers\usbwdm\ax88772\ax772f98.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\ax88772"
  SetOutPath "$INSTDIR\drivers\usbwdm\sr9700"
  File "drivers\usbwdm\sr9700\SR9700F.SYS"
  File "drivers\usbwdm\sr9700\sr970098.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\sr9700"
  SetOutPath "$INSTDIR"
  !insertmacro KexInfOther_rtl81598
  !insertmacro KexInfOther_ax179f98
  !insertmacro KexInfOther_ax772f98
  !insertmacro KexInfOther_sr970098
  WriteRegStr HKLM "Software\KernelEx\Components" "USBWDMNET" "1"
SectionEnd

Section /o "USB webcams (UVC)" SECUSBWDMUVC
  ;usb-wdm-free by yeokm1 (GPL-2.0-or-later), its own builds (toolchain/fetch_usbwdm.py)
  SetOutPath "$INSTDIR\drivers\usbwdm"
  File "drivers\usbwdm\LICENSE.TXT"
  File "drivers\usbwdm\README.TXT"
  SetOutPath "$INSTDIR\drivers\usbwdm\uvc98"
  File "drivers\usbwdm\uvc98\uvcm2.sys"
  File "drivers\usbwdm\uvc98\uvcm298.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\uvc98"
  SetOutPath "$INSTDIR"
  !insertmacro KexInfOther_uvcm298
  WriteRegStr HKLM "Software\KernelEx\Components" "USBWDMUVC" "1"
SectionEnd

Section /o "USB Audio 2.0 and USB MIDI" SECUSBWDMAUD
  ;usb-wdm-free by yeokm1 (GPL-2.0-or-later), its own builds (toolchain/fetch_usbwdm.py)
  SetOutPath "$INSTDIR\drivers\usbwdm"
  File "drivers\usbwdm\LICENSE.TXT"
  File "drivers\usbwdm\README.TXT"
  SetOutPath "$INSTDIR\drivers\usbwdm\uac2"
  File "drivers\usbwdm\uac2\uac2wdm.sys"
  File "drivers\usbwdm\uac2\uac2wdm.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\uac2"
  SetOutPath "$INSTDIR\drivers\usbwdm\usbmidi"
  File "drivers\usbwdm\usbmidi\usbmidi.sys"
  File "drivers\usbwdm\usbmidi\usbmidi.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\usbmidi"
  SetOutPath "$INSTDIR"
  !insertmacro KexInfOther_uac2wdm
  !insertmacro KexInfOther_usbmidi
  WriteRegStr HKLM "Software\KernelEx\Components" "USBWDMAUD" "1"
SectionEnd

Section /o "Absolute USB pointers (virtual machines' tablet)" SECUSBWDMABS
  ;usb-wdm-free by yeokm1 (GPL-2.0-or-later), its own builds (toolchain/fetch_usbwdm.py)
  SetOutPath "$INSTDIR\drivers\usbwdm"
  File "drivers\usbwdm\LICENSE.TXT"
  File "drivers\usbwdm\README.TXT"
  SetOutPath "$INSTDIR\drivers\usbwdm\absptr"
  File "drivers\usbwdm\absptr\absptr.sys"
  File "drivers\usbwdm\absptr\absptr.inf"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\absptr"
  SetOutPath "$INSTDIR"
  !insertmacro KexInfOther_absptr
  WriteRegStr HKLM "Software\KernelEx\Components" "USBWDMABS" "1"
SectionEnd

Section /o "libusb-win32 (for programs that use it)" SECUSBWDMLIBUSB
  ;usb-wdm-free by yeokm1 (GPL-2.0-or-later), its own builds (toolchain/fetch_usbwdm.py)
  SetOutPath "$INSTDIR\drivers\usbwdm"
  File "drivers\usbwdm\LICENSE.TXT"
  File "drivers\usbwdm\README.TXT"
  SetOutPath "$INSTDIR\drivers\usbwdm\libusb0"
  File "drivers\usbwdm\libusb0\LIBUSB0.SYS"
  File "drivers\usbwdm\libusb0\LIBUSB0.DLL"
  File "drivers\usbwdm\libusb0\libusb0.inf"
  File "drivers\usbwdm\libusb0\README.TXT"
  !insertmacro KexDevicePath "$INSTDIR\drivers\usbwdm\libusb0"
  SetOutPath "$INSTDIR"
  !insertmacro KexInfOther_libusb0
  WriteRegStr HKLM "Software\KernelEx\Components" "USBWDMLIBUSB" "1"
SectionEnd

SectionGroupEnd

SectionGroup "Virtual machines (QEMU, VMware, VirtualBox)" SECGRPVM
Section /o "virtio network adapter (QEMU/KVM, Proxmox, VirtualBox)" SECKEXVIO
  SectionIn 2
  ;OpenBSD's vio driver as an NDIS miniport, like the other network drivers
  SetOutPath "$INSTDIR\drivers\kexvio"
  File "drivers\kexnet\kexvio.sys"
  File "drivers\kexnet\kexbsd.sys"
  File "drivers\kexnet\kexvio.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexvio"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexVio" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexvio
SectionEnd

Section /o "Mouse integration (QEMU and VMware)" SECKEXVMM
  SectionIn 2
  ;kexvmm.exe: the pointer follows the host's mouse, no capture needed;
  ;it does nothing (and exits) outside QEMU and VMware
  !insertmacro KexUpd "kexvmm\kexvmm.exe" "$INSTDIR" "kexvmm.exe"
  ;its ring-0 half: Windows 98 traps the backdoor port for programs
  !insertmacro KexUpd "kexvmm\KEXVMM.VXD" "$INSTDIR" "KEXVMM.VXD"
  SetOutPath "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexVmMouse" '"$INSTDIR\kexvmm.exe"'
  WriteRegStr HKLM "Software\KernelEx\Components" "KexVmm" "1"
SectionEnd
SectionGroupEnd

SectionGroup "Game controllers" SECGAMEPAD
Section "XInput for modern games" SECXINPUT
  SectionIn 1 2
  ;xinput1_3.dll on top of the joystick API, with SDL-style mappings
  !insertmacro KexUpd "net-out\xinput1_3.dll" "$SYSDIR" "xinput1_3.dll"
  ;one DLL answers to every XInput name games link against
  !insertmacro KexUpd "net-out\xinput1_3.dll" "$SYSDIR" "xinput1_1.dll"
  !insertmacro KexUpd "net-out\xinput1_3.dll" "$SYSDIR" "xinput1_2.dll"
  !insertmacro KexUpd "net-out\xinput1_3.dll" "$SYSDIR" "xinput1_4.dll"
  !insertmacro KexUpd "net-out\xinput1_3.dll" "$SYSDIR" "xinput9_1_0.dll"
  WriteRegStr HKLM "Software\KernelEx\Components" "XInput" "1"
  SetOutPath "$INSTDIR\gamepad"
  File "input\gamepad\gamecontrollerdb.txt"
  SetOutPath "$INSTDIR"
SectionEnd

Section "Xbox 360-style USB controllers" SECKEXPAD
  SectionIn 1 2
  ;kexpad.sys and its INF stay together in one folder that is added to
  ;DevicePath, so Windows finds them when a controller is plugged in.
  SetOutPath "$INSTDIR\drivers\kexpad"
  File "input\kexpad\kexpad.sys"
  File "input\kexpad\kexpad.inf"
  SetOutPath "$INSTDIR"
  !insertmacro KexDevicePath "$INSTDIR\drivers\kexpad"
  WriteRegStr HKLM "Software\KernelEx\Components" "KexPad" "1"
  ;Windows 98 finds drivers by itself only in its INF folder
  !insertmacro KexInfOther_kexpad
SectionEnd

SectionGroupEnd

SectionGroup "Internet" SECGRPINET
Section /o "Keep the clock right (internet time)" SECTIMESYNC
  SectionIn 1 2
  ;kexntp.exe: SNTP from several servers, median, sanity checks
  !insertmacro KexUpd "net-out\kexntp.exe" "$INSTDIR" "kexntp.exe"
  SetOutPath "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KernelExEx TimeSync" '"$INSTDIR\kexntp.exe"'
  WriteRegDWORD HKLM "Software\KernelEx\TimeSync" "Enabled" 1
  WriteRegStr HKLM "Software\KernelEx\Components" "TimeSync" "1"
SectionEnd

Section /o "Browse old websites through Protoweb" SECPROTOWEB
  ReadRegStr $0 HKLM "Software\KernelEx\ProtowebBackup" "Saved"
  StrCmp $0 "1" pw_saved
    ReadRegDWORD $1 HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyEnable"
    ReadRegStr $2 HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyServer"
    ReadRegStr $3 HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyOverride"
    WriteRegDWORD HKLM "Software\KernelEx\ProtowebBackup" "ProxyEnable" $1
    WriteRegStr HKLM "Software\KernelEx\ProtowebBackup" "ProxyServer" $2
    WriteRegStr HKLM "Software\KernelEx\ProtowebBackup" "ProxyOverride" $3
    WriteRegStr HKLM "Software\KernelEx\ProtowebBackup" "Saved" "1"
  pw_saved:
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyEnable" 1
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyServer" "${PW_PROXY}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyOverride" "<local>"
SectionEnd

SectionGroupEnd

;Last: devices that Windows recorded as "drivers not installed" before our INFs
;were in the INF folder are set up again at the restart. Windows offers drivers only
;for new devices, so without this they would never get ours (a Latitude E6510's
;Ethernet and sound, for one). kexinfo /reinstall makes Windows forget only devices our INFs
;support, and leaves disk controllers alone.
Section "-KexReinstall"
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File "/oname=$PLUGINSDIR\kexinfo.exe" "kexinfo\kexinfo.exe"
  DetailPrint "Looking for devices that are waiting for a driver"
  ExecWait '"$PLUGINSDIR\kexinfo.exe" /reinstall $KexReinstallAll'
  SetOutPath "$INSTDIR"
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SECPROTOWEB} $(DESC_PROTOWEB)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGRPHW} $(DESC_GRPHW)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGRPSTOR} $(DESC_GRPSTOR)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGRPCHIP} $(DESC_GRPCHIP)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGRPWIFI} $(DESC_GRPWIFI)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGRPVM} $(DESC_GRPVM)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXVIO} $(DESC_KEXVIO)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXVMM} $(DESC_KEXVMM)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGRPINET} $(DESC_GRPINET)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECTIMESYNC} $(DESC_TIMESYNC)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGAMEPAD} $(DESC_GAMEPAD)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECXINPUT} $(DESC_XINPUT)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXPAD} $(DESC_KEXPAD)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECNETDRV} $(DESC_NETDRV)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXCHIP} $(DESC_KEXCHIP)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXAC97} $(DESC_KEXAC97)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXHDA} $(DESC_KEXHDA)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXVESA} $(DESC_KEXVESA)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXEHCI} $(DESC_KEXEHCI)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXUMASS} $(DESC_KEXUMASS)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXFAT} $(DESC_KEXFAT)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXACPI} $(DESC_KEXACPI)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXTOUCH} $(DESC_KEXTOUCH)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXINFO} $(DESC_KEXINFO)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXKEYS} $(DESC_KEXKEYS)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXIDLE} $(DESC_KEXIDLE)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXD3D} $(DESC_KEXD3D)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXGUEST} $(DESC_KEXGUEST)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXV9X} $(DESC_KEXV9X)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXRES} $(DESC_KEXRES)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXMEM} $(DESC_KEXMEM)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXMEMX} $(DESC_KEXMEMX)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXMEMA} $(DESC_KEXMEMA)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXRAM} $(DESC_KEXRAM)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXATA} $(DESC_KEXATA)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXAHCI} $(DESC_KEXAHCI)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECUSBWDMCOM} $(DESC_USBWDMCOM)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECUSBWDMPRN} $(DESC_USBWDMPRN)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECUSBWDMNET} $(DESC_USBWDMNET)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECUSBWDMUVC} $(DESC_USBWDMUVC)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECUSBWDMAUD} $(DESC_USBWDMAUD)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECUSBWDMABS} $(DESC_USBWDMABS)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECUSBWDMLIBUSB} $(DESC_USBWDMLIBUSB)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECGRPUSBWDM} $(DESC_GRPUSBWDM)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXAHCIBOOT} $(DESC_KEXAHCIBOOT)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXNVME} $(DESC_KEXNVME)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXSDHC} $(DESC_KEXSDHC)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXEM} $(DESC_KEXEM)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXATHN} $(DESC_KEXATHN)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXRL} $(DESC_KEXRL)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXRNDIS} $(DESC_KEXRNDIS)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXCDCE} $(DESC_KEXCDCE)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXRTWN} $(DESC_KEXRTWN)
  !insertmacro MUI_DESCRIPTION_TEXT ${SECKEXURTWN} $(DESC_KEXURTWN)
!insertmacro MUI_FUNCTION_DESCRIPTION_END

;--------------------------------
;Uninstaller Section

;Rewrite (or add) the KEXMEM.SYS line of CONFIG.SYS with options $R7 ("" or " /MAX=2048")
Function un.KexMemLine
  StrCpy $R9 $WINDIR 3
  GetTempFileName $R3
  FileOpen $R4 $R3 w
  StrCpy $R8 "0"
  ClearErrors
  FileOpen $R0 "$R9CONFIG.SYS" r
  IfErrors unkml_end
  unkml_copy:
    FileRead $R0 $R1
    IfErrors unkml_done
    ClearErrors
    ${un.WordFind} "$R1" "KEXMEM.SYS" "E+1{" $R2
    IfErrors unkml_keep
      StrCmp $R8 "1" unkml_copy
      FileWrite $R4 "DEVICE=$WINDIR\KEXMEM.SYS$R7$\r$\n"
      StrCpy $R8 "1"
      Goto unkml_copy
    unkml_keep:
    FileWrite $R4 $R1
    Goto unkml_copy
  unkml_done:
  FileClose $R0
  unkml_end:
  FileClose $R4
  StrCmp $R8 "1" unkml_install
    ;no KEXMEM line yet: ours first, then the rest
    GetTempFileName $R5
    FileOpen $R4 $R5 w
    FileWrite $R4 "DEVICE=$WINDIR\KEXMEM.SYS$R7$\r$\n"
    FileOpen $R0 $R3 r
    unkml_cat:
      FileRead $R0 $R1
      IfErrors ununkml_catdone
      FileWrite $R4 $R1
      Goto unkml_cat
    ununkml_catdone:
    FileClose $R0
    FileClose $R4
    Delete $R3
    StrCpy $R3 $R5
  unkml_install:
  SetFileAttributes "$R9CONFIG.SYS" NORMAL
  IfFileExists "$R9CONFIG.KEX" +2
    CopyFiles /SILENT "$R9CONFIG.SYS" "$R9CONFIG.KEX"
  CopyFiles /SILENT $R3 "$R9CONFIG.SYS"
  Delete $R3
FunctionEnd

Section "Uninstall"

  SetDetailsView show

  ;RAM disk: no longer loaded; the swap file goes back to Windows' own place
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexRam"
  StrCmp $0 "1" 0 un_kexram_done
    DeleteRegKey HKLM "System\CurrentControlSet\Services\VxD\KEXRAM"
    ReadINIStr $1 "$WINDIR\system.ini" "386Enh" "PagingDrive"
    StrCmp $1 "Z:" 0 +3
      DeleteINIStr "$WINDIR\system.ini" "386Enh" "PagingDrive"
      DeleteINIStr "$WINDIR\system.ini" "386Enh" "MaxPagingFileSize"
    Delete /REBOOTOK "$SYSDIR\KEXRAM.VXD"
    DeleteRegValue HKLM "Software\KernelEx\Components" "KexRam"
  un_kexram_done:

  ;Memory limit (KEXMEM.SYS): remove its CONFIG.SYS line
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexMemX"
  StrCmp $0 "1" 0 un_kexmemx_done
    ExecWait '"$INSTDIR\kexpatch.exe" /mem off'
    Delete /REBOOTOK "$INSTDIR\kexpatch.exe"
    WriteINIStr "$WINDIR\system.ini" "386Enh" "MaxPhysPage" "40000"
    DeleteRegValue HKLM "Software\KernelEx\Components" "KexMemX"
  un_kexmemx_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexMem"
  StrCmp $0 "1" 0 kexmem_un_done
    ;KEXMEM stays, set back to its 1 GB default: without it a PC with more than
    ;1 GB of RAM would no longer start Windows (WININIT puts VMM32.KEX back)
    StrCpy $R7 ""
    Call un.KexMemLine
    DeleteRegValue HKLM "Software\KernelEx\Components" "KexMem"
  kexmem_un_done:

  ;Time sync
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "TimeSync"
  StrCmp $0 "1" 0 +4
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KernelExEx TimeSync"
    DeleteRegKey HKLM "Software\KernelEx\TimeSync"
    Delete /REBOOTOK "$INSTDIR\kexntp.exe"

  ;Game controllers
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "XInput"
  StrCmp $0 "1" 0 +7
    Delete /REBOOTOK "$SYSDIR\xinput1_3.dll"
    Delete /REBOOTOK "$SYSDIR\xinput1_1.dll"
    Delete /REBOOTOK "$SYSDIR\xinput1_2.dll"
    Delete /REBOOTOK "$SYSDIR\xinput1_4.dll"
    Delete /REBOOTOK "$SYSDIR\xinput9_1_0.dll"
    Delete "$INSTDIR\gamepad\gamecontrollerdb.txt"
  RMDir "$INSTDIR\gamepad"
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexPad"
  StrCmp $0 "1" 0 un_kexpad_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexpad" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexpad\kexpad.sys"
    Delete "$INSTDIR\drivers\kexpad\kexpad.inf"
    RMDir "$INSTDIR\drivers\kexpad"
    RMDir "$INSTDIR\drivers"
  un_kexpad_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexAc97"
  StrCmp $0 "1" 0 un_kexac97_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\audio" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\audio\kexac97.sys"
    Delete "$INSTDIR\drivers\audio\kexac97.inf"
    RMDir "$INSTDIR\drivers\audio"
    RMDir "$INSTDIR\drivers"
  un_kexac97_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexHda"
  StrCmp $0 "1" 0 un_kexhda_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\audio" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\audio\kexhda.sys"
    Delete "$INSTDIR\drivers\audio\kexhda.inf"
    RMDir "$INSTDIR\drivers\audio"
    RMDir "$INSTDIR\drivers"
  un_kexhda_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexVesa"
  StrCmp $0 "1" 0 un_kexvesa_done
    ;the driver files in SYSTEM stay: the card may still use them
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\display\winvbe" "" "+" $1
    ${un.WordReplace} "$1" ";$INSTDIR\drivers\display" "" "+" $0
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $0
    Delete "$INSTDIR\drivers\display\kexvesa.inf"
    Delete "$INSTDIR\drivers\display\vesamini.drv"
    Delete "$INSTDIR\drivers\display\vesamini.vxd"
    Delete "$INSTDIR\drivers\display\LICENSE.vesa.txt"
    RMDir /r "$INSTDIR\drivers\display\winvbe"
    RMDir "$INSTDIR\drivers\display"
    RMDir "$INSTDIR\drivers"
  un_kexvesa_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexV9X"
  StrCmp $0 "1" 0 un_kexv9x_done
    ;the driver files in SYSTEM stay: the card may still use them (RECOVER.TXT goes back)
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\display\velocity9x" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    !insertmacro un.KexInfOther_velocity9x
    RMDir /r "$INSTDIR\drivers\display\velocity9x"
    RMDir "$INSTDIR\drivers\display"
    RMDir "$INSTDIR\drivers"
  un_kexv9x_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexRes"
  StrCmp $0 "1" 0 un_kexres_done
    ;AUTOEXEC.BAT without its KEXRES line
    StrCpy $R9 $WINDIR 3
    GetTempFileName $R3
    FileOpen $R4 $R3 w
    ClearErrors
    FileOpen $R0 "$R9AUTOEXEC.BAT" r
    IfErrors un_kexres_copied
    un_kexres_copy:
      FileRead $R0 $R1
      IfErrors un_kexres_copydone
      ${un.WordFind} "$R1" "KEXRES.EXE" "E+1{" $R2
      IfErrors 0 un_kexres_copy
      FileWrite $R4 $R1
      Goto un_kexres_copy
    un_kexres_copydone:
    FileClose $R0
    un_kexres_copied:
    FileClose $R4
    SetFileAttributes "$R9AUTOEXEC.BAT" NORMAL
    CopyFiles /SILENT $R3 "$R9AUTOEXEC.BAT"
    Delete $R3
    Delete /REBOOTOK "$WINDIR\KEXRES.EXE"
    DeleteRegValue HKLM "Software\KernelEx\Components" "KexRes"
  un_kexres_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexD3D"
  StrCmp $0 "1" 0 un_kexd3d_done
    Push $R0
    Push $R1
    !insertmacro un.KexD3DSwitch 8
    !insertmacro un.KexD3DSwitch 9
    Pop $R1
    Pop $R0
    Delete /REBOOTOK "$SYSDIR\wined3d.dll"
    Delete /REBOOTOK "$SYSDIR\wined8.dll"
    Delete /REBOOTOK "$SYSDIR\wined9.dll"
    Delete /REBOOTOK "$SYSDIR\winedd.dll"
    RMDir /r "$INSTDIR\drivers\display\wine9x"
    RMDir "$INSTDIR\drivers\display"
    RMDir "$INSTDIR\drivers"
    DeleteRegKey HKLM "Software\KernelEx\Wine9x"
  un_kexd3d_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexEhci"
  StrCmp $0 "1" 0 un_kexehci_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\usb2" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\usb2\kexehci.sys"
    Delete "$INSTDIR\drivers\usb2\kexehci.inf"
    RMDir "$INSTDIR\drivers\usb2"
    RMDir "$INSTDIR\drivers"
  un_kexehci_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexUmass"
  StrCmp $0 "1" 0 un_kexumass_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\usbstor" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\usbstor\kexumass.sys"
    Delete "$INSTDIR\drivers\usbstor\kexumass.inf"
    RMDir "$INSTDIR\drivers\usbstor"
    RMDir "$INSTDIR\drivers"
  un_kexumass_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexAta"
  StrCmp $0 "1" 0 un_kexata_done
    StrCpy $R9 "off"
    Call un.KexAtaSwitch
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\storage" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    ;kexata.mpd stays in IOSUBSYS until the restart: Windows has it loaded
    Delete /REBOOTOK "$SYSDIR\IOSUBSYS\kexata.mpd"
    Delete "$WINDIR\INF\kexata.inf"
    Delete "$INSTDIR\drivers\storage\kexata.mpd"
    Delete "$INSTDIR\drivers\storage\kexata.inf"
    RMDir "$INSTDIR\drivers\storage"
    RMDir "$INSTDIR\drivers"
  un_kexata_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexAhci"
  StrCmp $0 "1" 0 un_kexahci_done
    !insertmacro un.KexInfOther_kexahci
    Delete /REBOOTOK "$SYSDIR\IOSUBSYS\kexahci.mpd"
    Delete "$INSTDIR\drivers\storage\kexahci.mpd"
    Delete "$INSTDIR\drivers\storage\kexahci.inf"
    RMDir "$INSTDIR\drivers\storage"
  un_kexahci_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexNvme"
  StrCmp $0 "1" 0 un_kexnvme_done
    !insertmacro un.KexInfOther_kexnvme
    Delete /REBOOTOK "$SYSDIR\IOSUBSYS\kexnvme.mpd"
    Delete "$INSTDIR\drivers\storage\kexnvme.mpd"
    Delete "$INSTDIR\drivers\storage\kexnvme.inf"
    RMDir "$INSTDIR\drivers\storage"
  un_kexnvme_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexSdhc"
  StrCmp $0 "1" 0 un_kexsdhc_done
    !insertmacro un.KexInfOther_kexsdhc
    Delete /REBOOTOK "$SYSDIR\IOSUBSYS\kexsdhc.mpd"
    Delete "$INSTDIR\drivers\storage\kexsdhc.mpd"
    Delete "$INSTDIR\drivers\storage\kexsdhc.inf"
    RMDir "$INSTDIR\drivers\storage"
  un_kexsdhc_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexChip"
  StrCmp $0 "1" 0 un_kexchip_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\chipset" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete "$INSTDIR\drivers\chipset\kexchip.inf"
    Delete "$INSTDIR\drivers\chipset\kexide.inf"
    Delete "$INSTDIR\drivers\chipset\kexuhci.inf"
    RMDir "$INSTDIR\drivers\chipset"
    RMDir "$INSTDIR\drivers"
  un_kexchip_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexEm"
  StrCmp $0 "1" 0 un_kexem_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexem" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexem\kexem.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexem\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexem\kexem.inf"
    RMDir "$INSTDIR\drivers\kexem"
    RMDir "$INSTDIR\drivers"
  un_kexem_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexAthn"
  StrCmp $0 "1" 0 un_kexathn_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexathn" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexathn\kexathn.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexathn\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexathn\kexathn.inf"
    RMDir "$INSTDIR\drivers\kexathn"
    RMDir "$INSTDIR\drivers"
  un_kexathn_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexRl"
  StrCmp $0 "1" 0 un_kexrl_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexrl" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexrl\kexrl.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexrl\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexrl\kexrl.inf"
    RMDir "$INSTDIR\drivers\kexrl"
    RMDir "$INSTDIR\drivers"
  un_kexrl_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexRndis"
  StrCmp $0 "1" 0 un_kexrndis_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexrndis" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexrndis\kexrndis.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexrndis\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexrndis\kexrndis.inf"
    RMDir "$INSTDIR\drivers\kexrndis"
    RMDir "$INSTDIR\drivers"
  un_kexrndis_done:
  ;usb-wdm-free components
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "USBWDMCOM"
  StrCmp $0 "1" 0 un_usbwdmcom_done
    !insertmacro un.KexInfOther_usbcom
    !insertmacro un.KexInfOther_usbcomp
    DeleteRegValue HKLM "Software\KernelEx\Components" "USBWDMCOM"
  un_usbwdmcom_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "USBWDMPRN"
  StrCmp $0 "1" 0 un_usbwdmprn_done
    !insertmacro un.KexInfOther_usbprn
    DeleteRegValue HKLM "Software\KernelEx\Components" "USBWDMPRN"
  un_usbwdmprn_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "USBWDMNET"
  StrCmp $0 "1" 0 un_usbwdmnet_done
    !insertmacro un.KexInfOther_rtl81598
    !insertmacro un.KexInfOther_ax179f98
    !insertmacro un.KexInfOther_ax772f98
    !insertmacro un.KexInfOther_sr970098
    DeleteRegValue HKLM "Software\KernelEx\Components" "USBWDMNET"
  un_usbwdmnet_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "USBWDMUVC"
  StrCmp $0 "1" 0 un_usbwdmuvc_done
    !insertmacro un.KexInfOther_uvcm298
    DeleteRegValue HKLM "Software\KernelEx\Components" "USBWDMUVC"
  un_usbwdmuvc_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "USBWDMAUD"
  StrCmp $0 "1" 0 un_usbwdmaud_done
    !insertmacro un.KexInfOther_uac2wdm
    !insertmacro un.KexInfOther_usbmidi
    DeleteRegValue HKLM "Software\KernelEx\Components" "USBWDMAUD"
  un_usbwdmaud_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "USBWDMABS"
  StrCmp $0 "1" 0 un_usbwdmabs_done
    !insertmacro un.KexInfOther_absptr
    DeleteRegValue HKLM "Software\KernelEx\Components" "USBWDMABS"
  un_usbwdmabs_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "USBWDMLIBUSB"
  StrCmp $0 "1" 0 un_usbwdmlibusb_done
    !insertmacro un.KexInfOther_libusb0
    DeleteRegValue HKLM "Software\KernelEx\Components" "USBWDMLIBUSB"
  un_usbwdmlibusb_done:
  RMDir /r "$INSTDIR\drivers\usbwdm"
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexCdce"
  StrCmp $0 "1" 0 un_kexcdce_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexcdce" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexcdce\kexcdce.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexcdce\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexcdce\kexcdce.inf"
    RMDir "$INSTDIR\drivers\kexcdce"
    RMDir "$INSTDIR\drivers"
  un_kexcdce_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexRtwn"
  StrCmp $0 "1" 0 un_kexrtwn_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexrtwn" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexrtwn\kexrtwn.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexrtwn\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexrtwn\*.FW"
    Delete "$INSTDIR\drivers\kexrtwn\LICENSE.TXT"
    Delete "$INSTDIR\drivers\kexrtwn\kexrtwn.inf"
    RMDir "$INSTDIR\drivers\kexrtwn"
    RMDir "$INSTDIR\drivers"
  un_kexrtwn_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexUrtwn"
  StrCmp $0 "1" 0 un_kexurtwn_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexurtwn" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexurtwn\kexurtwn.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexurtwn\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexurtwn\*.FW"
    Delete "$INSTDIR\drivers\kexurtwn\FWLICENSE.TXT"
    Delete "$INSTDIR\drivers\kexurtwn\kexurtwn.inf"
    RMDir "$INSTDIR\drivers\kexurtwn"
    RMDir "$INSTDIR\drivers"
  un_kexurtwn_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexWifi"
  StrCmp $0 "1" 0 un_kexwifi_done
    ;a running kexwifi.exe goes at the restart
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexWifi"
    Delete /REBOOTOK "$INSTDIR\kexwifi.exe"
    Delete /REBOOTOK "$SYSDIR\kexwifi.exe"
    Delete /REBOOTOK "$SYSDIR\kexwifi.cpl"
    ;saved networks hold WPA2 keys: they go too
    DeleteRegKey HKLM "Software\KernelEx\WiFi"
  un_kexwifi_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexVio"
  StrCmp $0 "1" 0 un_kexvio_done
    ReadRegStr $0 HKLM "${DEVPATH_KEY}" "DevicePath"
    ${un.WordReplace} "$0" ";$INSTDIR\drivers\kexvio" "" "+" $1
    WriteRegStr HKLM "${DEVPATH_KEY}" "DevicePath" $1
    Delete /REBOOTOK "$INSTDIR\drivers\kexvio\kexvio.sys"
    Delete /REBOOTOK "$INSTDIR\drivers\kexvio\kexbsd.sys"
    Delete "$INSTDIR\drivers\kexvio\kexvio.inf"
    RMDir "$INSTDIR\drivers\kexvio"
    RMDir "$INSTDIR\drivers"
  un_kexvio_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexVmm"
  StrCmp $0 "1" 0 un_kexvmm_done
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexVmMouse"
    Delete /REBOOTOK "$INSTDIR\kexvmm.exe"
    Delete /REBOOTOK "$INSTDIR\KEXVMM.VXD"
  un_kexvmm_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexAcpi"
  StrCmp $0 "1" 0 un_kexacpi_done
    ;a running kexpower.exe and a loaded KEXACPI.VXD go at the restart
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexPower"
    Delete /REBOOTOK "$SYSDIR\kexpower.exe"
    Delete /REBOOTOK "$SYSDIR\kexpower.cpl"
    Delete /REBOOTOK "$SYSDIR\KEXACPI.VXD"
    Delete "$SMPROGRAMS\$StartMenuFolder\Battery.lnk"
    DeleteRegKey HKCU "Software\KernelExEx\Power"
  un_kexacpi_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexTouch"
  StrCmp $0 "1" 0 un_kextouch_done
    ;give the mouse back to Windows' own driver
    ReadRegStr $1 HKLM "Software\KernelEx\Components" "KexTouchKey"
    ReadRegStr $2 HKLM "Software\KernelEx\Components" "KexTouchOldDriver"
    StrCmp $1 "" un_kextouch_ini
    StrCmp $2 "" 0 +3
      DeleteRegValue HKLM "System\CurrentControlSet\Services\Class\Mouse\$1" "MouseDriver"
      Goto un_kextouch_ini
    WriteRegStr HKLM "System\CurrentControlSet\Services\Class\Mouse\$1" "MouseDriver" $2
    un_kextouch_ini:
    ReadRegStr $2 HKLM "Software\KernelEx\Components" "KexTouchOldIni"
    StrCmp $2 "" 0 +2
      StrCpy $2 "*vmouse, msmouse.vxd"
    WriteINIStr "$WINDIR\system.ini" "386Enh" "mouse" $2
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexTouch"
    Delete /REBOOTOK "$SYSDIR\kextouch.exe"
    Delete /REBOOTOK "$SYSDIR\kextouch.vxd"
    Delete "$SMPROGRAMS\$StartMenuFolder\Touchpad settings.lnk"
    DeleteRegValue HKLM "Software\KernelEx\Components" "KexTouchKey"
    DeleteRegValue HKLM "Software\KernelEx\Components" "KexTouchOldDriver"
    DeleteRegValue HKLM "Software\KernelEx\Components" "KexTouchOldIni"
  un_kextouch_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexGuest"
  StrCmp $0 "1" 0 un_kexguest_done
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexGuest"
    Exec '"$SYSDIR\kexguest.exe" /stop'
    Delete "$SENDTO\Host (virtual machine).lnk"
    Delete /REBOOTOK "$SYSDIR\kexguest.exe"
    RMDir /r "$INSTDIR\kexguest"
  un_kexguest_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexIdle"
  StrCmp $0 "1" 0 un_kexidle_done
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexIdle"
    Exec '"$SYSDIR\kexidle.exe" /stop'
    Delete /REBOOTOK "$SYSDIR\kexidle.exe"
    Delete /REBOOTOK "$SYSDIR\KEXIDLE.VXD"
  un_kexidle_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexKeys"
  StrCmp $0 "1" 0 un_kexkeys_done
    DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexKeys"
    Delete /REBOOTOK "$SYSDIR\kexkeys.exe"
    Delete /REBOOTOK "$SYSDIR\kexkeyh.dll"
  un_kexkeys_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexInfo"
  StrCmp $0 "1" 0 un_kexinfo_done
    Delete "$INSTDIR\kexinfo.exe"
    Delete "$INSTDIR\KEXVBE.COM"
    Delete "$INSTDIR\KEXRES.EXE"
    Delete /REBOOTOK "$SYSDIR\KEXDIAG.VXD"
    Delete "$SMPROGRAMS\$StartMenuFolder\Hardware report.lnk"
  un_kexinfo_done:
  ReadRegStr $0 HKLM "Software\KernelEx\Components" "KexFat"
  StrCmp $0 "1" 0 un_kexfat_done
    DeleteRegKey HKLM "System\CurrentControlSet\Services\VxD\KEXFAT"
    Delete /REBOOTOK "$INSTDIR\KEXFAT.VXD"
  un_kexfat_done:
  ;the driver INFs in Windows' INF folder, so it no longer offers them
  !insertmacro un.KexInfOther_kexpad
  !insertmacro un.KexInfOther_kexata
  !insertmacro un.KexInfOther_kexehci
  !insertmacro un.KexInfOther_kexumass
  !insertmacro un.KexInfOther_kexchip
  !insertmacro un.KexInfOther_kexide
  !insertmacro un.KexInfOther_kexuhci
  !insertmacro un.KexInfOther_kexac97
  !insertmacro un.KexInfOther_kexhda
  !insertmacro un.KexInfOther_winvbe
  !insertmacro un.KexInfOther_kexrl
  !insertmacro un.KexInfOther_kexem
  !insertmacro un.KexInfOther_kexathn
  !insertmacro un.KexInfOther_kexcdce
  !insertmacro un.KexInfOther_kexrndis
  !insertmacro un.KexInfOther_kexrtwn
  !insertmacro un.KexInfOther_kexurtwn
  !insertmacro un.KexInfOther_kexvio
  DeleteRegKey HKLM "Software\KernelEx\Components"

  ;Put back the proxy settings saved before Protoweb was turned on
  ReadRegStr $0 HKLM "Software\KernelEx\ProtowebBackup" "Saved"
  StrCmp $0 "1" 0 pw_none
    ReadRegStr $2 HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyServer"
    StrCmp $2 "${PW_PROXY}" 0 pw_drop
      ReadRegDWORD $1 HKLM "Software\KernelEx\ProtowebBackup" "ProxyEnable"
      ReadRegStr $2 HKLM "Software\KernelEx\ProtowebBackup" "ProxyServer"
      ReadRegStr $3 HKLM "Software\KernelEx\ProtowebBackup" "ProxyOverride"
      WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyEnable" $1
      WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyServer" $2
      WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Internet Settings" "ProxyOverride" $3
    pw_drop:
    DeleteRegKey HKLM "Software\KernelEx\ProtowebBackup"
  pw_none:

  ;Files to uninstall
  IfFileExists "$WINDIR\SYSBCKUP\KERNEL32.DLL" 0 +5
    GetTempFileName $0 "$SYSDIR"
    Delete $0
    CopyFiles /SILENT "$WINDIR\SYSBCKUP\KERNEL32.DLL" $0
    Rename /REBOOTOK $0 "$SYSDIR\kernel32.dll"

  Delete /REBOOTOK "$INSTDIR\KernelEx.dll"
  Delete /REBOOTOK "$INSTDIR\kexbases.dll"
  Delete /REBOOTOK "$INSTDIR\kexbasen.dll"
  Delete /REBOOTOK "$INSTDIR\kexuni.dll"
  Delete "$INSTDIR\core.ini"
  UnRegDLL "$INSTDIR\sheet.dll"
  Delete /REBOOTOK "$INSTDIR\sheet.dll"
  UnRegDLL "$INSTDIR\kexCOM.dll"
  Delete /REBOOTOK "$INSTDIR\kexCOM.dll"
  Delete "$INSTDIR\license.txt"
  Delete "$INSTDIR\Release Notes.txt"
  
  Delete /REBOOTOK "$INSTDIR\VKrnlEx.vxd"
  
  Delete /REBOOTOK "$INSTDIR\msimg32.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "MSIMG32"
  Delete /REBOOTOK "$INSTDIR\pdh.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "PDH"
  Delete /REBOOTOK "$INSTDIR\psapi.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "PSAPI"
  Delete /REBOOTOK "$INSTDIR\uxtheme.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "UXTHEME"
  Delete /REBOOTOK "$INSTDIR\wtsapi32.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "WTSAPI32"
  Delete /REBOOTOK "$INSTDIR\userenv.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "USERENV"
  Delete /REBOOTOK "$INSTDIR\kextls.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "KEXTLS"
  Delete /REBOOTOK "$INSTDIR\bcrypt.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "BCRYPT"
  Delete /REBOOTOK "$INSTDIR\winhttp.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "WINHTTP"
  Delete /REBOOTOK "$INSTDIR\dbghelp.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "DBGHELP"
  Delete /REBOOTOK "$INSTDIR\normaliz.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "NORMALIZ"
  Delete /REBOOTOK "$INSTDIR\dnsapi.dll"
  DeleteRegValue HKLM "Software\KernelEx\KnownDLLs" "DNSAPI"
  !insertmacro un.KexApiSets
  Delete /REBOOTOK "$INSTDIR\kexrt.dll"
  Delete "$INSTDIR\certs\roots.pem"
  RMDir "$INSTDIR\certs\local"
  RMDir "$INSTDIR\certs"
  
  File "util\sdbcreate\sdbdb\kexsdb.u.reg"
  ExecWait '"$WINDIR\regedit.exe" /s "$INSTDIR\kexsdb.u.reg"'
  Delete "$INSTDIR\kexsdb.u.reg"
  Delete /REBOOTOK "$WINDIR\AppPatch\Custom\KernelEx.sdb"
  RMDir "$WINDIR\AppPatch\Custom"
  
  Delete "$INSTDIR\verify.exe"
  DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "KexVerify"

  Delete "$INSTDIR\Uninstall.exe"

  RMDir /r "$INSTDIR\MSLU"
  WriteINIStr $WINDIR\wininit.ini Rename DIRNUL $INSTDIR

  ;remove Start Menu shortcuts
  !insertmacro MUI_STARTMENU_GETFOLDER Application $StartMenuFolder
  RMDir /r "$SMPROGRAMS\$StartMenuFolder"

  MessageBox MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2 "$(DESC_SETTINGS_PRESERVE)" IDYES +2 IDNO 0
    DeleteRegKey HKLM "Software\KernelEx"
  
  DeleteRegKey HKLM "System\CurrentControlSet\Services\VxD\VKRNLEX"
  DeleteRegKey HKLM "System\CurrentControlSet\Control\MPRServices\KernelEx"
  DeleteRegKey /ifempty HKLM "System\CurrentControlSet\Control\MPRServices"
  
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\KernelEx"
  
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot" ""
  SetRebootFlag true

SectionEnd

;--------------------------------
; Detect obsolete pre-4.0 KUP or KEX
Function DetectOldKex

  System::Call "kernel32::KUPVersion(m .r0)"
  StrCmp $0 "" 0 +4
    System::Call "kernel32::KEXVersion(m .r0)"
    StrCmp $0 "" 0 +2
      Return
  StrCpy $1 $0 1 0
  IntCmp $1 4 +3 0 +3
    MessageBox MB_ICONSTOP|MB_OK "Setup has detected previous version of KernelEx ($0) installed on this computer. Please uninstall it before continuing."
    Abort

FunctionEnd

;--------------------------------
; We can't predict future... downgrading from higher version is forbidden
Function DetectDowngrade

  System::Call "kernelex::kexGetKEXVersion() i.r0 ? u"
  StrCmp $0 "" 0 +2
    Return
  IntCmp $0 ${_VERSION_CODE} +3 +3 0
    MessageBox MB_ICONSTOP|MB_OK "Can't downgrade. Please uninstall currently installed version of KernelEx before continuing."
    Abort

FunctionEnd

;--------------------------------
;Hardware found on this PC: its components say so on the Components page,
;and "Recommended" ticks them (the disk driver is never marked)

;Devices Windows has recorded in HKLM\Enum\PCI. That includes cards taken out
;since (a driver ticked for one costs a little disk space: it loads only for
;its device), but HKEY_DYN_DATA would miss a card whose New Hardware wizard
;was cancelled, which Windows only records once it has a driver.
;KexPciScan: $R7 = mode (0: ID starts with, 1: ID contains, 2: compatible
;IDs contain), $R8 = the text; 1/0 in $R9. The ID is "VEN_...&DEV_...".
Function KexPciScan
  Push $R0
  Push $R1
  Push $R2
  Push $R3
  StrCpy $R9 0
  StrCpy $R0 0
  kps_loop:
    EnumRegKey $R2 HKLM "Enum\PCI" $R0
    StrCmp $R2 "" kps_done
    IntOp $R0 $R0 + 1
    EnumRegKey $R1 HKLM "Enum\PCI\$R2" 0
    StrCmp $R1 "" kps_loop
    StrCmp $R7 0 0 kps_contains
      StrLen $R3 $R8
      StrCpy $R3 $R2 $R3
      StrCmp $R3 $R8 kps_found kps_loop
    kps_contains:
    StrCmp $R7 2 0 +2
      ReadRegStr $R2 HKLM "Enum\PCI\$R2\$R1" "CompatibleIDs"
    ClearErrors
    ${WordFind} "$R2" "$R8" "E+1{" $R3
    IfErrors kps_loop
  kps_found:
    StrCpy $R9 1
  kps_done:
  ClearErrors
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
FunctionEnd

;a PCI device whose ID starts with this text: $R9
!macro KexPciHas prefix
  Push "${prefix}"
  Call KexPciHas
!macroend

Function KexPciHas
  Exch $R8
  Push $R7
  StrCpy $R7 0
  Call KexPciScan
  Pop $R7
  Pop $R8
FunctionEnd

;a PCI device whose ID contains this text (e.g. a subsystem ID): $R9
Function KexPciNameHas
  Exch $R8
  Push $R7
  StrCpy $R7 1
  Call KexPciScan
  Pop $R7
  Pop $R8
FunctionEnd

;a PCI device whose compatible IDs contain this text (a class code): $R9
Function KexPciClass
  Exch $R8
  Push $R7
  StrCpy $R7 2
  Call KexPciScan
  Pop $R7
  Pop $R8
FunctionEnd

;marks a driver whose hardware is in this PC and makes it part of
;"Recommended" (install type 1; .onInit applies the type afterwards)
!macro KexMarkFound sec
  SectionGetText ${sec} $R7
  SectionSetText ${sec} "$R7 - found on this PC"
  SectionGetInstTypes ${sec} $R7
  IntOp $R7 $R7 | 1
  SectionSetInstTypes ${sec} $R7
!macroend

Function KexFindHardware
  !insertmacro KexPciHas "VEN_10EC&DEV_8139"
  StrCmp $R9 1 0 kfh_1
    !insertmacro KexMarkFound ${SECKEXRL}
  kfh_1:
  Push "CC_0C0320"
  Call KexPciClass
  StrCmp $R9 1 0 kfh_2
    !insertmacro KexMarkFound ${SECKEXEHCI}
  kfh_2:
  Push "CC_010601"
  Call KexPciClass
  StrCmp $R9 1 0 kfh_noahci
    !insertmacro KexMarkFound ${SECKEXAHCI}
  kfh_noahci:
  Push "CC_010802"
  Call KexPciClass
  StrCmp $R9 1 0 kfh_nonvme
    !insertmacro KexMarkFound ${SECKEXNVME}
  kfh_nonvme:
  Push "CC_0805"
  Call KexPciClass
  StrCmp $R9 1 0 kfh_nosdhc
    !insertmacro KexMarkFound ${SECKEXSDHC}
  kfh_nosdhc:
  Push "CC_0401"
  Call KexPciClass
  StrCmp $R9 1 0 kfh_3
    !insertmacro KexMarkFound ${SECKEXAC97}
  kfh_3:
  Push "CC_0403"
  Call KexPciClass
  StrCmp $R9 1 0 kfh_nohda
    !insertmacro KexMarkFound ${SECKEXHDA}
  kfh_nohda:
  !insertmacro KexPciHas "VEN_1AF4&DEV_1000"
  StrCmp $R9 1 kfh_vio
  !insertmacro KexPciHas "VEN_1AF4&DEV_1041"
  StrCmp $R9 1 0 kfh_novio
  kfh_vio:
    !insertmacro KexMarkFound ${SECKEXVIO}
  kfh_novio:
  ;Intel PRO/1000: Intel's 10xx device IDs are its gigabit adapters
  Push "VEN_168C&DEV_00"
  Call KexPciNameHas
  StrCmp $R9 1 0 kfh_noathn
    !insertmacro KexMarkFound ${SECKEXATHN}
  kfh_noathn:
  Push "VEN_8086&DEV_10"
  Call KexPciNameHas
  StrCmp $R9 1 0 kfh_noem
    !insertmacro KexMarkFound ${SECKEXEM}
  kfh_noem:
  ;Intel chipset: an Intel ISA/LPC bridge
  Push "VEN_8086"
  Call KexPciNameHas
  StrCmp $R9 1 0 kfh_nochip
  Push "CC_0601"
  Call KexPciClass
  StrCmp $R9 1 0 kfh_nochip
    !insertmacro KexMarkFound ${SECKEXCHIP}
  kfh_nochip:
  ;QEMU (its VGA, its PCI devices) or VMware
  !insertmacro KexPciHas "VEN_1234&DEV_1111"
  StrCmp $R9 1 kfh_vm
  !insertmacro KexPciHas "VEN_1AF4"
  StrCmp $R9 1 kfh_vm
  !insertmacro KexPciHas "VEN_1B36"
  StrCmp $R9 1 kfh_vm
  !insertmacro KexPciHas "VEN_15AD"
  StrCmp $R9 1 kfh_vm
  ;QEMU's chipset devices carry its subsystem vendor (1AF4), VMware's 15AD
  Push "SUBSYS_11001AF4"
  Call KexPciNameHas
  StrCmp $R9 1 kfh_vm
  Push "15AD&REV"
  Call KexPciNameHas
  StrCmp $R9 1 0 kfh_novm
  kfh_vm:
    !insertmacro KexMarkFound ${SECKEXVMM}
  kfh_novm:
FunctionEnd

;--------------------------------
;.onInit

Function .onInit

  ${If} ${IsWin98}
  ${OrIf} ${IsWinME}
  Goto lbl_Ok
  ${EndIf}
  
  MessageBox MB_ICONSTOP|MB_OK "This program requires Windows 98 or Windows Millennium."
  Abort
  
  lbl_Ok:

  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot"
  IfErrors +3
    MessageBox MB_ICONSTOP|MB_OK "Detected unfinished previous installation.$\n\
      You have to restart the system in order to complete it before you can proceed further."
    Abort

  Call DetectOldKex
  Call DetectDowngrade
  Call KexFindHardware
  ;"Recommended" again, now with the drivers for hardware found on this PC
  SetCurInstType 0

  ;/MEMX: also "Use up to 2 GB of RAM" (for unattended installs and tests)
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "/MEMX" $1
  ${IfNot} ${Errors}
    !insertmacro SelectSection ${SECKEXMEMX}
  ${EndIf}
  ClearErrors
  ${GetOptions} $0 "/RAMD" $1
  ${IfNot} ${Errors}
    !insertmacro SelectSection ${SECKEXRAM}
  ${EndIf}
  ClearErrors
  ${GetOptions} $0 "/MEMA" $1
  ${IfNot} ${Errors}
    !insertmacro SelectSection ${SECKEXMEMA}
  ${EndIf}
  ;/EXFAT, /ATA: also "exFAT drives" and "Disks over 128 GB" (unattended installs and
  ;tests; both stay unticked in the wizard)
  ClearErrors
  ${GetOptions} $0 "/EXFAT" $1
  ${IfNot} ${Errors}
    !insertmacro SelectSection ${SECKEXFAT}
  ${EndIf}
  ClearErrors
  ${GetOptions} $0 "/ATA" $1
  ${IfNot} ${Errors}
    !insertmacro SelectSection ${SECKEXATA}
  ${EndIf}
  ;/RES: also "Native panel resolution for Intel graphics"
  ClearErrors
  ${GetOptions} $0 "/RES" $1
  ${IfNot} ${Errors}
    !insertmacro SelectSection ${SECKEXRES}
  ${EndIf}

FunctionEnd

Function un.onInit

  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\RunServicesOnce" "KexNeedsReboot"
  IfErrors +3
    MessageBox MB_ICONSTOP|MB_OK "Detected unfinished previous installation.$\n\
      You have to restart the system in order to complete it before you can proceed further."
    Abort
  
FunctionEnd

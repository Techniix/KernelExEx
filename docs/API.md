# KernelExEx API inventory

Generated from the sources by `toolchain/gen_api_inventory.py`; do not edit by hand.
The same data is in [`api.json`](api.json). See [`PORTING.md`](PORTING.md) for how to use it.

Default configuration: `DCFG1 contents=std,kexbases,kexbasen,kextls,kexrt`.

Kinds:

* **new**: added (not in Windows 98 SE)
* **replaced**: replaced or extended (Windows 98 SE has a weaker version)
* **stub**: stub: exists so programs load, fails with ERROR_CALL_NOT_IMPLEMENTED or similar
* **mslu**: forwarded to the Microsoft Layer for Unicode (unicows.dll), or to KernelExEx's kexuni.dll when MSLU is not installed

| DLL | added | replaced | stub | MSLU | provided by |
|---|---|---|---|---|---|
| ADVAPI32.DLL | 24 | 61 | 35 | 14 | kexbasen, kexbases, kexrt, kextls |
| BCRYPT.DLL | 10 | 0 | 0 | 0 | bcrypt.dll |
| COMCTL32.DLL | 0 | 1 | 0 | 0 | kexbases |
| COMDLG32.DLL | 2 | 4 | 0 | 7 | kexbasen, kexbases |
| CRYPTUI.DLL | 1 | 0 | 0 | 0 | kexbasen |
| DBGHELP.DLL | 17 | 0 | 0 | 0 | dbghelp.dll |
| GDI32.DLL | 11 | 32 | 6 | 26 | kexbasen, kexbases |
| IPHLPAPI.DLL | 1 | 0 | 0 | 0 | kexrt |
| KERNEL32.DLL | 122 | 142 | 10 | 63 | kexbasen, kexbases, kexrt |
| KEXTLS.DLL | 21 | 0 | 0 | 0 | kextls.dll |
| MSIMG32.DLL | 5 | 0 | 0 | 0 | msimg32.dll |
| MSVCRT.DLL | 9 | 0 | 0 | 0 | kexrt, kextls |
| NETAPI32.DLL | 4 | 0 | 0 | 0 | kexrt |
| NORMALIZ.DLL | 1 | 0 | 0 | 0 | normaliz.dll |
| NTDLL.DLL | 11 | 0 | 0 | 0 | kexrt |
| OLE32.DLL | 3 | 0 | 0 | 0 | kexbasen, kexrt |
| OLEAUT32.DLL | 1 | 0 | 0 | 0 | kexrt |
| PDH.DLL | 71 | 0 | 0 | 0 | pdh.dll |
| PSAPI.DLL | 18 | 0 | 0 | 0 | psapi.dll |
| RPCRT4.DLL | 0 | 4 | 0 | 0 | kexbasen |
| SETUPAPI.DLL | 5 | 0 | 0 | 0 | kexrt |
| SHELL32.DLL | 10 | 6 | 2 | 11 | kexbasen, kexbases |
| SHFOLDER.DLL | 2 | 0 | 0 | 0 | kexbasen |
| SHLWAPI.DLL | 2 | 0 | 0 | 0 | kexrt |
| USER32.DLL | 23 | 83 | 2 | 55 | kexbasen, kexbases, kexrt |
| USERENV.DLL | 16 | 0 | 0 | 0 | userenv.dll |
| UXTHEME.DLL | 48 | 0 | 0 | 0 | uxtheme.dll |
| VERSION.DLL | 0 | 6 | 0 | 0 | kexbases |
| WINHTTP.DLL | 19 | 0 | 0 | 0 | winhttp.dll |
| WINMM.DLL | 0 | 2 | 0 | 0 | kexbasen |
| WINSPOOL.DRV | 2 | 1 | 4 | 24 | kexbasen |
| WS2_32.DLL | 9 | 1 | 0 | 0 | kexbasen, kexrt |
| WTSAPI32.DLL | 20 | 0 | 0 | 0 | wtsapi32.dll |

## ADVAPI32.DLL

**new** (24): `CheckTokenMembership`, `CreateRestrictedToken`, `CreateWellKnownSid`, `CredDeleteA`, `CredDeleteW`, `CredEnumerateA`, `CredEnumerateW`, `CredFree`, `CredReadA`, `CredReadW`, `CredWriteA`, `CredWriteW`, `LsaAddAccountRights`, `LsaClose`, `LsaEnumerateAccountRights`, `LsaNtStatusToWinError`, `LsaOpenPolicy`, `LsaRemoveAccountRights`, `LsaRetrievePrivateData`, `LsaStorePrivateData`, `RegDisablePredefinedCache`, `RegOpenCurrentUser`, `SystemFunction036`, `TraceMessage`

**replaced** (61): `AccessCheck`, `AddAccessAllowedAce`, `AdjustTokenPrivileges`, `AllocateAndInitializeSid`, `CopySid`, `DeleteAce`, `DuplicateToken`, `DuplicateTokenEx`, `EqualPrefixSid`, `EqualSid`, `FreeSid`, `GetAce`, `GetFileSecurityA`, `GetFileSecurityW`, `GetLengthSid`, `GetNamedSecurityInfoA`, `GetNamedSecurityInfoW`, `GetSecurityDescriptorControl`, `GetSecurityDescriptorDacl`, `GetSecurityDescriptorGroup`, `GetSecurityDescriptorLength`, `GetSecurityDescriptorOwner`, `GetSecurityDescriptorSacl`, `GetSidIdentifierAuthority`, `GetSidLengthRequired`, `GetSidSubAuthority`, `GetSidSubAuthorityCount`, `GetTokenInformation`, `ImpersonateSelf`, `InitializeAcl`, `InitializeSecurityDescriptor`, `InitializeSid`, `IsValidSecurityDescriptor`, `IsValidSid`, `LookupAccountSidA`, `LookupAccountSidW`, `LookupPrivilegeValueA`, `LookupPrivilegeValueW`, `MakeSelfRelativeSD`, `OpenProcessToken`, `OpenThreadToken`, `PrivilegeCheck`, `RegCreateKeyExW`, `RegCreateKeyW`, `RegDeleteKeyW`, `RegEnumValueW`, `RegGetKeySecurity`, `RegOpenKeyExW`, `RegOpenKeyW`, `RegQueryValueExW`, `RegSetValueExA`, `RegSetValueExW`, `RevertToSelf`, `SetFileSecurityA`, `SetFileSecurityW`, `SetKernelObjectSecurity`, `SetSecurityDescriptorDacl`, `SetSecurityDescriptorGroup`, `SetSecurityDescriptorOwner`, `SetSecurityDescriptorSacl`, `SetThreadToken`

**stub** (35): `ConvertSecurityDescriptorToStringSecurityDescriptorA`, `ConvertSecurityDescriptorToStringSecurityDescriptorW`, `ConvertSidToStringSidA`, `ConvertSidToStringSidW`, `ConvertStringSecurityDescriptorToSecurityDescriptorA`, `ConvertStringSecurityDescriptorToSecurityDescriptorW`, `ConvertStringSidToSidA`, `ConvertStringSidToSidW`, `CreateProcessWithLogonW`, `CryptAcquireContextW`, `CryptEnumProvidersW`, `CryptEnumProviderTypesW`, `CryptGetDefaultProviderW`, `CryptSetProviderExW`, `CryptSetProviderW`, `CryptSignHashW`, `CryptVerifySignatureW`, `DecryptFileA`, `DecryptFileW`, `EncryptFileA`, `EncryptFileW`, `EnumServicesStatusExA`, `EnumServicesStatusExW`, `FileEncryptionStatusA`, `FileEncryptionStatusW`, `InitiateSystemShutdownExA`, `InitiateSystemShutdownExW`, `IsWellKnownSid`, `NotifyBootConfigStatus`, `OpenSCManagerA`, `OpenSCManagerW`, `QueryServiceStatusEx`, `QueryWindows31FilesMigration`, `RegOverridePredefKey`, `SynchronizeWindows31FilesAndWindowsNTRegistry`

**mslu** (14): `GetUserNameW`, `IsTextUnicode`, `RegConnectRegistryW`, `RegDeleteValueW`, `RegEnumKeyExW`, `RegEnumKeyW`, `RegLoadKeyW`, `RegQueryInfoKeyW`, `RegQueryMultipleValuesW`, `RegQueryValueW`, `RegReplaceKeyW`, `RegSaveKeyW`, `RegSetValueW`, `RegUnLoadKeyW`


## BCRYPT.DLL

net/bcrypt: CNG subset: RNG, MD5, SHA-1, SHA-2, HMAC

**new** (10): `BCryptCloseAlgorithmProvider`, `BCryptCreateHash`, `BCryptDestroyHash`, `BCryptDuplicateHash`, `BCryptFinishHash`, `BCryptGenRandom`, `BCryptGetProperty`, `BCryptHash`, `BCryptHashData`, `BCryptOpenAlgorithmProvider`


## COMCTL32.DLL

**replaced** (1): `InitCommonControlsEx`


## COMDLG32.DLL

**new** (2): `PrintDlgExA`, `PrintDlgExW`

**replaced** (4): `GetOpenFileNameA`, `GetOpenFileNameW`, `GetSaveFileNameA`, `GetSaveFileNameW`

**mslu** (7): `ChooseColorW`, `ChooseFontW`, `FindTextW`, `GetFileTitleW`, `PageSetupDlgW`, `PrintDlgW`, `ReplaceTextW`


## CRYPTUI.DLL

**new** (1): `CryptUIDlgViewContext`


## DBGHELP.DLL

net/dbghelp: the XP debug-help API on 98's imagehlp (stacks, symbols)

**new** (17): `EnumerateLoadedModules64`, `ImageNtHeader`, `MiniDumpWriteDump`, `StackWalk64`, `SymCleanup`, `SymFromAddr`, `SymFunctionTableAccess64`, `SymGetLineFromAddr64`, `SymGetModuleBase64`, `SymGetModuleInfo64`, `SymGetOptions`, `SymGetSymFromAddr64`, `SymInitialize`, `SymLoadModule64`, `SymLoadModuleEx`, `SymSetOptions`, `UnDecorateSymbolName`


## GDI32.DLL

**new** (11): `AddFontResourceExA`, `AddFontResourceExW`, `GetCharABCWidthsI`, `GetCharWidthI`, `GetFontUnicodeRanges`, `GetGlyphIndicesA`, `GetGlyphIndicesW`, `GetTextExtentExPointI`, `GetTextExtentPointI`, `RemoveFontResourceExA`, `RemoveFontResourceExW`

**replaced** (32): `AddFontResourceW`, `CreateDIBSection`, `CreateFontIndirectA`, `DeleteObject`, `EnumFontFamiliesExA`, `EnumFontFamiliesExW`, `EnumFontFamiliesW`, `EnumFontsW`, `ExtCreatePen`, `ExtTextOutA`, `ExtTextOutW`, `GetCharABCWidthsW`, `GetCharWidth32A`, `GetCharWidth32W`, `GetGlyphOutlineA`, `GetGlyphOutlineW`, `GetObjectType`, `GetObjectW`, `GetRandomRgn`, `GetTextExtentPoint32A`, `GetTextExtentPoint32W`, `GetTextMetricsA`, `GetWorldTransform`, `MaskBlt`, `ModifyWorldTransform`, `PolyTextOutA`, `PolyTextOutW`, `RemoveFontResourceW`, `SelectObject`, `SetGraphicsMode`, `SetMapMode`, `SetWorldTransform`

**stub** (6): `AddFontMemResourceEx`, `GetDCBrushColor`, `GetDCPenColor`, `RemoveFontMemResourceEx`, `SetDCBrushColor`, `SetDCPenColor`

**mslu** (26): `CopyEnhMetaFileW`, `CopyMetaFileW`, `CreateColorSpaceW`, `CreateDCW`, `CreateEnhMetaFileW`, `CreateFontIndirectW`, `CreateFontW`, `CreateICW`, `CreateMetaFileW`, `CreateScalableFontResourceW`, `EnumICMProfilesW`, `GetCharacterPlacementW`, `GetEnhMetaFileDescriptionW`, `GetEnhMetaFileW`, `GetICMProfileW`, `GetKerningPairsW`, `GetLogColorSpaceW`, `GetMetaFileW`, `GetOutlineTextMetricsW`, `GetTextExtentExPointW`, `GetTextFaceW`, `GetTextMetricsW`, `ResetDCW`, `SetICMProfileW`, `StartDocW`, `UpdateICMRegKeyW`


## IPHLPAPI.DLL

**new** (1): `GetAdaptersAddresses`


## KERNEL32.DLL

**new** (122): `AcquireSRWLockExclusive`, `AcquireSRWLockShared`, `AddVectoredExceptionHandler`, `AssignProcessToJobObject`, `AttachConsole`, `CancelIoEx`, `CancelTimerQueueTimer`, `ChangeTimerQueueTimer`, `CheckRemoteDebuggerPresent`, `CreateEventExA`, `CreateEventExW`, `CreateFiberEx`, `CreateJobObjectA`, `CreateJobObjectW`, `CreateMutexExA`, `CreateMutexExW`, `CreateSemaphoreExA`, `CreateSemaphoreExW`, `CreateTimerQueue`, `CreateTimerQueueTimer`, `DecodePointer`, `DecodeSystemPointer`, `DelayLoadFailureHook`, `DeleteTimerQueue`, `DeleteTimerQueueEx`, `DeleteTimerQueueTimer`, `EncodePointer`, `EncodeSystemPointer`, `EnumUILanguagesA`, `EnumUILanguagesW`, `FlsAlloc`, `FlsFree`, `FlsGetValue`, `FlsSetValue`, `FlushProcessWriteBuffers`, `GetConsoleWindow`, `GetCurrentConsoleFont`, `GetCurrentProcessorNumber`, `GetFileSizeEx`, `GetGeoInfoW`, `GetLogicalProcessorInformation`, `GetModuleHandleExA`, `GetModuleHandleExW`, `GetNamedPipeClientProcessId`, `GetNamedPipeClientSessionId`, `GetNamedPipeServerProcessId`, `GetNamedPipeServerSessionId`, `GetNativeSystemInfo`, `GetNumaHighestNodeNumber`, `GetProcessId`, `GetQueuedCompletionStatusEx`, `GetSystemDefaultUILanguage`, `GetSystemTimePreciseAsFileTime`, `GetSystemWindowsDirectoryA`, `GetSystemWindowsDirectoryW`, `GetThreadGroupAffinity`, `GetTickCount64`, `GetUserDefaultUILanguage`, `GetUserGeoID`, `GetVolumeNameForVolumeMountPointA`, `GetVolumeNameForVolumeMountPointW`, `GetVolumePathNameA`, `GetVolumePathNameW`, `GlobalMemoryStatusEx`, `HeapQueryInformation`, `InitializeConditionVariable`, `InitializeCriticalSectionEx`, `InitializeSListHead`, `InitializeSRWLock`, `InitOnceBeginInitialize`, `InitOnceComplete`, `InitOnceExecuteOnce`, `InitOnceInitialize`, `InterlockedCompareExchange64`, `InterlockedFlushSList`, `InterlockedPopEntrySList`, `InterlockedPushEntrySList`, `IsProcessInJob`, `IsWow64Process`, `KEXVersion`, `Module32FirstW`, `Module32NextW`, `MoveFileWithProgressA`, `MoveFileWithProgressW`, `OpenJobObjectA`, `OpenJobObjectW`, `OpenThread`, `Process32FirstW`, `Process32NextW`, `ProcessIdToSessionId`, `QueryDepthSList`, `QueryInformationJobObject`, `QueryUnbiasedInterruptTime`, `QueueUserWorkItem`, `RegisterWaitForSingleObject`, `RegisterWaitForSingleObjectEx`, `ReleaseSRWLockExclusive`, `ReleaseSRWLockShared`, `RemoveVectoredExceptionHandler`, `RestoreLastError`, `RtlCaptureContext`, `SetDllDirectoryA`, `SetDllDirectoryW`, `SetFileCompletionNotificationModes`, `SetFilePointerEx`, `SetInformationJobObject`, `SetThreadUILanguage`, `SetTimerQueueTimer`, `SleepConditionVariableCS`, `SleepConditionVariableSRW`, `TerminateJobObject`, `TryAcquireSRWLockExclusive`, `TryAcquireSRWLockShared`, `TzSpecificLocalTimeToSystemTime`, `UnregisterWait`, `UnregisterWaitEx`, `VerifyVersionInfoA`, `VerifyVersionInfoW`, `VerSetConditionMask`, `WakeAllConditionVariable`, `WakeConditionVariable`, `WTSGetActiveConsoleSessionId`

**replaced** (142): `AddAtomW`, `CallNamedPipeA`, `CallNamedPipeW`, `CancelIo`, `CloseHandle`, `CompareStringW`, `ConnectNamedPipe`, `CopyFileExA`, `CopyFileExW`, `CopyFileW`, `CreateDirectoryExW`, `CreateDirectoryW`, `CreateEventA`, `CreateEventW`, `CreateFileA`, `CreateFileMappingA`, `CreateFileMappingW`, `CreateFileW`, `CreateIoCompletionPort`, `CreateMutexA`, `CreateMutexW`, `CreateNamedPipeA`, `CreateNamedPipeW`, `CreateSemaphoreA`, `CreateSemaphoreW`, `CreateThread`, `CreateWaitableTimerA`, `CreateWaitableTimerW`, `DefineDosDeviceW`, `DeleteCriticalSection`, `DeleteFileW`, `DisconnectNamedPipe`, `EnterCriticalSection`, `ExitProcess`, `FindAtomW`, `FindFirstChangeNotificationW`, `FindFirstFileExA`, `FindFirstFileExW`, `FindFirstFileW`, `FindNextFileW`, `FindResourceExW`, `FindResourceW`, `FlushFileBuffers`, `FoldStringA`, `FoldStringW`, `FreeEnvironmentStringsW`, `GetAtomNameW`, `GetCurrentDirectoryW`, `GetDefaultCommConfigW`, `GetDiskFreeSpaceA`, `GetDiskFreeSpaceExA`, `GetDiskFreeSpaceExW`, `GetDiskFreeSpaceW`, `GetEnvironmentStringsW`, `GetFileAttributesExW`, `GetFileAttributesW`, `GetFileInformationByHandle`, `GetFileSize`, `GetFileTime`, `GetFileType`, `GetFullPathNameW`, `GetHandleInformation`, `GetLocaleInfoW`, `GetLongPathNameW`, `GetModuleFileNameW`, `GetModuleHandleW`, `GetNamedPipeHandleStateA`, `GetNamedPipeHandleStateW`, `GetNamedPipeInfo`, `GetOverlappedResult`, `GetQueuedCompletionStatus`, `GetShortPathNameW`, `GetStartupInfoW`, `GetStringTypeExW`, `GetStringTypeW`, `GetSystemDirectoryW`, `GetTempFileNameA`, `GetTempFileNameW`, `GetTempPathW`, `GetVersion`, `GetVersionExA`, `GetVersionExW`, `GetWindowsDirectoryW`, `GlobalAddAtomW`, `GlobalFindAtomW`, `GlobalGetAtomNameW`, `GlobalLock`, `GlobalUnlock`, `HeapAlloc`, `HeapCreate`, `HeapDestroy`, `HeapFree`, `HeapLock`, `HeapReAlloc`, `HeapSize`, `HeapUnlock`, `InitializeCriticalSectionAndSpinCount`, `IsProcessorFeaturePresent`, `LCMapStringW`, `LoadLibraryExW`, `LoadLibraryW`, `LockFileEx`, `lstrcmpiW`, `lstrcmpW`, `lstrcpynW`, `MapViewOfFile`, `MapViewOfFileEx`, `MoveFileExA`, `MoveFileExW`, `MoveFileW`, `MultiByteToWideChar`, `OutputDebugStringW`, `PeekNamedPipe`, `PostQueuedCompletionStatus`, `ReadConsoleInputW`, `ReadFile`, `ReadFileEx`, `RemoveDirectoryW`, `SearchPathW`, `SetConsoleTitleW`, `SetCurrentDirectoryW`, `SetFileAttributesW`, `SetHandleInformation`, `SetNamedPipeHandleState`, `SystemTimeToTzSpecificLocalTime`, `TlsAlloc`, `TlsFree`, `TlsGetValue`, `TlsSetValue`, `TransactNamedPipe`, `TryEnterCriticalSection`, `UnlockFileEx`, `VerLanguageNameW`, `VirtualAllocEx`, `VirtualFreeEx`, `VirtualQuery`, `VirtualQueryEx`, `WaitNamedPipeA`, `WaitNamedPipeW`, `WideCharToMultiByte`, `WriteFile`, `WriteFileEx`

**stub** (10): `CreateHardLinkA`, `CreateHardLinkW`, `GetComputerNameExA`, `GetComputerNameExW`, `GetProcessIoCounters`, `HeapSetInformation`, `IsValidLanguageGroup`, `ReplaceFileA`, `ReplaceFileW`, `RtlCaptureStackBackTrace`

**mslu** (63): `BuildCommDCBAndTimeoutsW`, `BuildCommDCBW`, `CommConfigDialogW`, `CreateMailslotW`, `CreateProcessW`, `EnumCalendarInfoExW`, `EnumCalendarInfoW`, `EnumDateFormatsExW`, `EnumDateFormatsW`, `EnumSystemCodePagesW`, `EnumSystemLocalesW`, `EnumTimeFormatsW`, `ExpandEnvironmentStringsW`, `FatalAppExitW`, `FillConsoleOutputCharacterW`, `FormatMessageW`, `GetCalendarInfoW`, `GetComputerNameW`, `GetConsoleTitleW`, `GetCPInfoExW`, `GetCurrencyFormatW`, `GetDateFormatW`, `GetDriveTypeW`, `GetEnvironmentVariableW`, `GetLogicalDriveStringsW`, `GetNumberFormatW`, `GetPrivateProfileIntW`, `GetPrivateProfileSectionNamesW`, `GetPrivateProfileSectionW`, `GetPrivateProfileStringW`, `GetPrivateProfileStructW`, `GetProfileIntW`, `GetProfileSectionW`, `GetProfileStringW`, `GetTimeFormatW`, `GetVolumeInformationW`, `IsBadStringPtrW`, `OpenEventW`, `OpenFileMappingW`, `OpenMutexW`, `OpenSemaphoreW`, `OpenWaitableTimerW`, `PeekConsoleInputW`, `QueryDosDeviceW`, `ReadConsoleOutputCharacterW`, `ReadConsoleOutputW`, `ReadConsoleW`, `ScrollConsoleScreenBufferW`, `SetCalendarInfoW`, `SetComputerNameW`, `SetDefaultCommConfigW`, `SetEnvironmentVariableW`, `SetLocaleInfoW`, `SetVolumeLabelW`, `WriteConsoleInputW`, `WriteConsoleOutputCharacterW`, `WriteConsoleOutputW`, `WriteConsoleW`, `WritePrivateProfileSectionW`, `WritePrivateProfileStringW`, `WritePrivateProfileStructW`, `WriteProfileSectionW`, `WriteProfileStringW`


## KEXTLS.DLL

net/kextls: direct TLS client, digest and random API (include/kextls.h)

**new** (21): `kextls_abi_version`, `kextls_client_new`, `kextls_close_notify`, `kextls_digest_block`, `kextls_digest_dup`, `kextls_digest_final`, `kextls_digest_free`, `kextls_digest_new`, `kextls_digest_size`, `kextls_digest_update`, `kextls_free`, `kextls_get_info`, `kextls_handshake`, `kextls_last_entropy_report`, `kextls_pending`, `kextls_random`, `kextls_read`, `kextls_strerror`, `kextls_trust_store_count`, `kextls_trust_store_load_pem`, `kextls_write`


## MSIMG32.DLL

auxiliary/msimg32

**new** (5): `AlphaBlend`, `DllInitialize`, `GradientFill`, `TransparentBlt`, `vSetDdrawflag`


## MSVCRT.DLL

**new** (9): `_vsnprintf_s`, `_wsopen_s`, `fopen_s`, `rand_s`, `sscanf_s`, `strtok_s`, `wcscat_s`, `wcscpy_s`, `wcstombs_s`


## NETAPI32.DLL

**new** (4): `NetApiBufferFree`, `NetGetDCName`, `NetShareEnum`, `NetUserGetInfo`


## NORMALIZ.DLL

net/normaliz: IdnToAscii (Punycode from Wine)

**new** (1): `IdnToAscii`


## NTDLL.DLL

**new** (11): `NtCreateKeyedEvent`, `NtOpenKeyedEvent`, `NtQueryObject`, `NtQuerySection`, `NtReleaseKeyedEvent`, `NtWaitForKeyedEvent`, `RtlAcquireResourceExclusive`, `RtlAcquireResourceShared`, `RtlDeleteResource`, `RtlInitializeResource`, `RtlReleaseResource`


## OLE32.DLL

**new** (3): `CoAllowSetForegroundWindow`, `CoGetContextToken`, `CoWaitForMultipleHandles`


## OLEAUT32.DLL

**new** (1): `SetOaNoCache`


## PDH.DLL

auxiliary/pdh (stubs)

**new** (71): `PdhAddCounterA`, `PdhAddCounterW`, `PdhBrowseCountersA`, `PdhBrowseCountersW`, `PdhCalculateCounterFromRawValue`, `PdhCloseLog`, `PdhCloseQuery`, `PdhCollectQueryData`, `PdhCollectQueryDataEx`, `PdhComputeCounterStatistics`, `PdhConnectMachineA`, `PdhConnectMachineW`, `PdhDecodeWmiPathA`, `PdhDecodeWmiPathW`, `PdhEncodeWmiPathA`, `PdhEncodeWmiPathW`, `PdhEnumMachinesA`, `PdhEnumMachinesW`, `PdhEnumObjectItemsA`, `PdhEnumObjectItemsW`, `PdhEnumObjectsA`, `PdhEnumObjectsW`, `PdhExpandCounterPathA`, `PdhExpandCounterPathW`, `PdhFormatFromRawValue`, `PdhGetCounterInfoA`, `PdhGetCounterInfoW`, `PdhGetCounterTimeBase`, `PdhGetDataSourceTimeRangeA`, `PdhGetDataSourceTimeRangeW`, `PdhGetDefaultPerfCounterA`, `PdhGetDefaultPerfCounterW`, `PdhGetDefaultPerfObjectA`, `PdhGetDefaultPerfObjectW`, `PdhGetDllVersion`, `PdhGetFormattedCounterArrayA`, `PdhGetFormattedCounterArrayW`, `PdhGetFormattedCounterValue`, `PdhGetLogFileSize`, `PdhGetRawCounterArrayA`, `PdhGetRawCounterArrayW`, `PdhGetRawCounterValue`, `PdhIsRealTimeQuery`, `PdhLogServiceCommandA`, `PdhLogServiceCommandW`, `PdhLogServiceControlA`, `PdhLogServiceControlW`, `PdhLookupPerfIndexByNameA`, `PdhLookupPerfIndexByNameW`, `PdhLookupPerfNameByIndexA`, `PdhLookupPerfNameByIndexW`, `PdhMakeCounterPathA`, `PdhMakeCounterPathW`, `PdhOpenLogA`, `PdhOpenLogW`, `PdhOpenQueryA`, `PdhOpenQueryW`, `PdhParseCounterPathA`, `PdhParseCounterPathW`, `PdhParseInstanceNameA`, `PdhParseInstanceNameW`, `PdhReadRawLogRecord`, `PdhRemoveCounter`, `PdhSelectDataSourceA`, `PdhSelectDataSourceW`, `PdhSetCounterScaleFactor`, `PdhSetQueryTimeRange`, `PdhUpdateLogA`, `PdhUpdateLogW`, `PdhValidatePathA`, `PdhValidatePathW`


## PSAPI.DLL

auxiliary/psapi

**new** (18): `EmptyWorkingSet`, `EnumPageFilesA`, `EnumPageFilesW`, `EnumProcesses`, `EnumProcessModules`, `GetModuleBaseNameA`, `GetModuleBaseNameW`, `GetModuleFileNameExA`, `GetModuleFileNameExW`, `GetModuleInformation`, `GetProcessFlags`, `GetProcessId`, `GetProcessImageFileNameA`, `GetProcessImageFileNameW`, `GetProcessMemoryInfo`, `InitializeProcessForWsWatch`, `QueryWorkingSet`, `QueryWorkingSetEx`


## RPCRT4.DLL

**replaced** (4): `NdrDllGetClassObject`, `RpcStringFreeW`, `UuidFromStringW`, `UuidToStringW`


## SETUPAPI.DLL

**new** (5): `CM_Get_Device_IDA`, `CM_Get_Device_IDW`, `CM_Get_Parent`, `CM_Locate_DevNodeA`, `CM_Locate_DevNodeW`


## SHELL32.DLL

**new** (10): `IsUserAnAdmin`, `SHBindToParent`, `SHCreateDirectoryExA`, `SHCreateDirectoryExW`, `SHGetDiskFreeSpaceExA`, `SHGetDiskFreeSpaceExW`, `SHGetFolderLocation`, `SHGetFolderPathA`, `SHGetFolderPathW`, `SHParseDisplayName`

**replaced** (6): `CommandLineToArgvW`, `DragQueryFileW`, `SHGetDiskFreeSpaceA`, `SHGetSpecialFolderLocation`, `SHGetSpecialFolderPathA`, `SHGetSpecialFolderPathW`

**stub** (2): `SHCreateShellItem`, `SHOpenFolderAndSelectItems`

**mslu** (11): `ExtractIconExW`, `ExtractIconW`, `FindExecutableW`, `SHBrowseForFolderW`, `Shell_NotifyIconW`, `ShellAboutW`, `ShellExecuteExW`, `ShellExecuteW`, `SHFileOperationW`, `SHGetFileInfoW`, `SHGetNewLinkInfoW`


## SHFOLDER.DLL

**new** (2): `SHGetFolderPathA`, `SHGetFolderPathW`


## SHLWAPI.DLL

**new** (2): `PathUnExpandEnvStringsA`, `PathUnExpandEnvStringsW`


## USER32.DLL

**new** (23): `AllowSetForegroundWindow`, `CreateWindowW`, `DefRawInputProc`, `DeregisterShellHookWindow`, `DisableProcessWindowsGhosting`, `GetAltTabInfoA`, `GetLastInputInfo`, `GetMouseMovePointsEx`, `GetRawInputBuffer`, `GetRawInputData`, `GetRawInputDeviceInfoA`, `GetRawInputDeviceInfoW`, `GetRawInputDeviceList`, `GetRegisteredRawInputDevices`, `GetWindowRgnBox`, `IsHungAppWindow`, `LockSetForegroundWindow`, `LockWorkStation`, `RealGetWindowClassA`, `RealGetWindowClassW`, `RegisterRawInputDevices`, `RegisterShellHookWindow`, `UpdateLayeredWindow`

**replaced** (83): `AppendMenuW`, `CallMsgFilterW`, `CallWindowProcA`, `CallWindowProcW`, `ChangeMenuW`, `CharLowerBuffW`, `CharLowerW`, `CharNextExW`, `CharNextW`, `CharPrevExW`, `CharPrevW`, `CharToOemBuffW`, `CharToOemW`, `CharUpperBuffW`, `CharUpperW`, `CopyAcceleratorTableW`, `CreateAcceleratorTableW`, `CreateDialogIndirectParamW`, `CreateDialogParamW`, `CreateMDIWindowW`, `CreateWindowExW`, `DefDlgProcW`, `DefFrameProcW`, `DefMDIChildProcW`, `DefWindowProcW`, `DialogBoxIndirectParamW`, `DialogBoxParamW`, `DispatchMessageW`, `DrawCaptionTempW`, `EnableWindow`, `GetAncestor`, `GetClassInfoExW`, `GetClassInfoW`, `GetClassLongW`, `GetDlgItemTextW`, `GetMessageA`, `GetMessageW`, `GetNextDlgTabItem`, `GetWindowLongA`, `GetWindowLongW`, `GetWindowTextLengthW`, `GetWindowTextW`, `InsertMenuW`, `IsCharAlphaNumericW`, `IsCharAlphaW`, `IsCharLowerW`, `IsCharUpperW`, `IsDialogMessageW`, `IsWindowUnicode`, `LoadMenuA`, `LoadMenuIndirectW`, `LoadMenuW`, `LoadStringW`, `MapVirtualKeyA`, `MapVirtualKeyExA`, `ModifyMenuW`, `OemToCharBuffW`, `OemToCharW`, `PeekMessageA`, `PeekMessageW`, `PostMessageW`, `PostThreadMessageW`, `RegisterClassExW`, `RegisterClassW`, `SendDlgItemMessageW`, `SendMessageA`, `SendMessageCallbackW`, `SendMessageTimeoutW`, `SendMessageW`, `SendNotifyMessageW`, `SetClassLongW`, `SetDlgItemTextW`, `SetParent`, `SetWindowLongA`, `SetWindowLongW`, `SetWindowsHookExW`, `SetWindowsHookW`, `SetWindowTextW`, `SystemParametersInfoA`, `ToUnicode`, `ToUnicodeEx`, `TranslateAcceleratorW`, `UnregisterClassW`

**stub** (2): `PrintWindow`, `SetLayeredWindowAttributes`

**mslu** (55): `BroadcastSystemMessageW`, `ChangeDisplaySettingsExW`, `ChangeDisplaySettingsW`, `DdeCreateStringHandleW`, `DdeInitializeW`, `DdeQueryStringW`, `DlgDirListComboBoxW`, `DlgDirListW`, `DlgDirSelectComboBoxExW`, `DlgDirSelectExW`, `DrawStateW`, `DrawTextExW`, `DrawTextW`, `EnumDisplayDevicesW`, `EnumDisplaySettingsExW`, `EnumDisplaySettingsW`, `EnumPropsExW`, `EnumPropsW`, `FindWindowExW`, `FindWindowW`, `GetAltTabInfoW`, `GetClassNameW`, `GetClipboardFormatNameW`, `GetKeyboardLayoutNameW`, `GetKeyNameTextW`, `GetMenuItemInfoW`, `GetMenuStringW`, `GetMonitorInfoW`, `GetPropW`, `GetTabbedTextExtentW`, `GrayStringW`, `InsertMenuItemW`, `LoadAcceleratorsW`, `LoadBitmapW`, `LoadCursorFromFileW`, `LoadCursorW`, `LoadIconW`, `LoadImageW`, `LoadKeyboardLayoutW`, `MapVirtualKeyExW`, `MapVirtualKeyW`, `MessageBoxIndirectW`, `RegisterClipboardFormatW`, `RegisterDeviceNotificationW`, `RegisterWindowMessageW`, `RemovePropW`, `SetMenuItemInfoW`, `SetPropW`, `SystemParametersInfoW`, `TabbedTextOutW`, `VkKeyScanExW`, `VkKeyScanW`, `WinHelpW`, `wsprintfW`, `wvsprintfW`


## USERENV.DLL

auxiliary/userenv

**new** (16): `CreateEnvironmentBlock`, `DestroyEnvironmentBlock`, `ExpandEnvironmentStringsForUserA`, `ExpandEnvironmentStringsForUserW`, `GetAllUsersProfileDirectoryA`, `GetAllUsersProfileDirectoryW`, `GetProfilesDirectoryA`, `GetProfilesDirectoryW`, `GetProfileType`, `GetUserProfileDirectoryA`, `GetUserProfileDirectoryW`, `LoadUserProfileA`, `LoadUserProfileW`, `RegisterGPNotification`, `UnloadUserProfile`, `UnregisterGPNotification`


## UXTHEME.DLL

auxiliary/uxtheme (no themes; functions report themes off)

**new** (48): `CloseThemeData`, `DrawThemeBackground`, `DrawThemeBackgroundEx`, `DrawThemeEdge`, `DrawThemeIcon`, `DrawThemeParentBackground`, `DrawThemeText`, `EnableThemeDialogTexture`, `EnableTheming`, `GetCurrentThemeName`, `GetThemeAppProperties`, `GetThemeBackgroundContentRect`, `GetThemeBackgroundExtent`, `GetThemeBackgroundRegion`, `GetThemeBool`, `GetThemeColor`, `GetThemeDocumentationProperty`, `GetThemeEnumValue`, `GetThemeFilename`, `GetThemeFont`, `GetThemeInt`, `GetThemeIntList`, `GetThemeMargins`, `GetThemeMetric`, `GetThemePartSize`, `GetThemePosition`, `GetThemePropertyOrigin`, `GetThemeRect`, `GetThemeString`, `GetThemeSysBool`, `GetThemeSysColor`, `GetThemeSysColorBrush`, `GetThemeSysFont`, `GetThemeSysInt`, `GetThemeSysSize`, `GetThemeSysString`, `GetThemeTextExtent`, `GetThemeTextMetrics`, `GetWindowTheme`, `HitTestThemeBackground`, `IsAppThemed`, `IsThemeActive`, `IsThemeBackgroundPartiallyTransparent`, `IsThemeDialogTextureEnabled`, `IsThemePartDefined`, `OpenThemeData`, `SetThemeAppProperties`, `SetWindowTheme`


## VERSION.DLL

**replaced** (6): `GetFileVersionInfoSizeW`, `GetFileVersionInfoW`, `VerFindFileW`, `VerInstallFileW`, `VerLanguageNameW`, `VerQueryValueW`


## WINHTTP.DLL

net/winhttp: synchronous WinHTTP with TLS 1.2/1.3 (kextls)

**new** (19): `WinHttpAddRequestHeaders`, `WinHttpCheckPlatform`, `WinHttpCloseHandle`, `WinHttpConnect`, `WinHttpCrackUrl`, `WinHttpGetDefaultProxyConfiguration`, `WinHttpGetIEProxyConfigForCurrentUser`, `WinHttpOpen`, `WinHttpOpenRequest`, `WinHttpQueryDataAvailable`, `WinHttpQueryHeaders`, `WinHttpQueryOption`, `WinHttpReadData`, `WinHttpReceiveResponse`, `WinHttpSendRequest`, `WinHttpSetOption`, `WinHttpSetStatusCallback`, `WinHttpSetTimeouts`, `WinHttpWriteData`


## WINMM.DLL

**replaced** (2): `waveInGetDevCapsW`, `waveOutGetDevCapsW`


## WINSPOOL.DRV

**new** (2): `GetDefaultPrinterA`, `GetDefaultPrinterW`

**replaced** (1): `EnumPrintersW`

**stub** (4): `GetPrinterDataExA`, `GetPrinterDataExW`, `SetPrinterDataExA`, `SetPrinterDataExW`

**mslu** (24): `AddJobW`, `AddMonitorW`, `AddPortW`, `AddPrinterDriverW`, `AddPrinterW`, `AddPrintProcessorW`, `AddPrintProvidorW`, `AdvancedDocumentPropertiesW`, `ConfigurePortW`, `DeleteMonitorW`, `DeletePortW`, `DeletePrinterDriverW`, `DeletePrintProcessorW`, `DeletePrintProvidorW`, `DeviceCapabilitiesW`, `DocumentPropertiesW`, `GetPrinterDriverDirectoryW`, `GetPrintProcessorDirectoryW`, `OpenPrinterW`, `ResetPrinterW`, `SetJobW`, `SetPrinterDataW`, `SetPrinterW`, `StartDocPrinterW`


## WS2_32.DLL

**new** (9): `freeaddrinfo`, `getaddrinfo`, `getnameinfo`, `inet_ntop`, `inet_pton`, `InetNtopW`, `InetPtonW`, `WSAPoll`, `WSASendMsg`

**replaced** (1): `select`


## WTSAPI32.DLL

auxiliary/wtsapi32

**new** (20): `WTSCloseServer`, `WTSDisconnectSession`, `WTSEnumerateProcessesA`, `WTSEnumerateProcessesW`, `WTSEnumerateServersA`, `WTSEnumerateServersW`, `WTSEnumerateSessionsA`, `WTSEnumerateSessionsW`, `WTSFreeMemory`, `WTSOpenServerA`, `WTSOpenServerW`, `WTSQuerySessionInformationA`, `WTSQuerySessionInformationW`, `WTSQueryUserConfigA`, `WTSQueryUserConfigW`, `WTSQueryUserToken`, `WTSRegisterSessionNotification`, `WTSTerminateProcess`, `WTSUnRegisterSessionNotification`, `WTSWaitSystemEvent`

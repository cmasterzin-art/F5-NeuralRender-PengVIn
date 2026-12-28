// Second half of the Win32 vocabulary: files, processes and hooking, none of which exists in this build. Every call
// reports failure, so F5's Windows-only helpers (kernel compiler worker, custom DLL providers, hooks) stay off.
#pragma once
using PHANDLE = HANDLE*;
#define NTAPI
#define MIDL_INTERFACE(x) struct
#define MEM_COMMIT 0x1000
#define PAGE_GUARD 0x100
#define PAGE_READWRITE 4
#define PAGE_WRITECOPY 8
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_EXECUTE_WRITECOPY 0x80
#define LOAD_LIBRARY_AS_DATAFILE 2
#define LOAD_LIBRARY_AS_IMAGE_RESOURCE 0x20
#define LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE 0x40
#define DONT_RESOLVE_DLL_REFERENCES 1
#define ERROR_DLL_INIT_FAILED 1114
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_NOT_SUPPORTED 50
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 2
#define TIMER_ALL_ACCESS 0x1F0003
#define STARTF_USESTDHANDLES 0x100
#define PROC_THREAD_ATTRIBUTE_HANDLE_LIST 0x20002
#define JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE 0x2000
#define CREATE_NO_WINDOW 0x08000000
#define IDLE_PRIORITY_CLASS 0x40
#define CREATE_SUSPENDED 4
#define EXTENDED_STARTUPINFO_PRESENT 0x80000
struct STARTUPINFOEXW { STARTUPINFOW StartupInfo; LPPROC_THREAD_ATTRIBUTE_LIST lpAttributeList; };
struct JOBOBJECT_BASIC_LIMIT_INFORMATION { DWORD LimitFlags; };
struct JOBOBJECT_EXTENDED_LIMIT_INFORMATION { JOBOBJECT_BASIC_LIMIT_INFORMATION BasicLimitInformation; };
enum { JobObjectExtendedLimitInformation = 9, GetFileExInfoStandard = 0 };
enum KMTQUERYADAPTERINFOTYPE : int { KMTQAITYPE_NONE };
#define F5_FAIL(ret, name, value) template <class... A> inline ret name(A&&...) { f5LastError = ERROR_NOT_SUPPORTED; return value; }



F5_FAIL(BOOL, InitializeProcThreadAttributeList, FALSE) F5_FAIL(BOOL, UpdateProcThreadAttribute, FALSE) F5_FAIL(BOOL, DeleteProcThreadAttributeList, FALSE)
F5_FAIL(HANDLE, CreateJobObjectW, nullptr) F5_FAIL(BOOL, SetInformationJobObject, FALSE) F5_FAIL(BOOL, AssignProcessToJobObject, FALSE) F5_FAIL(BOOL, CreateProcessW, FALSE)
F5_FAIL(DWORD, ResumeThread, 0) F5_FAIL(BOOL, TerminateProcess, FALSE) F5_FAIL(BOOL, GetExitCodeProcess, FALSE)
F5_FAIL(SIZE_T, VirtualQuery, 0) 
F5_FAIL(DWORD, GetModuleFileNameW, 0) F5_FAIL(DWORD, GetSystemDirectoryW, 0) F5_FAIL(DWORD, GetWindowsDirectoryW, 0) F5_FAIL(DWORD, GetEnvironmentVariableW, 0)
F5_FAIL(LONG, DetourTransactionBegin, 1) F5_FAIL(LONG, DetourUpdateThread, 1) F5_FAIL(LONG, DetourAttach, 1) F5_FAIL(LONG, DetourDetach, 1) F5_FAIL(LONG, DetourTransactionCommit, 1) F5_FAIL(LONG, DetourTransactionAbort, 1)
#undef F5_FAIL
inline void GetSystemTimeAsFileTime(FILETIME* f) { timespec t; clock_gettime(CLOCK_REALTIME, &t); const uint64_t v = (t.tv_sec + 11644473600ull) * 10000000ull + t.tv_nsec / 100; *f = { (DWORD) v, (DWORD) (v >> 32) }; }
inline VOID RtlInitUnicodeString(PUNICODE_STRING u, PCWSTR s) { u->Buffer = (PWSTR) s; u->Length = u->MaximumLength = (USHORT) (s ? wcslen(s) * sizeof(wchar_t) : 0); }
inline ULONG RtlNtStatusToDosError(NTSTATUS) { return ERROR_NOT_SUPPORTED; }
// std::filesystem paths are narrow here.
inline int _wcsicmp(const char* a, const wchar_t* b) { for (; *a && *b; ++a, ++b) if (towlower((unsigned char) *a) != towlower(*b)) return 1; return *a || *b; }

#ifndef OPTIONAL
#define OPTIONAL
#endif
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 2
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS 4
#define MB_ERR_INVALID_CHARS 8
#define MAKEINTRESOURCEA(i) ((LPCSTR) (uintptr_t) (WORD) (i))
#define MAKEINTRESOURCEW(i) ((LPCWSTR) (uintptr_t) (WORD) (i))
inline void* DetourFindFunction(const char*, const char*) { return nullptr; }
// The .rc file's RCDATA entries, linked in by linux/resources.cpp.
struct F5Resource { const char* name; int id; const unsigned char* data; size_t size; };
const F5Resource* F5FindResource(const char* name);
inline HRSRC FindResourceA(HMODULE, LPCSTR name, LPCSTR) { return (HRSRC) F5FindResource(name); }
inline HRSRC FindResourceW(HMODULE, LPCWSTR name, LPCWSTR) { return (uintptr_t) name < 65536 ? (HRSRC) F5FindResource((LPCSTR) name) : nullptr; }
inline HGLOBAL LoadResource(HMODULE, HRSRC r) { return (HGLOBAL) r; }
inline LPVOID LockResource(HGLOBAL r) { return r ? (LPVOID) ((const F5Resource*) r)->data : nullptr; }
inline DWORD SizeofResource(HMODULE, HRSRC r) { return r ? (DWORD) ((const F5Resource*) r)->size : 0; }
#define DECLSPEC_UUID(x)
#define GET_MODULE_HANDLE_EX_FLAG_PIN 1
#define MAPVK_VK_TO_VSC 0
#define VK_NUMLOCK 0x90
#define VK_DIVIDE 0x6F
#define VK_RCONTROL 0xA3
#define VK_RMENU 0xA5
#define SW_SHOWNORMAL 1
#define CopyMemory memcpy
inline UINT GetWindowsDirectoryA(LPSTR, UINT) { return 0; }
inline BOOL IsWindow(HWND h) { return h != nullptr; }
inline DWORD GetWindowThreadProcessId(HWND, DWORD* pid) { if (pid) *pid = (DWORD) getpid(); return 1; }
// Keys are named from their virtual key code, which stands in for the scan code here.
inline UINT MapVirtualKeyW(UINT vk, UINT) { return vk; }
int GetKeyNameTextW(LONG lParam, LPWSTR out, int size);
// "Open folder" and "open page": handed to the desktop.
HINSTANCE ShellExecuteW(HWND, LPCWSTR, LPCWSTR target, LPCWSTR, LPCWSTR, int);

// Real ones, linux/platform.cpp
HANDLE CreateFileW(LPCWSTR, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
BOOL ReadFile(HANDLE, void*, DWORD, DWORD*, void*); BOOL WriteFile(HANDLE, const void*, DWORD, DWORD*, void*); BOOL GetFileSizeEx(HANDLE, LARGE_INTEGER*);
DWORD GetFileAttributesA(LPCSTR); DWORD GetFileAttributesW(LPCWSTR); BOOL GetFileAttributesExW(LPCWSTR, int, void*);
BOOL DeleteFileW(LPCWSTR); BOOL CreateDirectoryW(LPCWSTR, void*); BOOL MoveFileExW(LPCWSTR, LPCWSTR, DWORD);
HANDLE FindFirstFileW(LPCWSTR, WIN32_FIND_DATAW*); BOOL FindNextFileW(HANDLE, WIN32_FIND_DATAW*); BOOL FindClose(HANDLE); BOOL CloseHandle(HANDLE);
HANDLE CreateEventW(void*, BOOL, BOOL, LPCWSTR); BOOL SetEvent(HANDLE); BOOL ResetEvent(HANDLE);
HANDLE CreateWaitableTimerExW(void*, LPCWSTR, DWORD, DWORD); BOOL SetWaitableTimerEx(HANDLE, const LARGE_INTEGER*, LONG, void*, void*, void*, ULONG);
DWORD WaitForMultipleObjects(DWORD, const HANDLE*, BOOL, DWORD); DWORD WaitForSingleObject(HANDLE, DWORD); BOOL GetSystemTimes(FILETIME*, FILETIME*, FILETIME*);
#define YieldProcessor() __builtin_ia32_pause()
#define CSTR_EQUAL 2
#define CREATE_NEW 1
#define OPEN_ALWAYS 4
#define ERROR_ALREADY_EXISTS 183
#define ERROR_ACCESS_DENIED 5
#define WAIT_FAILED 0xFFFFFFFFu
#define FILE_MAP_READ 4
#define ERROR_NO_MORE_FILES 18
inline int CompareStringOrdinal(const wchar_t* a, int n, const wchar_t* b, int m, BOOL fold) { if (n != m) return 1; for (int i = 0; i < n; ++i) if (fold ? towlower(a[i]) != towlower(b[i]) : a[i] != b[i]) return 1; return CSTR_EQUAL; }
inline int CompareStringOrdinal(const char* a, int n, const char* b, int m, BOOL fold) { return n == m && (fold ? strncasecmp(a, b, n) : strncmp(a, b, n)) == 0 ? CSTR_EQUAL : 1; }
inline BOOL UnmapViewOfFile(const void*) { return FALSE; }
template <size_t N, class... A> int swprintf_s(wchar_t (&b)[N], const wchar_t* f, A... a) { return swprintf(b, N, f, a...); }
inline HANDLE OpenFileMappingA(DWORD, BOOL, LPCSTR) { return nullptr; }
inline LPVOID MapViewOfFile(HANDLE, DWORD, DWORD, DWORD, SIZE_T) { return nullptr; }
template <size_t N, class... A> int sprintf_s(wchar_t (&b)[N], const wchar_t* f, A... a) { return swprintf(b, N, f, a...); }
inline int fopen_s(FILE** f, const char* p, const char* m) { *f = fopen(p, m); return *f ? 0 : errno; }
inline int _wfopen_s(FILE** f, const char* p, const wchar_t* m) { *f = fopen(p, std::string(m, m + wcslen(m)).c_str()); return *f ? 0 : errno; }
#define D3DCOMPILE_OPTIMIZATION_LEVEL3 0x8000
using PLUID = LUID*;
#define EXCEPTION_EXECUTE_HANDLER 1
#define E_POINTER ((HRESULT) 0x80004003)
#define HRESULT_FROM_WIN32(x) ((HRESULT) (0x80070000 | ((x) & 0xFFFF)))
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
#define CreateEvent CreateEventW
inline USHORT RtlCaptureStackBackTrace(ULONG, ULONG, void**, ULONG*) { return 0; }
inline HRESULT IIDFromString(const wchar_t*, IID*) { return E_NOTIMPL; }
inline BOOL SetEnvironmentVariableW(LPCWSTR, LPCWSTR) { return FALSE; }

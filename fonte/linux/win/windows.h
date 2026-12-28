// SPDX-License-Identifier: GPL-3.0-only
// The part of the Win32 vocabulary the F5 sources use, on Linux. Written for this port: types, constants and
// thin POSIX equivalents. What has no equivalent reports "not there" (null module, FALSE) so F5 takes its own
// not-available path.
#pragma once
#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <dlfcn.h>
#include <string>
#include <strings.h>
#include <sys/syscall.h>
#include <unistd.h>

using BYTE = uint8_t; using UCHAR = uint8_t; using WORD = uint16_t; using USHORT = uint16_t; using SHORT = int16_t;
using DWORD = uint32_t; using UINT = uint32_t; using ULONG = uint32_t; using LONG = int32_t; using INT = int32_t;
using BOOL = int32_t; using BOOLEAN = uint8_t; using FLOAT = float; using CHAR = char; using WCHAR = wchar_t;
using UINT8 = uint8_t; using UINT16 = uint16_t; using UINT32 = uint32_t; using INT8 = int8_t; using INT16 = int16_t;
using INT32 = int32_t; using UINT64 = uint64_t; using INT64 = int64_t; using ULONG64 = uint64_t; using DWORD64 = uint64_t;
using ULONGLONG = unsigned long long; using LONGLONG = long long; using DWORDLONG = unsigned long long;
using SIZE_T = size_t; using ULONG_PTR = uintptr_t; using LONG_PTR = intptr_t; using DWORD_PTR = uintptr_t;
using UINT_PTR = uintptr_t; using INT_PTR = intptr_t; using HRESULT = long; using LSTATUS = int32_t;
using WPARAM = UINT_PTR; using LPARAM = LONG_PTR; using LRESULT = LONG_PTR; using ATOM = WORD; using COLORREF = DWORD;
using PVOID = void*; using LPVOID = void*; using LPCVOID = const void*; using LPSTR = char*; using PSTR = char*;
using LPCSTR = const char*; using PCSTR = const char*; using LPWSTR = wchar_t*; using PWSTR = wchar_t*;
using LPCWSTR = const wchar_t*; using PCWSTR = const wchar_t*; using LPDWORD = DWORD*; using PDWORD = DWORD*;
using LPBOOL = BOOL*; using PULONG = ULONG*; using PUINT = UINT*; using NTSTATUS = int32_t; using LCID = DWORD;
#ifndef VOID
#define VOID void
#endif
#define CONST const
#define DECLARE_HANDLE(n) struct n##__ { int unused; }; using n = n##__*
using HANDLE = void*; using HGLOBAL = void*; using HGDIOBJ = void*; using HKEY = void*; using HRAWINPUT = void*;
DECLARE_HANDLE(HINSTANCE); using HMODULE = HINSTANCE; DECLARE_HANDLE(HWND); DECLARE_HANDLE(HDC); DECLARE_HANDLE(HICON);
DECLARE_HANDLE(HBRUSH); DECLARE_HANDLE(HMENU); DECLARE_HANDLE(HMONITOR); DECLARE_HANDLE(HHOOK); DECLARE_HANDLE(HRSRC);
DECLARE_HANDLE(HKL); DECLARE_HANDLE(HBITMAP); DECLARE_HANDLE(HRGN); using HCURSOR = HICON;
using FARPROC = void* ; using PROC = void*;
#define TRUE 1
#define FALSE 0
#define MAX_PATH 4096
#define INFINITE 0xFFFFFFFFu
#define INVALID_HANDLE_VALUE ((HANDLE) (intptr_t) -1)
#define WINAPI
#define APIENTRY
#define CALLBACK
#define STDMETHODCALLTYPE
#define STDAPICALLTYPE
#define __stdcall
#define __cdecl
#define __fastcall
#define __forceinline inline __attribute__((always_inline))


#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _Inout_opt_
#define UNREFERENCED_PARAMETER(x) (void) (x)
#define S_OK ((HRESULT) 0)
#define S_FALSE ((HRESULT) 1)
#define E_FAIL ((HRESULT) (int32_t) 0x80004005)
#define E_NOTIMPL ((HRESULT) (int32_t) 0x80004001)
#define E_NOINTERFACE ((HRESULT) (int32_t) 0x80004002)
#define E_INVALIDARG ((HRESULT) (int32_t) 0x80070057)
#define SUCCEEDED(hr) ((int32_t) (hr) >= 0)
#define FAILED(hr) ((int32_t) (hr) < 0)
#define ERROR_SUCCESS 0
#define LOWORD(l) ((WORD) ((DWORD_PTR) (l) & 0xffff))
#define HIWORD(l) ((WORD) (((DWORD_PTR) (l) >> 16) & 0xffff))
#define CP_UTF8 65001
#define CP_ACP 0

struct _GUID { uint32_t Data1; uint16_t Data2, Data3; uint8_t Data4[8]; bool operator==(const _GUID&) const = default; }; using GUID = _GUID;
using IID = GUID; using CLSID = GUID; using LUID_LOW = DWORD;
#define REFIID const IID&
#define REFGUID const GUID&
#define REFCLSID const CLSID&
struct LUID { DWORD LowPart; LONG HighPart; };
union LARGE_INTEGER { struct { DWORD LowPart; LONG HighPart; }; struct { DWORD LowPart; LONG HighPart; } u; LONGLONG QuadPart; };
union ULARGE_INTEGER { struct { DWORD LowPart, HighPart; }; ULONGLONG QuadPart; };
struct POINT { LONG x, y; }; struct RECT { LONG left, top, right, bottom; }; struct SIZE { LONG cx, cy; };
struct FILETIME { DWORD dwLowDateTime, dwHighDateTime; };
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
struct SECURITY_ATTRIBUTES { DWORD nLength; LPVOID lpSecurityDescriptor; BOOL bInheritHandle; };
struct MSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; };
struct RTL_OSVERSIONINFOW { ULONG dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; WCHAR szCSDVersion[128]; };
struct IUnknown { virtual HRESULT QueryInterface(REFIID, void**) = 0; virtual ULONG AddRef() = 0; virtual ULONG Release() = 0; };

inline thread_local DWORD f5LastError = 0;
inline DWORD GetLastError() { return f5LastError; }
inline void SetLastError(DWORD e) { f5LastError = e; }
inline DWORD GetCurrentThreadId() { return (DWORD) syscall(SYS_gettid); }
inline DWORD GetCurrentProcessId() { return (DWORD) getpid(); }
inline HANDLE GetCurrentProcess() { return (HANDLE) (intptr_t) -1; }
inline void Sleep(DWORD ms) { usleep(ms * 1000u); }
inline ULONGLONG GetTickCount64() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
inline DWORD GetTickCount() { return (DWORD) GetTickCount64(); }
inline BOOL QueryPerformanceCounter(LARGE_INTEGER* v) { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); v->QuadPart = t.tv_sec * 1000000000ll + t.tv_nsec; return TRUE; }
inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* v) { v->QuadPart = 1000000000ll; return TRUE; }
// No Windows module is ever loaded in this process.
inline HMODULE GetModuleHandleW(LPCWSTR) { return nullptr; }
inline HMODULE GetModuleHandleA(LPCSTR) { return nullptr; }
inline HMODULE LoadLibraryW(LPCWSTR) { return nullptr; }
inline HMODULE LoadLibraryA(LPCSTR) { return nullptr; }
inline HMODULE LoadLibraryExW(LPCWSTR, HANDLE, DWORD) { return nullptr; }
inline BOOL FreeLibrary(HMODULE) { return FALSE; }
inline FARPROC GetProcAddress(HMODULE, LPCSTR) { return nullptr; }
#define GetModuleHandle GetModuleHandleW
#define LoadLibrary LoadLibraryW
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _strnicmp(const char* a, const char* b, size_t n) { return strncasecmp(a, b, n); }
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
inline int _wcsnicmp(const wchar_t* a, const wchar_t* b, size_t n) { return wcsncasecmp(a, b, n); }
inline int lstrcmpiA(const char* a, const char* b) { return strcasecmp(a, b); }
inline int lstrcmpiW(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
template <size_t N, class... A> int sprintf_s(char (&b)[N], const char* f, A... a) { return snprintf(b, N, f, a...); }
template <class... A> int sprintf_s(char* b, size_t n, const char* f, A... a) { return snprintf(b, n, f, a...); }
inline int strcpy_s(char* d, size_t n, const char* s) { snprintf(d, n, "%s", s); return 0; }
template <size_t N> int strcpy_s(char (&d)[N], const char* s) { return strcpy_s(d, N, s); }
inline int localtime_s(tm* out, const time_t* t) { return localtime_r(t, out) ? 0 : 1; }
#define _TRUNCATE ((size_t) -1)

// UTF-8 to and from 32-bit wchar_t, with the Win32 length rules F5 relies on.
inline int MultiByteToWideChar(UINT, DWORD, const char* s, int n, wchar_t* out, int room)
{
    const bool ends = n < 0; size_t len = ends ? strlen(s) + 1 : (size_t) n; int made = 0;
    for (size_t i = 0; i < len;)
    {
        const unsigned char c = (unsigned char) s[i]; uint32_t v = 0xFFFD; size_t take = 1;
        const size_t want = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
        if (want == 1) v = c;
        else if (want && i + want <= len)
        {
            uint32_t acc = c & (0xFF >> (want + 1)); bool ok = true;
            for (size_t k = 1; k < want; ++k) { const unsigned char d = (unsigned char) s[i + k]; ok &= (d >> 6) == 2; acc = acc << 6 | (d & 63); }
            if (ok) { v = acc; take = want; }
        }
        if (out) { if (made >= room) return 0; out[made] = (wchar_t) v; }
        ++made; i += take;
    }
    return made;
}
inline int WideCharToMultiByte(UINT, DWORD, const wchar_t* s, int n, char* out, int room, const char*, BOOL*)
{
    size_t len = n < 0 ? wcslen(s) + 1 : (size_t) n; int made = 0;
    for (size_t i = 0; i < len; ++i)
    {
        const uint32_t c = (uint32_t) s[i]; char b[4]; int k;
        if (c < 0x80) { b[0] = (char) c; k = 1; }
        else if (c < 0x800) { b[0] = (char) (0xC0 | c >> 6); b[1] = (char) (0x80 | (c & 63)); k = 2; }
        else if (c < 0x10000) { b[0] = (char) (0xE0 | c >> 12); b[1] = (char) (0x80 | (c >> 6 & 63)); b[2] = (char) (0x80 | (c & 63)); k = 3; }
        else { b[0] = (char) (0xF0 | c >> 18); b[1] = (char) (0x80 | (c >> 12 & 63)); b[2] = (char) (0x80 | (c >> 6 & 63)); b[3] = (char) (0x80 | (c & 63)); k = 4; }
        if (out) { if (made + k > room) return 0; memcpy(out + made, b, k); }
        made += k;
    }
    return made;
}

// PE layout, only so the export-table reader compiles; it is never given a module here.
#define IMAGE_DOS_SIGNATURE 0x5A4D
#define IMAGE_NT_SIGNATURE 0x00004550
#define IMAGE_NT_OPTIONAL_HDR64_MAGIC 0x20b
#define IMAGE_DIRECTORY_ENTRY_EXPORT 0
struct IMAGE_DOS_HEADER { WORD e_magic; WORD pad[29]; LONG e_lfanew; };
struct IMAGE_DATA_DIRECTORY { DWORD VirtualAddress, Size; };
struct IMAGE_FILE_HEADER { WORD Machine, NumberOfSections; DWORD TimeDateStamp, PointerToSymbolTable, NumberOfSymbols; WORD SizeOfOptionalHeader, Characteristics; };
struct IMAGE_OPTIONAL_HEADER64 { WORD Magic; BYTE pad[110]; IMAGE_DATA_DIRECTORY DataDirectory[16]; };
struct IMAGE_NT_HEADERS64 { DWORD Signature; IMAGE_FILE_HEADER FileHeader; IMAGE_OPTIONAL_HEADER64 OptionalHeader; };
struct IMAGE_EXPORT_DIRECTORY { DWORD Characteristics, TimeDateStamp; WORD MajorVersion, MinorVersion; DWORD Name, Base, NumberOfFunctions, NumberOfNames, AddressOfFunctions, AddressOfNames, AddressOfNameOrdinals; };

using PBYTE = BYTE*; using LPSECURITY_ATTRIBUTES = SECURITY_ATTRIBUTES*; using LPTOP_LEVEL_EXCEPTION_FILTER = void*; using LPPROC_THREAD_ATTRIBUTE_LIST = void*;
struct UNICODE_STRING { USHORT Length, MaximumLength; PWSTR Buffer; }; using PUNICODE_STRING = UNICODE_STRING*; using PCUNICODE_STRING = const UNICODE_STRING*;
using PRTL_OSVERSIONINFOW = RTL_OSVERSIONINFOW*; using OSVERSIONINFOW = RTL_OSVERSIONINFOW;
struct PROCESS_INFORMATION { HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId; }; using LPPROCESS_INFORMATION = PROCESS_INFORMATION*;
struct STARTUPINFOW { DWORD cb; DWORD dwFlags; HANDLE hStdInput, hStdOutput, hStdError; WORD wShowWindow; }; using STARTUPINFOA = STARTUPINFOW; using LPSTARTUPINFOW = STARTUPINFOW*; using LPSTARTUPINFOA = STARTUPINFOA*;
struct WIN32_FIND_DATAW { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow; WCHAR cFileName[260]; };
struct WIN32_FILE_ATTRIBUTE_DATA { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow; };
struct MEMORY_BASIC_INFORMATION { PVOID BaseAddress, AllocationBase; DWORD AllocationProtect; SIZE_T RegionSize; DWORD State, Protect, Type; };
using IMAGE_NT_HEADERS = IMAGE_NT_HEADERS64;
#define NO_ERROR 0
#define NT_SUCCESS(s) ((NTSTATUS) (s) >= 0)
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 258
#define GENERIC_READ 0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SHARE_DELETE 4
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define FILE_ATTRIBUTE_NORMAL 128
#define FILE_ATTRIBUTE_DIRECTORY 16
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define MOVEFILE_REPLACE_EXISTING 1
#define LOAD_WITH_ALTERED_SEARCH_PATH 8
#define LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR 0x100
#define LOAD_LIBRARY_SEARCH_APPLICATION_DIR 0x200
#define LOAD_LIBRARY_SEARCH_USER_DIRS 0x400
#define LOAD_LIBRARY_SEARCH_SYSTEM32 0x800
#define LOAD_LIBRARY_SEARCH_DEFAULT_DIRS 0x1000
#define VK_LBUTTON 1
#define VK_RBUTTON 2
#define VK_MBUTTON 4
#define VK_BACK 8
#define VK_TAB 9
#define VK_RETURN 13
#define VK_SHIFT 16
#define VK_CONTROL 17
#define VK_MENU 18
#define VK_ESCAPE 27
#define VK_SPACE 32
#define VK_PRIOR 33
#define VK_NEXT 34
#define VK_END 35
#define VK_HOME 36
#define VK_LEFT 37
#define VK_UP 38
#define VK_RIGHT 39
#define VK_DOWN 40
#define VK_INSERT 45
#define VK_DELETE 46
inline HANDLE GetCurrentThread() { return (HANDLE) (intptr_t) -2; }
inline HMODULE LoadLibraryExA(LPCSTR, HANDLE, DWORD) { return nullptr; }
inline BOOL GetModuleHandleExW(DWORD, LPCWSTR, HMODULE* m) { if (m) *m = nullptr; return FALSE; }
inline BOOL GetModuleHandleExA(DWORD, LPCSTR, HMODULE* m) { if (m) *m = nullptr; return FALSE; }
#define sscanf_s sscanf
#include "win_more.h"
#include <utility>

// The Win32 services the original F5 code really uses, on POSIX: files, events, timers, key names, "open folder".
#include "pch.h"
#include <chrono>
#include <condition_variable>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
namespace
{
enum class Kind { File, Event, Timer, Find };
struct Object { Kind kind; int fd = -1; bool manual = false, set = false; std::chrono::steady_clock::time_point due {}; DIR* dir = nullptr; std::string folder, pattern; };
std::mutex gLock; std::condition_variable gWake;
std::string Narrow(const wchar_t* w) { return w ? std::filesystem::path(w).string() : std::string(); }
Object* Of(HANDLE h, Kind k) { auto* o = (Object*) h; return h && h != INVALID_HANDLE_VALUE && o->kind == k ? o : nullptr; }
BOOL Errno(BOOL ok) { f5LastError = ok ? 0 : errno == ENOENT ? ERROR_FILE_NOT_FOUND : errno == EEXIST ? ERROR_ALREADY_EXISTS : ERROR_ACCESS_DENIED; return ok; }
bool Ready(Object* o, std::chrono::steady_clock::time_point now)
{
    if (o->kind == Kind::Timer ? !(o->set && now >= o->due) : !o->set) return false;
    if (!o->manual) o->set = false;
    return true;
}
void Fill(WIN32_FIND_DATAW* d, const std::string& full, const std::string& name)
{
    struct stat s {}; stat(full.c_str(), &s); *d = {};
    d->dwFileAttributes = S_ISDIR(s.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    d->nFileSizeLow = (DWORD) s.st_size; d->nFileSizeHigh = (DWORD) (s.st_size >> 32);
    const uint64_t t = (s.st_mtim.tv_sec + 11644473600ull) * 10000000ull + s.st_mtim.tv_nsec / 100;
    d->ftLastWriteTime = { (DWORD) t, (DWORD) (t >> 32) };
    wcsncpy(d->cFileName, std::filesystem::path(name).wstring().c_str(), MAX_PATH - 1);
}
bool Matches(const std::string& p, const std::string& n) { const auto star = p.find('*'); if (star == std::string::npos) return p == n; const auto a = p.substr(0, star), b = p.substr(star + 1); return b == ".*" || (n.size() >= a.size() + b.size() && n.starts_with(a) && n.ends_with(b)); }
}
HANDLE CreateFileW(LPCWSTR name, DWORD access, DWORD, void*, DWORD how, DWORD, HANDLE)
{
    const bool write = access & GENERIC_WRITE; int f = write ? (access & GENERIC_READ ? O_RDWR : O_WRONLY) : O_RDONLY;
    if (how == CREATE_ALWAYS) f |= O_CREAT | O_TRUNC; else if (how == CREATE_NEW) f |= O_CREAT | O_EXCL; else if (how == OPEN_ALWAYS) f |= O_CREAT;
    const int fd = open(Narrow(name).c_str(), f | O_CLOEXEC, 0644); Errno(fd >= 0);
    return fd < 0 ? INVALID_HANDLE_VALUE : (HANDLE) new Object { Kind::File, fd };
}
BOOL ReadFile(HANDLE h, void* to, DWORD n, DWORD* got, void*) { auto* o = Of(h, Kind::File); const ssize_t r = o ? read(o->fd, to, n) : -1; if (got) *got = r > 0 ? (DWORD) r : 0; return Errno(r >= 0); }
BOOL WriteFile(HANDLE h, const void* from, DWORD n, DWORD* got, void*) { auto* o = Of(h, Kind::File); const ssize_t r = o ? write(o->fd, from, n) : -1; if (got) *got = r > 0 ? (DWORD) r : 0; return Errno(r == (ssize_t) n); }
BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* s) { auto* o = Of(h, Kind::File); struct stat st {}; if (!o || fstat(o->fd, &st)) return FALSE; s->QuadPart = st.st_size; return TRUE; }
DWORD GetFileAttributesA(LPCSTR p) { struct stat s; if (!Errno(p && stat(p, &s) == 0)) return INVALID_FILE_ATTRIBUTES; return S_ISDIR(s.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL; }
DWORD GetFileAttributesW(LPCWSTR p) { return GetFileAttributesA(Narrow(p).c_str()); }
BOOL GetFileAttributesExW(LPCWSTR p, int, void* out)
{
    WIN32_FIND_DATAW d; const auto n = Narrow(p); if (GetFileAttributesA(n.c_str()) == INVALID_FILE_ATTRIBUTES) return FALSE;
    Fill(&d, n, {}); auto* a = (WIN32_FILE_ATTRIBUTE_DATA*) out; *a = {}; a->dwFileAttributes = d.dwFileAttributes; a->nFileSizeLow = d.nFileSizeLow; a->nFileSizeHigh = d.nFileSizeHigh; a->ftLastWriteTime = d.ftLastWriteTime; return TRUE;
}
BOOL DeleteFileW(LPCWSTR p) { return Errno(unlink(Narrow(p).c_str()) == 0); }
BOOL CreateDirectoryW(LPCWSTR p, void*) { return Errno(mkdir(Narrow(p).c_str(), 0755) == 0); }
BOOL MoveFileExW(LPCWSTR a, LPCWSTR b, DWORD) { return Errno(rename(Narrow(a).c_str(), Narrow(b).c_str()) == 0); }
BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* d)
{
    auto* o = Of(h, Kind::Find); if (!o) return FALSE;
    while (auto* e = readdir(o->dir)) if (Matches(o->pattern, e->d_name)) { Fill(d, o->folder + "/" + e->d_name, e->d_name); return TRUE; }
    f5LastError = ERROR_NO_MORE_FILES; return FALSE;
}
HANDLE FindFirstFileW(LPCWSTR p, WIN32_FIND_DATAW* d)
{
    const std::filesystem::path path(Narrow(p)); DIR* dir = opendir(path.parent_path().c_str()); if (!Errno(dir != nullptr)) return INVALID_HANDLE_VALUE;
    auto* o = new Object { Kind::Find }; o->dir = dir; o->folder = path.parent_path(); o->pattern = path.filename();
    if (FindNextFileW(o, d)) return o; closedir(dir); delete o; return INVALID_HANDLE_VALUE;
}
BOOL FindClose(HANDLE h) { return CloseHandle(h); }
BOOL CloseHandle(HANDLE h)
{
    if (!h || h == INVALID_HANDLE_VALUE) return FALSE;
    auto* o = (Object*) h; if (o->fd >= 0) close(o->fd); if (o->dir) closedir(o->dir); delete o; return TRUE;
}
HANDLE CreateEventW(void*, BOOL manual, BOOL set, LPCWSTR) { auto* o = new Object { Kind::Event }; o->manual = manual; o->set = set; return o; }
BOOL SetEvent(HANDLE h) { std::lock_guard g(gLock); auto* o = Of(h, Kind::Event); if (!o) return FALSE; o->set = true; gWake.notify_all(); return TRUE; }
BOOL ResetEvent(HANDLE h) { std::lock_guard g(gLock); auto* o = Of(h, Kind::Event); if (!o) return FALSE; o->set = false; return TRUE; }
HANDLE CreateWaitableTimerExW(void*, LPCWSTR, DWORD, DWORD) { return new Object { Kind::Timer }; }
BOOL SetWaitableTimerEx(HANDLE h, const LARGE_INTEGER* due, LONG, void*, void*, void*, ULONG)
{
    std::lock_guard g(gLock); auto* o = Of(h, Kind::Timer); if (!o) return FALSE; o->set = true;
    o->due = std::chrono::steady_clock::now() + std::chrono::nanoseconds(due->QuadPart < 0 ? -due->QuadPart * 100 : 0); gWake.notify_all(); return TRUE;
}
DWORD WaitForMultipleObjects(DWORD n, const HANDLE* hs, BOOL all, DWORD ms)
{
    using clock = std::chrono::steady_clock; std::unique_lock g(gLock); const auto end = ms == INFINITE ? clock::time_point::max() : clock::now() + std::chrono::milliseconds(ms);
    for (;;)
    {
        const auto now = clock::now(); auto wake = end; DWORD done = 0;
        for (DWORD i = 0; i < n; ++i)
        {
            auto* o = (Object*) hs[i]; if (!hs[i] || hs[i] == INVALID_HANDLE_VALUE || (o->kind != Kind::Event && o->kind != Kind::Timer)) return WAIT_FAILED;
            if (all ? (o->kind == Kind::Timer ? o->set && now >= o->due : o->set) : Ready(o, now)) { if (!all) return WAIT_OBJECT_0 + i; ++done; }
            else if (o->kind == Kind::Timer && o->set) wake = std::min(wake, o->due);
        }
        if (all && done == n) { for (DWORD i = 0; i < n; ++i) Ready((Object*) hs[i], now); return WAIT_OBJECT_0; }
        if (now >= end) return WAIT_TIMEOUT;
        if (wake == clock::time_point::max()) gWake.wait(g); else gWake.wait_until(g, wake);
    }
}
DWORD WaitForSingleObject(HANDLE h, DWORD ms) { return WaitForMultipleObjects(1, &h, FALSE, ms); }
BOOL GetSystemTimes(FILETIME* idle, FILETIME* kernel, FILETIME* user)
{
    FILE* f = fopen("/proc/stat", "re"); if (!f) return FALSE; unsigned long long v[8] {}; const int n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7); fclose(f); if (n < 5) return FALSE;
    const auto put = [](FILETIME* t, uint64_t x) { x *= 100000; *t = { (DWORD) x, (DWORD) (x >> 32) }; }; const uint64_t i = v[3] + v[4];
    put(idle, i); put(kernel, v[2] + v[5] + v[6] + v[7] + i); put(user, v[0] + v[1]); return TRUE;
}
int GetKeyNameTextW(LONG lParam, LPWSTR out, int size)
{
    const int vk = (lParam >> 16) & 0xFF; std::wstring s;
    static const std::map<int, const wchar_t*> names { { 8, L"Backspace" }, { 9, L"Tab" }, { 13, L"Enter" }, { 16, L"Shift" }, { 17, L"Ctrl" }, { 18, L"Alt" }, { 19, L"Pause" }, { 20, L"Caps Lock" }, { 27, L"Esc" }, { 32, L"Space" }, { 33, L"Page Up" }, { 34, L"Page Down" }, { 35, L"End" }, { 36, L"Home" }, { 37, L"Left" }, { 38, L"Up" }, { 39, L"Right" }, { 40, L"Down" }, { 44, L"Print Screen" }, { 45, L"Insert" }, { 46, L"Delete" }, { 0x5B, L"Left Super" }, { 0x5C, L"Right Super" }, { 0x6A, L"Num *" }, { 0x6B, L"Num +" }, { 0x6D, L"Num -" }, { 0x6E, L"Num ." }, { 0x6F, L"Num /" }, { 0x90, L"Num Lock" }, { 0x91, L"Scroll Lock" }, { 0xA0, L"Left Shift" }, { 0xA1, L"Right Shift" }, { 0xA2, L"Left Ctrl" }, { 0xA3, L"Right Ctrl" }, { 0xA4, L"Left Alt" }, { 0xA5, L"Right Alt" }, { 0xBA, L";" }, { 0xBB, L"=" }, { 0xBC, L"," }, { 0xBD, L"-" }, { 0xBE, L"." }, { 0xBF, L"/" }, { 0xC0, L"`" }, { 0xDB, L"[" }, { 0xDC, L"\\" }, { 0xDD, L"]" }, { 0xDE, L"'" } };
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) s = (wchar_t) vk; else if (vk >= 0x60 && vk <= 0x69) s = L"Num " + std::to_wstring(vk - 0x60); else if (vk >= 0x70 && vk <= 0x87) s = L"F" + std::to_wstring(vk - 0x6F); else if (auto it = names.find(vk); it != names.end()) s = it->second;
    if (s.empty() || size <= 0) return 0; wcsncpy(out, s.c_str(), size - 1); out[size - 1] = 0; return (int) wcslen(out);
}
HINSTANCE ShellExecuteW(HWND, LPCWSTR, LPCWSTR target, LPCWSTR, LPCWSTR, int)
{
    std::string t = Narrow(target); const bool page = t.starts_with("https://"); std::error_code e;
    if (!page && !std::filesystem::is_directory(t, e)) return nullptr; // only pages and folders are ever opened
    char tool[] = "xdg-open"; char* argv[] = { tool, t.data(), nullptr }; pid_t pid = 0; if (posix_spawnp(&pid, tool, nullptr, nullptr, argv, environ)) return nullptr;
    std::thread([pid] { int s; waitpid(pid, &s, 0); }).detach(); return (HINSTANCE) (uintptr_t) 33;
}

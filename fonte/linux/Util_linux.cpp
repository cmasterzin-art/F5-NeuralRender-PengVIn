// Util.h for a native Linux process. Paths: F5's files live in the user's data folder (F5_HOME overrides), where the
// menu saves OptiScaler.ini, themes and profiles; the read-only mod folder is never written.
#include "pch.h"
#include "Util.h"
#include "misc/PathUnder.h"
#include <chrono>
#include <cwctype>
#include <dlfcn.h>
#include <State.h>
namespace fs = std::filesystem;
uint64_t Util::GetTimestamp() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
double Util::MillisecondsNow() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
fs::path Util::ExePath() { static const fs::path p = [] { std::error_code e; return fs::read_symlink("/proc/self/exe", e); }(); return p; }
fs::path Util::DllPath()
{
    static const fs::path p = [] {
        const char* set = getenv("F5_HOME"); const char* data = getenv("XDG_DATA_HOME"); const char* home = getenv("HOME");
        fs::path d = set && *set ? fs::path(set) : (data && *data ? fs::path(data) : fs::path(home ? home : ".") / ".local/share") / "PengVIn/f5";
        std::error_code e; fs::create_directories(d, e); return d / "OptiScaler.so"; }();
    return p;
}
std::optional<fs::path> Util::NvngxPath() { return std::nullopt; }
fs::path Util::ReShadePath() { return {}; }
fs::path Util::ModulePath(HMODULE) { return DllPath(); }
HMODULE Util::GetCallerModule(void*) { return nullptr; }
std::string Util::WhoIsTheCaller(void* a) { Dl_info i {}; return dladdr(a, &i) && i.dli_fname ? fs::path(i.dli_fname).filename().string() : ""; }
std::wstring Util::ToLower(std::wstring v) { for (auto& c : v) c = (wchar_t) towlower(c); return v; }
HWND Util::GetProcessWindow() { return (HWND) (uintptr_t) 1; } // the host owns the one window
std::wstring Util::GetWindowTitle(HWND) { return {}; }
bool Util::IsOverlaySwapchain(HWND, UINT, UINT) { return false; }
bool Util::GetFileVersion(std::wstring, version_t*, version_t*) { return false; }
bool Util::IsSubpath(const fs::path& p, const fs::path& b) { return pathrule::IsUnder(p, b); }
bool Util::GetRealWindowsVersion(OSVERSIONINFOW&) { return false; }
std::string Util::GetWindowsName(const OSVERSIONINFOW&) { return "Linux"; }
void Util::GetExeInfo() {}
std::optional<fs::path> Util::FindFilePath(const fs::path& start, const fs::path& name)
{
    std::error_code e; if (fs::exists(start / name, e)) return start / name;
    for (fs::recursive_directory_iterator i(start, fs::directory_options::skip_permission_denied, e), end; !e && i != end; i.increment(e)) if (i->path().filename() == name) return i->path();
    return std::nullopt;
}
Util::MonitorInfo Util::GetMonitorInfoForWindow(HWND) { return {}; }
Util::MonitorInfo Util::GetMonitorInfoForOutput(IDXGIOutput*) { return {}; }
int Util::GetActiveRefreshRate(HWND) { return 0; }
bool Util::CheckForRealObject(std::string, IUnknown*, IUnknown**) { return false; }
IUnknown* Util::RealObjectIdentity(IUnknown* o) { return o; }
void Util::WarnIfProxy(std::string, IUnknown*) {}
IUnknown* Util::GetReShadeOriginal(IUnknown*) { return nullptr; }
void Util::GetDeviceRemovedReason(ID3D11Device*) {}
void Util::GetDeviceRemovedReason(ID3D12Device*) {}
void Util::LoadProxyLibrary(const std::wstring&, const std::wstring&, const std::wstring&, HMODULE* a, HMODULE* b) { if (a) *a = nullptr; if (b) *b = nullptr; }
std::map<Util::Luid, fs::path> Util::GetDriverStore() { return {}; }
void Util::SetFlagEnvVar(const wchar_t* n, bool on) { const auto s = fs::path(n).string(); if (on) setenv(s.c_str(), "1", 1); else unsetenv(s.c_str()); }

// "Create report" (f5_report.h). SPDX-License-Identifier: GPL-3.0-only
#include "pch.h"
#include <Config.h>
#include <State.h>
#include <Util.h>
#include <dlssnr/DlssNrFeature_Vk.h>
#include <deque>
#include <fstream>
#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>
#include "f5_host.h"
#include "f5_report.h"
#include "f5_version.h"

namespace
{
std::mutex g_lock; std::deque<std::string> g_lines; std::string g_driver;
// Of a file the player chose, its name alone
std::string Short(const std::string& v) { const auto at = v.find_last_of("/\\"); return at == v.npos ? v : v.substr(at + 1); }
}
void F5Report::Keep(std::string line) { std::lock_guard l(g_lock); g_lines.push_back(std::move(line)); if (g_lines.size() > 20) g_lines.pop_front(); }
void F5Report::Driver(std::string line) { std::lock_guard l(g_lock); g_driver = std::move(line); }

std::optional<std::filesystem::path> F5Report::Write(std::string& error)
try
{
    auto& c = *Config::Instance(); const auto gpu = F5Host::Gpu(); utsname os {}; uname(&os); std::string t = "F5 Neural Rendering for PengVIn " F5_PORT_VERSION "\n";
    std::deque<std::string> lines; std::string driver; { std::lock_guard l(g_lock); lines = g_lines; driver = g_driver; }
    t += std::format("card: {} ({:04x}:{:04x}), {} MB\ndriver: {}\nkernel: {} {}\n", gpu.name.empty() ? "not known yet" : gpu.name, gpu.vendor, gpu.device, gpu.vram >> 20, driver.empty() ? "not known yet" : driver, os.sysname, os.release);
    if (auto* f = State::Instance().currentFeature) t += std::format("upscaler: {}, {}x{} -> {}x{}\n", f->Name(), f->RenderWidth(), f->RenderHeight(), f->DisplayWidth(), f->DisplayHeight()); else t += "upscaler: none seen\n";
    t += std::format("Neural Rendering: {}, {}\n", c.DlssNrEnabled.value_or_default() ? "on" : "off", c.DlssNrFinishedPicture.value_or_default() ? "on the finished picture" : c.DlssNrRunBeforeSr.value_or_default() ? "before the upscaler" : "after the upscaler");
    if (const char* why = DlssNr::FailureReasonVk(); why && *why) t += std::format("stopped: {}\n", why);
    if (const auto p = DlssNr::PaceVk(); p.target > 0) t += std::format("target FPS: {:.0f}, now {:.1f} at {:.0f}% of {:.0f}%, {} changes\n", p.target, p.fps, p.scale * 100, p.chosen * 100, p.changes);
    t += "\nsettings that are not at their default:\n"; for (const auto& [key, value] : c.DlssNrSnapshot()) if (!value.empty() && value != "auto" && value != "default") t += std::format("  {} = {}\n", key, Short(value));
    t += "\nlast timings:\n"; for (const auto& l : lines) t += "  " + l + "\n"; if (lines.empty()) t += "  none yet: they come after 30 seconds of play\n";
    const char* home = getenv("HOME"); const passwd* who = getpwuid(getuid()); t = Clean(std::move(t), home ? home : "", who ? who->pw_name : "");
    const auto folder = Util::DllPath().parent_path() / "reports"; std::filesystem::create_directories(folder);
    char name[64]; const time_t now = time(nullptr); tm at {}; localtime_r(&now, &at); strftime(name, sizeof name, "f5-report-%Y%m%d-%H%M%S.txt", &at);
    std::ofstream file(folder / name); file << t; file.close(); if (!file) { error = "the file could not be written"; return {}; }
    return folder / name;
}
catch (const std::exception& e) { error = Clean(e.what(), getenv("HOME") ? getenv("HOME") : "", ""); return {}; }

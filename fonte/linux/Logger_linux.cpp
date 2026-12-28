// Logger.h on Linux: the same settings (LogToFile, LogLevel, LogFileName) on a plain spdlog file; no console window, no minidumps.
#include "pch.h"
#include "Logger.h"
#include "Util.h"
#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"
void PrepareLogger()
{
    try
    {
        auto* c = Config::Instance(); std::vector<spdlog::sink_ptr> sinks;
        if (c->LogToConsole.value_or_default()) sinks.push_back(std::make_shared<spdlog::sinks::stderr_color_sink_mt>());
        if (c->LogToFile.value_or_default()) sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>((Util::DllPath().parent_path() / "OptiScaler.log").string(), true));
        auto log = std::make_shared<spdlog::logger>("OptiScaler", sinks.begin(), sinks.end());
        log->set_pattern("[%H:%M:%S.%f] [%L] %v"); log->set_level((spdlog::level::level_enum) c->LogLevel.value_or_default()); log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(log);
    }
    catch (const std::exception& e) { fprintf(stderr, "[f5] log: %s\n", e.what()); }
}
void CloseLogger() { if (auto l = spdlog::default_logger()) l->flush(); }
void WaitForEnter() {}
void NoteDroppedLogLines() {}
void NoteDroppedLogLinesOnPresent() {}
void InstallCrashHandler() {}
void DrainLogForExit() { CloseLogger(); }

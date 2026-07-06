// Windows Process Monitor & Self-Healing Daemon
//
// Polls a configurable set of processes at a fixed interval, logs CPU%
// and memory telemetry to CSV, and applies self-healing (restart /
// terminate) when memory leaks, CPU spikes, or unresponsive windows are
// detected.
//
// Usage:
//   ProcessMonitor.exe [--interval <ms>] [--watch <name1,name2,...>]
//
// With no --watch list, all visible processes are monitored (read-only
// telemetry); self-healing only acts on watched processes that are not
// in the protected list, to avoid accidentally killing system processes.

#include <windows.h>
#include <iostream>
#include <string>
#include <vector>
#include <sstream>
#include <csignal>
#include "ProcessMonitor.h"
#include "SelfHealing.h"
#include "Logger.h"

namespace {
    volatile std::sig_atomic_t g_running = 1;

    BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
        if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_CLOSE_EVENT) {
            g_running = 0;
            return TRUE;
        }
        return FALSE;
    }

    std::vector<std::wstring> SplitNames(const std::wstring& csv) {
        std::vector<std::wstring> out;
        std::wstringstream ss(csv);
        std::wstring item;
        while (std::getline(ss, item, L',')) {
            if (!item.empty()) out.push_back(item);
        }
        return out;
    }

    std::wstring ToWide(const std::string& s) {
        if (s.empty()) return L"";
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring result(len, 0);
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, result.data(), len);
        if (!result.empty() && result.back() == L'\0') result.pop_back();
        return result;
    }

    std::string ToUtf8(const std::wstring& wide) {
        if (wide.empty()) return std::string();
        int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                              static_cast<int>(wide.size()),
                                              nullptr, 0, nullptr, nullptr);
        std::string result(sizeNeeded, 0);
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                             result.data(), sizeNeeded, nullptr, nullptr);
        return result;
    }

    std::string CurrentTimestamp() {
        SYSTEMTIME st;
        GetLocalTime(&st);
        char buf[32];
        snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        return std::string(buf);
    }
}

int main(int argc, char** argv) {
    int intervalMs = 2000;
    std::vector<std::wstring> watchedNames; // empty = monitor everything (read-only)

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--interval" && i + 1 < argc) {
            intervalMs = std::stoi(argv[++i]);
        } else if (arg == "--watch" && i + 1 < argc) {
            watchedNames = SplitNames(ToWide(argv[++i]));
        }
    }

    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

    Logger logger("telemetry.csv");

    AnomalyThresholds thresholds;
    thresholds.cpuSpikePercent = 85.0;
    thresholds.cpuSpikeConsecutiveSamples = 3;
    thresholds.memGrowthMBPerSample = 15.0;
    thresholds.memHistoryWindow = 5;

    // Never auto-terminate critical OS processes even if they happen to
    // match a watch pattern or trip a threshold.
    std::vector<std::wstring> protectedNames = {
        L"System", L"svchost.exe", L"csrss.exe", L"wininit.exe",
        L"winlogon.exe", L"services.exe", L"lsass.exe", L"explorer.exe"
    };

    SelfHealing healer(logger, thresholds, protectedNames);
    ProcessMonitor monitor;

    std::wcout << L"Process Monitor & Self-Healing Daemon started. "
               << L"Polling every " << intervalMs << L"ms. Press Ctrl+C to stop.\n";
    if (!watchedNames.empty()) {
        std::wcout << L"Watching " << watchedNames.size() << L" process name(s).\n";
    } else {
        std::wcout << L"No --watch list given: logging telemetry for all visible "
                   << L"processes (self-healing still skips protected names).\n";
    }

    while (g_running) {
        auto samples = monitor.Sample(watchedNames);
        std::string timestamp = CurrentTimestamp();

        for (const auto& sample : samples) {
            bool anomaly = false;

            // Only attempt self-healing when an explicit watch list was
            // given -- this prevents the daemon from restarting arbitrary
            // unwatched processes during full-system telemetry runs.
            if (!watchedNames.empty()) {
                anomaly = healer.Evaluate(sample);
            }

            logger.LogTelemetry(timestamp, sample.pid, ToUtf8(sample.name),
                                 sample.cpuPercent, sample.memoryMB, anomaly);

            if (anomaly) {
                std::wcout << L"[ANOMALY] " << sample.name << L" (PID " << sample.pid
                           << L") cpu=" << sample.cpuPercent
                           << L"% mem=" << sample.memoryMB << L"MB\n";
            }
        }

        Sleep(intervalMs);
    }

    std::wcout << L"Shutting down.\n";
    return 0;
}

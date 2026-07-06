#include "SelfHealing.h"
#include <algorithm>
#include <ctime>
#include <chrono>
#include <iomanip>
#include <sstream>

namespace {
    // Callback context + EnumWindows hook for hang detection. A process is
    // treated as "unresponsive" if it owns at least one top-level window
    // that the OS reports as hung (IsHungAppWindow).
    struct HangCheckContext {
        DWORD targetPid;
        bool foundHungWindow = false;
    };

    BOOL CALLBACK EnumWindowsHangCallback(HWND hwnd, LPARAM lParam) {
        auto* ctx = reinterpret_cast<HangCheckContext*>(lParam);
        DWORD windowPid = 0;
        GetWindowThreadProcessId(hwnd, &windowPid);
        if (windowPid == ctx->targetPid && IsWindowVisible(hwnd)) {
            if (IsHungAppWindow(hwnd)) {
                ctx->foundHungWindow = true;
                return FALSE; // stop enumeration, we have our answer
            }
        }
        return TRUE;
    }
}

SelfHealing::SelfHealing(Logger& logger, const AnomalyThresholds& thresholds,
                          const std::vector<std::wstring>& protectedNames)
    : m_logger(logger), m_thresholds(thresholds), m_protectedNames(protectedNames) {}

bool SelfHealing::IsProtected(const std::wstring& name) const {
    std::wstring lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    for (const auto& p : m_protectedNames) {
        std::wstring pl = p;
        std::transform(pl.begin(), pl.end(), pl.begin(), ::towlower);
        if (pl == lower) return true;
    }
    return false;
}

bool SelfHealing::IsUnresponsive(DWORD pid) const {
    HangCheckContext ctx{pid, false};
    EnumWindows(EnumWindowsHangCallback, reinterpret_cast<LPARAM>(&ctx));
    return ctx.foundHungWindow;
}

AnomalyType SelfHealing::Classify(const ProcessSample& sample) {
    // Unresponsive check takes priority -- a hung window is actionable
    // immediately regardless of CPU/memory readings.
    if (IsUnresponsive(sample.pid)) {
        return AnomalyType::Unresponsive;
    }

    // Memory leak: track a rolling window of memory readings and flag a
    // sustained upward trend whose average per-sample growth exceeds the
    // configured threshold.
    auto& history = m_memoryHistory[sample.pid];
    history.push_back(sample.memoryMB);
    if (history.size() > m_thresholds.memHistoryWindow) {
        history.pop_front();
    }
    if (history.size() == m_thresholds.memHistoryWindow) {
        double growthPerSample = (history.back() - history.front()) /
                                  static_cast<double>(history.size() - 1);
        if (growthPerSample >= m_thresholds.memGrowthMBPerSample) {
            return AnomalyType::MemoryLeak;
        }
    }

    // CPU spike: require N consecutive over-threshold samples to avoid
    // reacting to normal short bursts (e.g. a tab finishing a page load).
    int& streak = m_cpuSpikeStreak[sample.pid];
    if (sample.cpuPercent >= m_thresholds.cpuSpikePercent) {
        streak++;
    } else {
        streak = 0;
    }
    if (streak >= m_thresholds.cpuSpikeConsecutiveSamples) {
        return AnomalyType::CpuSpike;
    }

    return AnomalyType::None;
}

bool SelfHealing::Evaluate(const ProcessSample& sample) {
    if (IsProtected(sample.name)) {
        return false; // never touch protected/system processes
    }

    // Cache the executable path the first time we see a healthy process,
    // so we can relaunch it later even if the process is in a state where
    // QueryFullProcessImageName might fail (e.g. partially hung).
    if (m_knownExecutablePaths.find(sample.pid) == m_knownExecutablePaths.end()) {
        std::wstring path = ProcessMonitor::GetExecutablePath(sample.pid);
        if (!path.empty()) {
            m_knownExecutablePaths[sample.pid] = path;
        }
    }

    AnomalyType anomaly = Classify(sample);
    if (anomaly == AnomalyType::None) {
        return false;
    }

    Heal(sample, anomaly);
    return true;
}

void SelfHealing::Heal(const ProcessSample& sample, AnomalyType type) {
    std::string reason;
    switch (type) {
        case AnomalyType::MemoryLeak:   reason = "memory_leak"; break;
        case AnomalyType::CpuSpike:     reason = "cpu_spike"; break;
        case AnomalyType::Unresponsive: reason = "unresponsive"; break;
        default:                        reason = "unknown"; break;
    }

    std::string action;
    bool success = false;

    auto pathIt = m_knownExecutablePaths.find(sample.pid);
    bool canRestart = (pathIt != m_knownExecutablePaths.end()) && !pathIt->second.empty();

    HANDLE hProcess = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_INFORMATION,
                                   FALSE, sample.pid);
    if (hProcess) {
        BOOL terminated = TerminateProcess(hProcess, 1);
        CloseHandle(hProcess);

        if (terminated && canRestart) {
            // Attempt to relaunch the process from its original executable
            // path -- this is the "self-healing restart" behavior.
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            std::wstring cmdLine = pathIt->second; // CreateProcessW may modify this buffer
            std::vector<wchar_t> cmdBuffer(cmdLine.begin(), cmdLine.end());
            cmdBuffer.push_back(L'\0');

            BOOL launched = CreateProcessW(
                nullptr, cmdBuffer.data(), nullptr, nullptr, FALSE,
                0, nullptr, nullptr, &si, &pi);

            if (launched) {
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
                action = "restarted";
                success = true;
            } else {
                action = "terminated_restart_failed";
                success = false;
            }
        } else if (terminated) {
            action = "terminated";
            success = true;
        } else {
            action = "terminate_failed";
            success = false;
        }
    } else {
        action = "open_process_failed";
        success = false;
    }

    m_logger.LogHealingEvent(CurrentTimestamp(), sample.pid, ToUtf8(sample.name),
                              reason, action, success);

    // Clean up tracking state for the old PID -- a restarted process gets
    // a new PID and starts fresh history.
    m_memoryHistory.erase(sample.pid);
    m_cpuSpikeStreak.erase(sample.pid);
    m_knownExecutablePaths.erase(sample.pid);
}

std::string SelfHealing::CurrentTimestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuf{};
    localtime_s(&tmBuf, &t);
    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y-%m-%dT%H:%M:%S");
    return oss.str();
}

std::string SelfHealing::ToUtf8(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                          static_cast<int>(wide.size()),
                                          nullptr, 0, nullptr, nullptr);
    std::string result(sizeNeeded, 0);
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                         result.data(), sizeNeeded, nullptr, nullptr);
    return result;
}

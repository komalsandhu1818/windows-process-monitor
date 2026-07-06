#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <unordered_map>

// One point-in-time telemetry reading for a single process.
struct ProcessSample {
    DWORD pid = 0;
    std::wstring name;
    double cpuPercent = 0.0;
    double memoryMB = 0.0;
};

// Internal state needed to compute CPU% between two consecutive samples
// (Windows only exposes cumulative kernel/user time, not instantaneous %).
struct CpuTrackState {
    ULONGLONG lastKernelTime100ns = 0;
    ULONGLONG lastUserTime100ns = 0;
    ULONGLONG lastWallTime100ns = 0;
    bool hasPriorSample = false;
};

// Enumerates running processes via the ToolHelp32 snapshot API and reads
// per-process memory (Psapi: GetProcessMemoryInfo) and CPU usage
// (GetProcessTimes deltas, normalized by core count) telemetry.
class ProcessMonitor {
public:
    ProcessMonitor();

    // Returns telemetry for every process matching one of the watched
    // names (case-insensitive). If watchedNames is empty, samples all
    // visible processes.
    std::vector<ProcessSample> Sample(const std::vector<std::wstring>& watchedNames);

    // Returns the full path to a process's executable, used by
    // SelfHealing to relaunch a terminated process. Empty string on
    // failure (e.g. insufficient privileges, protected process).
    static std::wstring GetExecutablePath(DWORD pid);

private:
    std::unordered_map<DWORD, CpuTrackState> m_cpuTrackers;
    unsigned int m_numCores;

    double ComputeCpuPercent(DWORD pid, HANDLE hProcess);
    double GetMemoryMB(HANDLE hProcess);
    static bool NameMatches(const std::wstring& processName,
                             const std::vector<std::wstring>& watchedNames);
};

#include "ProcessMonitor.h"
#include <tlhelp32.h>
#include <psapi.h>
#include <algorithm>
#include <cctype>

#pragma comment(lib, "psapi.lib")

namespace {
    std::wstring ToLower(std::wstring s) {
        std::transform(s.begin(), s.end(), s.begin(),
                        [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
        return s;
    }

    // Combines a FILETIME's two 32-bit halves into a single 64-bit value
    // representing 100-nanosecond intervals.
    ULONGLONG FileTimeToInt(const FILETIME& ft) {
        ULARGE_INTEGER uli;
        uli.LowPart = ft.dwLowDateTime;
        uli.HighPart = ft.dwHighDateTime;
        return uli.QuadPart;
    }
}

ProcessMonitor::ProcessMonitor() {
    SYSTEM_INFO sysInfo;
    GetSystemInfo(&sysInfo);
    m_numCores = sysInfo.dwNumberOfProcessors > 0 ? sysInfo.dwNumberOfProcessors : 1;
}

bool ProcessMonitor::NameMatches(const std::wstring& processName,
                                  const std::vector<std::wstring>& watchedNames) {
    if (watchedNames.empty()) return true;
    std::wstring lowerName = ToLower(processName);
    for (const auto& watched : watchedNames) {
        if (ToLower(watched) == lowerName) return true;
    }
    return false;
}

double ProcessMonitor::GetMemoryMB(HANDLE hProcess) {
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    if (GetProcessMemoryInfo(hProcess, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    }
    return 0.0;
}

double ProcessMonitor::ComputeCpuPercent(DWORD pid, HANDLE hProcess) {
    FILETIME creationTime, exitTime, kernelTime, userTime;
    if (!GetProcessTimes(hProcess, &creationTime, &exitTime, &kernelTime, &userTime)) {
        return 0.0;
    }

    FILETIME nowFt;
    GetSystemTimeAsFileTime(&nowFt);
    ULONGLONG wallNow = FileTimeToInt(nowFt);
    ULONGLONG kernelNow = FileTimeToInt(kernelTime);
    ULONGLONG userNow = FileTimeToInt(userTime);

    auto it = m_cpuTrackers.find(pid);
    if (it == m_cpuTrackers.end() || !it->second.hasPriorSample) {
        // First observation of this PID -- no delta to compute yet.
        CpuTrackState state{kernelNow, userNow, wallNow, true};
        m_cpuTrackers[pid] = state;
        return 0.0;
    }

    CpuTrackState& prev = it->second;
    ULONGLONG kernelDelta = kernelNow - prev.lastKernelTime100ns;
    ULONGLONG userDelta = userNow - prev.lastUserTime100ns;
    ULONGLONG wallDelta = wallNow - prev.lastWallTime100ns;

    prev.lastKernelTime100ns = kernelNow;
    prev.lastUserTime100ns = userNow;
    prev.lastWallTime100ns = wallNow;

    if (wallDelta == 0) return 0.0;

    double cpuTime100ns = static_cast<double>(kernelDelta + userDelta);
    double percent = (cpuTime100ns / static_cast<double>(wallDelta)) * 100.0 / m_numCores;
    return std::clamp(percent, 0.0, 100.0 * m_numCores);
}

std::wstring ProcessMonitor::GetExecutablePath(DWORD pid) {
    wchar_t buffer[MAX_PATH] = {0};
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProcess) return L"";

    DWORD size = MAX_PATH;
    std::wstring path;
    if (QueryFullProcessImageNameW(hProcess, 0, buffer, &size)) {
        path = buffer;
    }
    CloseHandle(hProcess);
    return path;
}

std::vector<ProcessSample> ProcessMonitor::Sample(const std::vector<std::wstring>& watchedNames) {
    std::vector<ProcessSample> results;

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) return results;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(PROCESSENTRY32W);

    if (Process32FirstW(hSnap, &entry)) {
        do {
            std::wstring name(entry.szExeFile);
            if (!NameMatches(name, watchedNames)) continue;

            HANDLE hProcess = OpenProcess(
                PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                FALSE, entry.th32ProcessID);
            if (!hProcess) continue;

            ProcessSample sample;
            sample.pid = entry.th32ProcessID;
            sample.name = name;
            sample.memoryMB = GetMemoryMB(hProcess);
            sample.cpuPercent = ComputeCpuPercent(entry.th32ProcessID, hProcess);

            CloseHandle(hProcess);
            results.push_back(sample);
        } while (Process32NextW(hSnap, &entry));
    }

    CloseHandle(hSnap);
    return results;
}

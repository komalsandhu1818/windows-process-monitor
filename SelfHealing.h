#pragma once
#include <windows.h>
#include <string>
#include <deque>
#include <unordered_map>
#include "ProcessMonitor.h"
#include "Logger.h"

struct AnomalyThresholds {
    double cpuSpikePercent = 85.0;      // CPU% considered a spike
    int cpuSpikeConsecutiveSamples = 3; // # consecutive spiking samples before action
    double memGrowthMBPerSample = 15.0; // sustained MB growth per sample => leak
    size_t memHistoryWindow = 5;        // # samples used to estimate growth slope
};

enum class AnomalyType { None, MemoryLeak, CpuSpike, Unresponsive };

// Tracks rolling telemetry history per process, flags anomalies, and
// performs corrective action (graceful terminate + relaunch, or hard
// terminate for unresponsive processes).
class SelfHealing {
public:
    SelfHealing(Logger& logger, const AnomalyThresholds& thresholds,
                const std::vector<std::wstring>& protectedNames);

    // Feeds one telemetry sample into the detector. Returns true if an
    // anomaly was found (and, if actionable, remediation was attempted).
    bool Evaluate(const ProcessSample& sample);

private:
    Logger& m_logger;
    AnomalyThresholds m_thresholds;
    std::vector<std::wstring> m_protectedNames; // never auto-terminate these (e.g. system processes)

    std::unordered_map<DWORD, std::deque<double>> m_memoryHistory;
    std::unordered_map<DWORD, int> m_cpuSpikeStreak;
    std::unordered_map<DWORD, std::wstring> m_knownExecutablePaths;

    AnomalyType Classify(const ProcessSample& sample);
    bool IsProtected(const std::wstring& name) const;
    bool IsUnresponsive(DWORD pid) const;
    void Heal(const ProcessSample& sample, AnomalyType type);
    static std::string CurrentTimestamp();
    static std::string ToUtf8(const std::wstring& wide);
};

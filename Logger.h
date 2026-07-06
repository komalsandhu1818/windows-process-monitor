#pragma once
#include <string>
#include <fstream>
#include <mutex>

// Thread-safe CSV logger for process telemetry and self-healing events.
class Logger {
public:
    explicit Logger(const std::string& filePath);
    ~Logger();

    // Writes one telemetry sample row.
    void LogTelemetry(const std::string& timestamp,
                       unsigned long pid,
                       const std::string& processName,
                       double cpuPercent,
                       double memoryMB,
                       bool anomalyFlag);

    // Writes a self-healing action row (restart / terminate decisions).
    void LogHealingEvent(const std::string& timestamp,
                          unsigned long pid,
                          const std::string& processName,
                          const std::string& reason,
                          const std::string& action,
                          bool success);

private:
    std::ofstream m_telemetryFile;
    std::ofstream m_healingFile;
    std::mutex m_mutex;

    void WriteTelemetryHeaderIfNeeded(const std::string& filePath);
    void WriteHealingHeaderIfNeeded(const std::string& filePath);
};

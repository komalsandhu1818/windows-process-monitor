#include "Logger.h"
#include <filesystem>

Logger::Logger(const std::string& filePath) {
    std::string telemetryPath = filePath;
    std::string healingPath = filePath.substr(0, filePath.find_last_of('.')) + "_healing.csv";

    WriteTelemetryHeaderIfNeeded(telemetryPath);
    WriteHealingHeaderIfNeeded(healingPath);

    m_telemetryFile.open(telemetryPath, std::ios::app);
    m_healingFile.open(healingPath, std::ios::app);
}

Logger::~Logger() {
    if (m_telemetryFile.is_open()) m_telemetryFile.close();
    if (m_healingFile.is_open()) m_healingFile.close();
}

void Logger::WriteTelemetryHeaderIfNeeded(const std::string& filePath) {
    bool exists = std::filesystem::exists(filePath);
    if (!exists) {
        std::ofstream f(filePath, std::ios::out);
        f << "timestamp,pid,process_name,cpu_percent,memory_mb,anomaly_flag\n";
    }
}

void Logger::WriteHealingHeaderIfNeeded(const std::string& filePath) {
    bool exists = std::filesystem::exists(filePath);
    if (!exists) {
        std::ofstream f(filePath, std::ios::out);
        f << "timestamp,pid,process_name,reason,action,success\n";
    }
}

void Logger::LogTelemetry(const std::string& timestamp,
                           unsigned long pid,
                           const std::string& processName,
                           double cpuPercent,
                           double memoryMB,
                           bool anomalyFlag) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_telemetryFile.is_open()) return;
    m_telemetryFile << timestamp << "," << pid << "," << processName << ","
                     << cpuPercent << "," << memoryMB << ","
                     << (anomalyFlag ? 1 : 0) << "\n";
    m_telemetryFile.flush();
}

void Logger::LogHealingEvent(const std::string& timestamp,
                              unsigned long pid,
                              const std::string& processName,
                              const std::string& reason,
                              const std::string& action,
                              bool success) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_healingFile.is_open()) return;
    m_healingFile << timestamp << "," << pid << "," << processName << ","
                   << reason << "," << action << "," << (success ? 1 : 0) << "\n";
    m_healingFile.flush();
}

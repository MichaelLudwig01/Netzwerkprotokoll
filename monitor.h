#ifndef MONITOR_H
#define MONITOR_H

#include <string>
#include <cstdint> // Für uint8_t
#include <fstream>
#include <filesystem>
#include <mutex>

class Monitor {
private:
    const int colWidth = 25; // Breite für TX und RX
    const int msgWidth = 70; // Breite für die neue Info-Spalte (etwas breiter)

    std::ofstream logFile;
    std::string logFilePath;
    std::mutex logMutex;
    bool logReady = false;
    bool prefaceWritten = false;

    std::string makeTimestamp() const;
    void openLogIfNeeded(const std::string& roleName);
    void writeLine(const std::string& line);
    void writePreface();

    // Private Hilfsmethoden
    std::string formatValue(uint8_t val);
    std::string getNote(uint8_t val);

public:
    Monitor() = default;
    ~Monitor();

    void setRole(bool isClient);

    void printHeader();
    void logSend(uint8_t val);
    void logRecv(uint8_t val);

    void logSendString(const std::string& msg);
    void logRecvString(const std::string& msg);

    void logMessage(const std::string& msg);
};

#endif // MONITOR_H
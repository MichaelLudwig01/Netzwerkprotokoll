#ifndef MONITOR_H
#define MONITOR_H

#include <string>
#include <cstdint> // Für uint8_t

class Monitor {
private:
    const int colWidth = 25; // Breite einer Spalte

    // Private Hilfsmethoden
    std::string formatValue(uint8_t val);
    std::string getNote(uint8_t val);

public:
    // Öffentliche Methoden
    void printHeader();
    void logSend(uint8_t val);
    void logRecv(uint8_t val);
};

#endif // MONITOR_H

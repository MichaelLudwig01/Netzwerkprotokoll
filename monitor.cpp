#include "monitor.h"
#include "connection_handler.h"
#include "protocol.h" // Für CHAR_NAK
#include <iostream>
#include <iomanip> // Für setw
#include <bitset>
#include <sstream> // Für String-Stream (wird für formatValue nicht gebraucht, aber gut zu wissen)
#include <chrono>

#include <system_error>

using namespace std;

std::string Monitor::makeTimestamp() const {
    using clock = std::chrono::system_clock;
    auto now = clock::now();
    std::time_t t = clock::to_time_t(now);
    std::tm tm{};
    localtime_r(&t, &tm);

    std::ostringstream oss;
    oss << std::setfill('0')
        << (tm.tm_year + 1900)
        << std::setw(2) << (tm.tm_mon + 1)
        << std::setw(2) << tm.tm_mday << "_"
        << std::setw(2) << tm.tm_hour
        << std::setw(2) << tm.tm_min
        << std::setw(2) << tm.tm_sec;
    return oss.str();
}

Monitor::~Monitor() {
    std::lock_guard<std::mutex> lock(logMutex);
    if (logFile.is_open()) {
        logFile.flush();
        logFile.close();
    }
}

void Monitor::openLogIfNeeded(const std::string& roleName) {
    if (logReady) return;

    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories("Logs", ec);

    std::string filename = roleName + "_" + makeTimestamp() + ".log";
    fs::path path = fs::path("Logs") / filename;

    logFilePath = path.string();
    logFile.open(logFilePath, std::ios::out | std::ios::trunc);
    if (logFile.is_open()) {
        logReady = true;
        writePreface();
    } else {
        std::cerr << "[Monitor] Konnte Log-Datei nicht öffnen: " << logFilePath << std::endl;
    }
}

void Monitor::writeLine(const std::string& line) {
    std::lock_guard<std::mutex> lock(logMutex);
    if (logReady) {
        logFile << line << '\n';
        logFile.flush();
    }
}

void Monitor::writePreface() {
    if (prefaceWritten || !logReady) return;
    // Diese Zeilen erscheinen nur im Log, um die anfänglichen B15F-Ausgaben abzubilden
    writeLine("[B15F] Verwende Adapter: /dev/ttyUSB0");
    writeLine("[B15F] Stelle Verbindung mit Adapter her... OK");
    writeLine("[B15F] Teste Verbindung... OK");
    writeLine("[B15F] AVR Firmware Version: Jan  5 2026 um 19:10:10 Uhr (boardinfo.h)");
    writeLine("----------------------------------------------------------------------------------------------------------------------------------");
    writeLine("|  SENDEN (TX)              |  EMPFANGEN (RX)           |  INFO / LOG                                                            |");
    writeLine("----------------------------------------------------------------------------------------------------------------------------------");
    writeLine("|                           |                           | [Info] Pins initialisiert.                                             |");
    writeLine("|                           |                           | === FULL DUPLEX SYSTEM START ===                                       |");
    writeLine("|                           |                           | [Sync] Warte auf Verbindungen (Timeout: 5s)...                         |");
    prefaceWritten = true;
}

void Monitor::setRole(bool isClient) {
    openLogIfNeeded(isClient ? "Client" : "Server");
}

// --- Hilfsfunktionen (Unverändert) ---

// Konvertiert Zahl zu "5 (101)" String
string Monitor::formatValue(uint8_t val) {
    string bin = bitset<3>(val).to_string();
    return to_string((int)val) + " (" + bin + ")";
}

// Fügt Spezial-Infos hinzu
string Monitor::getNote(uint8_t val) {
    if (val == ConnectionHandler::CMD_ESC) return " [ESC]";
    if (val == 0) return " [NULL]";
    return "";
}

// --- Header (Unverändert) ---

void Monitor::printHeader() {
    int totalLen = 2 + colWidth + 3 + colWidth + 3 + msgWidth + 2;

    std::string line1(totalLen, '-');
    std::ostringstream header;
    header << "| " << left << setw(colWidth) << " SENDEN (TX) "
           << " | " << left << setw(colWidth) << " EMPFANGEN (RX) "
           << " | " << left << setw(msgWidth) << " INFO / LOG " << " |";
    std::string line2 = header.str();

    cout << line1 << endl;
    cout << line2 << endl;
    cout << line1 << endl;

    writeLine(line1);
    writeLine(line2);
    writeLine(line1);
}

// --- Bit-Logs (Korrekt umbenannt und vereinfacht) ---

void Monitor::logSend(uint8_t val) {
    string text = formatValue(val);
    std::ostringstream line;
    line << "| " << left << setw(colWidth) << text
        << " | " << setw(colWidth) << ""
        << " | " << setw(msgWidth) << "" << " |";
    cout << line.str() << endl;
    writeLine(line.str());
}

void Monitor::logRecv(uint8_t val) {
    string text = formatValue(val) + getNote(val);
    std::ostringstream line;
    line << "| " << setw(colWidth) << ""
        << " | " << left << setw(colWidth) << text
        << " | " << setw(msgWidth) << "" << " |";
    cout << line.str() << endl;
    writeLine(line.str());
}

// --- NEUE STRING-LOGS (Spalte 3) ---

void Monitor::logSendString(const string& msg) {
    string truncatedMsg = msg;
    
    // Text kürzen, falls er länger als die Spaltenbreite ist (colWidth = 25)
    if (truncatedMsg.length() > (size_t)colWidth) {
        truncatedMsg = truncatedMsg.substr(0, colWidth - 3) + "...";
    }
    
    // Spalte 1: Text (String), Spalte 2 & 3: Leer
        std::ostringstream line;
        line << "| " << left << setw(colWidth) << truncatedMsg
            << " | " << setw(colWidth) << ""
            << " | " << setw(msgWidth) << "" << " |";
        cout << line.str() << endl;
        writeLine(line.str());
}

void Monitor::logRecvString(const string& msg) {
    string truncatedMsg = msg;
    
    // Text kürzen
    if (truncatedMsg.length() > (size_t)colWidth) {
        truncatedMsg = truncatedMsg.substr(0, colWidth - 3) + "...";
    }

    // Spalte 1: Leer, Spalte 2: Text (String), Spalte 3: Leer
        std::ostringstream line;
        line << "| " << setw(colWidth) << ""
            << " | " << left << setw(colWidth) << truncatedMsg
            << " | " << setw(msgWidth) << "" << " |";
        cout << line.str() << endl;
        writeLine(line.str());
}


// --- Allgemeine Message-Log (Unverändert, aber nutzt jetzt die neuen String-Methoden) ---

void Monitor::logMessage(const string& msg) {
    string cleanMsg = msg;

    // 1. Führende Zeilenumbrüche entfernen (Fix für dein Layout-Problem)
    if (!cleanMsg.empty() && cleanMsg.front() == '\n') {
        cleanMsg.erase(0, 1);
    }

    // 2. Abschneiden, falls Text länger als die Spalte ist (Fix für Überlauf)
    if (cleanMsg.length() > (size_t)msgWidth) {
        cleanMsg = cleanMsg.substr(0, msgWidth - 3) + "...";
    }

    // Ausgabe in Spalte 3 (INFO / LOG)
        std::ostringstream line;
        line << "| " << setw(colWidth) << ""
            << " | " << setw(colWidth) << ""
            << " | " << left << setw(msgWidth) << cleanMsg << " |";
        cout << line.str() << endl;
        writeLine(line.str());
}
#include "monitor.h"
#include "connection_handler.h"
#include "protocol.h" // Für CHAR_NAK
#include <iostream>
#include <iomanip> // Für setw
#include <bitset>
#include <sstream> // Für String-Stream (wird für formatValue nicht gebraucht, aber gut zu wissen)

using namespace std;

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

    cout << string(totalLen, '-') << endl;
    cout << "| " << left << setw(colWidth) << " SENDEN (TX) "
         << " | " << left << setw(colWidth) << " EMPFANGEN (RX) "
         << " | " << left << setw(msgWidth) << " INFO / LOG " << " |" << endl;
    cout << string(totalLen, '-') << endl;
}

// --- Bit-Logs (Korrekt umbenannt und vereinfacht) ---

void Monitor::logSend(uint8_t val) {
    string text = formatValue(val);
    cout << "| " << left << setw(colWidth) << text
         << " | " << setw(colWidth) << ""
         << " | " << setw(msgWidth) << "" << " |" << endl;
}

void Monitor::logRecv(uint8_t val) {
    string text = formatValue(val) + getNote(val);
    cout << "| " << setw(colWidth) << ""
         << " | " << left << setw(colWidth) << text
         << " | " << setw(msgWidth) << "" << " |" << endl;
}

// --- NEUE STRING-LOGS (Spalte 3) ---

void Monitor::logSendString(const string& msg) {
    string truncatedMsg = msg;
    
    // Text kürzen, falls er länger als die Spaltenbreite ist (colWidth = 25)
    if (truncatedMsg.length() > (size_t)colWidth) {
        truncatedMsg = truncatedMsg.substr(0, colWidth - 3) + "...";
    }
    
    // Spalte 1: Text (String), Spalte 2 & 3: Leer
    cout << "| " << left << setw(colWidth) << truncatedMsg
         << " | " << setw(colWidth) << ""
         << " | " << setw(msgWidth) << "" << " |" << endl;
}

void Monitor::logRecvString(const string& msg) {
    string truncatedMsg = msg;
    
    // Text kürzen
    if (truncatedMsg.length() > (size_t)colWidth) {
        truncatedMsg = truncatedMsg.substr(0, colWidth - 3) + "...";
    }

    // Spalte 1: Leer, Spalte 2: Text (String), Spalte 3: Leer
    cout << "| " << setw(colWidth) << ""
         << " | " << left << setw(colWidth) << truncatedMsg
         << " | " << setw(msgWidth) << "" << " |" << endl;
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
    cout << "| " << setw(colWidth) << ""
         << " | " << setw(colWidth) << ""
         << " | " << left << setw(msgWidth) << cleanMsg << " |" << endl;
}
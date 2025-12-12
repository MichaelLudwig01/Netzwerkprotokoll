#include "monitor.h"
#include "connection_handler.h"
#include <iostream>
#include <iomanip> // Für setw
#include <bitset>

using namespace std;

// Hilfsfunktion: Konvertiert Zahl zu "5 (101)" String
string Monitor::formatValue(uint8_t val) {
    string bin = bitset<3>(val).to_string();
    return to_string((int)val) + " (" + bin + ")";
}

// Hilfsfunktion: Fügt Spezial-Infos hinzu
string Monitor::getNote(uint8_t val) {
    if (val == ConnectionHandler::CMD_ESC) return " [ESC]";
    if (val == 0) return " [NULL]";
    return "";
}

void Monitor::printHeader() {
    // Breite neu berechnen (da msgWidth jetzt größer ist)
    int totalLen = 2 + colWidth + 3 + colWidth + 3 + msgWidth + 2;

    cout << string(totalLen, '-') << endl;
    cout << "| " << left << setw(colWidth) << " SENDEN (TX) "
         << " | " << left << setw(colWidth) << " EMPFANGEN (RX) "
         << " | " << left << setw(msgWidth) << " INFO / LOG " << " |" << endl;
    cout << string(totalLen, '-') << endl;
}

void Monitor::logSend(uint8_t val) {
    string text = formatValue(val);
    // Spalte 1: Text, Spalte 2: Leer, Spalte 3: Leer
    cout << "| " << left << setw(colWidth) << text
         << " | " << setw(colWidth) << ""
         << " | " << setw(msgWidth) << "" << " |" << endl;
}

void Monitor::logRecv(uint8_t val) {
    string text = formatValue(val) + getNote(val);
    // Spalte 1: Leer, Spalte 2: Text, Spalte 3: Leer
    cout << "| " << setw(colWidth) << ""
         << " | " << left << setw(colWidth) << text
         << " | " << setw(msgWidth) << "" << " |" << endl;
}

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

    cout << "| " << setw(colWidth) << ""
         << " | " << setw(colWidth) << ""
         << " | " << left << setw(msgWidth) << cleanMsg << " |" << endl;
}
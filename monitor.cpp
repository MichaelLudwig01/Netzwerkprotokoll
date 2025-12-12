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
    // Gesamtlänge der Linie berechnen:
    // | (2) + col (25) + | (3) + col (25) + | (3) + msg (40) + | (2) = 100
    int totalLen = 2 + colWidth + 3 + colWidth + 3 + msgWidth + 2;

    cout << "\033[2J\033[1;1H"; // Clear Screen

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

// NEU: Nachricht in Spalte 3 ausgeben
void Monitor::logMessage(const string& msg) {
    // Spalte 1: Leer, Spalte 2: Leer, Spalte 3: Nachricht
    cout << "| " << setw(colWidth) << ""
         << " | " << setw(colWidth) << ""
         << " | " << left << setw(msgWidth) << msg << " |" << endl;
}
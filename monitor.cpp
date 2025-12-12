#include "monitor.h"
#include "connection_handler.h" // Wir brauchen das für CMD_ESC
#include <iostream>
#include <iomanip> // Für setw
#include <bitset>  // Für die Binär-Anzeige

using namespace std;

// Hilfsfunktion: Konvertiert Zahl zu "5 (101)" String
string Monitor::formatValue(uint8_t val) {
    string bin = bitset<3>(val).to_string(); // z.B. "101"
    return to_string((int)val) + " (" + bin + ")";
}

// Hilfsfunktion: Fügt Spezial-Infos hinzu (NULL, ESC)
string Monitor::getNote(uint8_t val) {
    if (val == ConnectionHandler::CMD_ESC) return " [ESC]";
    if (val == 0) return " [NULL]";
    return "";
}

void Monitor::printHeader() {
    // Löscht Konsole (funktioniert auf den meisten Linux Terminals)
    cout << "\033[2J\033[1;1H"; 
    
    cout << string(colWidth * 2 + 7, '-') << endl;
    cout << "| " << left << setw(colWidth) << " SENDEN (TX) " 
         << " | " << left << setw(colWidth) << " EMPFANGEN (RX) " << " |" << endl;
    cout << string(colWidth * 2 + 7, '-') << endl;
}

void Monitor::logSend(uint8_t val) {
    string text = formatValue(val);
    // Linke Spalte füllen, Rechte Spalte leer lassen
    cout << "| " << left << setw(colWidth) << text 
         << " | " << setw(colWidth) << "" << " |" << endl;
}

void Monitor::logRecv(uint8_t val) {
    string text = formatValue(val) + getNote(val);
    // Linke Spalte leer lassen, Rechte Spalte füllen
    cout << "| " << setw(colWidth) << "" 
         << " | " << left << setw(colWidth) << text << " |" << endl;
}

// input_handler.cpp
#include "input_handler.h"
#include <unistd.h>  // für isatty(), STDIN_FILENO
#include <cstdio>    // für freopen()

InputHandler::InputHandler(MessageLayer& msgLayer, Monitor& monitor) 
    : m_msgLayer(msgLayer), m_monitor(monitor), m_running(false) {}

InputHandler::~InputHandler() {
    stop();
}

void InputHandler::start() {
    m_running = true;
    m_inputThread = std::thread(&InputHandler::inputLoop, this);
}

void InputHandler::stop() {
    m_running = false;
    // Hinweis: std::getline blockiert leider. 
    // In echten POSIX-Apps würde man 'select' nutzen oder pthread killen.
    // Für dieses Projekt reicht oft: Enter drücken beim Beenden oder CTRL+C (handled by main).
    if (m_inputThread.joinable()) m_inputThread.detach(); 
}

void InputHandler::processLine(const std::string& line) {
    // Leere Zeilen ignorieren
    if (line.empty()) return;

    // 1. Check: Ist es ein Datei-Upload Befehl?
    if (line.rfind("upload ", 0) == 0) {
        std::string filename = line.substr(7); // "upload " abschneiden
        std::string fullPath = "InputOrdner/" + filename;
        
        // Existenz prüfen
        if (std::filesystem::exists(fullPath)) {
             m_monitor.logMessage("Starte Upload von: " + fullPath);
             m_msgLayer.sendFile(fullPath);
        } else {
             m_monitor.logMessage("Upload fehlgeschlagen, Datei nicht gefunden: " + fullPath);
        }
    } 
    // 2. Check: Ist es eine normale Nachricht?
    else {
        // ANFORDERUNG: Maximale Länge prüfen (255 Bytes wegen Header-Limit)
        if (line.length() > 255) {
            m_monitor.logMessage("Nachricht zu lang (" + std::to_string(line.length()) + " Bytes). Max sind 255! Nicht gesendet.");
            return;
        }

        // Alles okay -> Senden
        m_msgLayer.sendMessage(line);
    }
}

void InputHandler::inputLoop() {
    std::string line;
    
    // Prüfen, ob stdin eine Pipe ist (nicht interaktiv)
    bool wasPiped = !isatty(STDIN_FILENO);
    
    if (wasPiped) {
        m_monitor.logMessage("[Input] Pipe erkannt - lese Pipe-Eingaben...");
        
        // Alle Zeilen aus der Pipe lesen und verarbeiten
        while (m_running && std::getline(std::cin, line)) {
            processLine(line);
        }
        
        m_monitor.logMessage("[Input] Pipe beendet - wechsle zu interaktiver Eingabe...");
        
        // stdin auf das Terminal umleiten für interaktive Eingabe
        if (freopen("/dev/tty", "r", stdin) == nullptr) {
            m_monitor.logMessage("[Input] Warnung: Konnte nicht auf Terminal wechseln.");
            return; // Ohne Terminal können wir nicht weitermachen
        }
        
        // cin neu synchronisieren nach freopen
        std::cin.clear();
    }
    
    // Interaktive Eingabe (entweder direkt oder nach Pipe)
    m_monitor.logMessage("[Input] Bereit für Tastatureingaben. Tippe 'upload <datei>' oder eine Nachricht.");
    
    while (m_running && std::getline(std::cin, line)) {
        processLine(line);
    }
    
    // WICHTIG FÜR PIPES:
    // Wenn wir hier ankommen, hat die Pipe "EOF" gesendet (Ende der Eingabe).
    // Der Thread beendet sich jetzt leise.
    // Das Hauptprogramm (main.cpp) läuft aber weiter und kann noch Empfangen!
}
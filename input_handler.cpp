// input_handler.cpp
#include "input_handler.h"

InputHandler::InputHandler(MessageLayer& msgLayer) 
    : m_msgLayer(msgLayer), m_running(false) {}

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

void InputHandler::inputLoop() {
    std::string line;
    
    // std::getline liest von der Tastatur ODER einer Pipe.
    // Wenn 'echo' fertig ist, gibt getline 'false' zurück -> Schleife endet.
    while (m_running && std::getline(std::cin, line)) {
        
        // Leere Zeilen ignorieren
        if (line.empty()) continue;

        // 1. Check: Ist es ein Datei-Upload Befehl?
        if (line.rfind("upload ", 0) == 0) {
            std::string filename = line.substr(7); // "upload " abschneiden
            std::string fullPath = "InputOrdner/" + filename;
            
            // Existenz prüfen
            if (std::filesystem::exists(fullPath)) {
                 std::cout << "[System] Starte Upload von: " << fullPath << std::endl;
                 m_msgLayer.sendFile(fullPath);
            } else {
                 std::cout << "[Error] Datei nicht gefunden: " << fullPath << std::endl;
            }
        } 
        // 2. Check: Ist es eine normale Nachricht?
        else {
            // ANFORDERUNG: Maximale Länge prüfen (255 Bytes wegen Header-Limit)
            if (line.length() > 255) {
                std::cout << "[Error] Nachricht zu lang (" << line.length() 
                          << " Bytes). Max sind 255! Nicht gesendet." << std::endl;
                continue; // Springe zum nächsten Schleifendurchlauf, sende NICHTS.
            }

            // Alles okay -> Senden
            m_msgLayer.sendMessage(line);
        }
    }
    
    // WICHTIG FÜR PIPES:
    // Wenn wir hier ankommen, hat die Pipe "EOF" gesendet (Ende der Eingabe).
    // Der Thread beendet sich jetzt leise.
    // Das Hauptprogramm (main.cpp) läuft aber weiter und kann noch Empfangen!
}
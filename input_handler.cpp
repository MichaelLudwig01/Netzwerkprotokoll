// input_handler.cpp
#include "input_handler.h"
#include <unistd.h>  // für isatty(), STDIN_FILENO
#include <cstdio>    // für freopen()
#include <filesystem>
#include <fstream>
#include <vector>
#include <iterator>
#include <cctype>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <limits>
#include <system_error>

namespace fs = std::filesystem;

InputHandler::InputHandler(MessageLayer& msgLayer, Monitor& monitor, std::optional<std::string> pipeUploadFilename) 
    : m_msgLayer(msgLayer), m_monitor(monitor), m_running(false), m_pipeUploadFilename(std::move(pipeUploadFilename)) {}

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

             // Datei-Preview ausgeben (begrenzt)
             std::error_code ec;
             auto totalSizeRaw = fs::file_size(fullPath, ec);
             size_t totalSize = 0;
             if (!ec) {
                 if (totalSizeRaw > static_cast<uintmax_t>(std::numeric_limits<size_t>::max())) {
                     totalSize = std::numeric_limits<size_t>::max();
                 } else {
                     totalSize = static_cast<size_t>(totalSizeRaw);
                 }
             }

             const size_t previewLimit = 65536;
             size_t toRead = previewLimit;
             if (totalSize > 0) toRead = std::min<size_t>(previewLimit, totalSize);

             std::vector<char> preview;
             preview.resize(toRead);
             std::ifstream in(fullPath, std::ios::binary);
             if (in.is_open()) {
                 in.read(preview.data(), static_cast<std::streamsize>(preview.size()));
                 std::streamsize got = in.gcount();
                 preview.resize(static_cast<size_t>(got));
             } else {
                 preview.clear();
             }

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

bool InputHandler::isBinaryData(const std::vector<char>& data) const {
    if (data.empty()) return false;
    // Heuristik: Null-Byte oder mehr als 5% nicht druckbare Zeichen -> binary
    size_t nonPrintable = 0;
    for (unsigned char c : data) {
        if (c == 0) return true;
        if (c == '\n' || c == '\r' || c == '\t') continue;
        if (c < 0x20 || c > 0x7E) {
            nonPrintable++;
        }
    }
    double ratio = static_cast<double>(nonPrintable) / static_cast<double>(data.size());
    return ratio > 0.05; // 5% Schwellwert
}

void InputHandler::handlePipedBinaryUpload(const std::vector<char>& data, const std::string& targetName) {
    std::string sanitizedName = fs::path(targetName).filename().string();
    if (sanitizedName.empty()) {
        m_monitor.logMessage("[Input] Ungueltiger Dateiname fuer Pipe-Upload.");
        return;
    }

    fs::create_directories("InputOrdner");
    std::string fullPath = "InputOrdner/" + sanitizedName;

    std::ofstream out(fullPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        m_monitor.logMessage("[Input] Konnte Pipe-Upload-Datei nicht oeffnen: " + fullPath);
        return;
    }

    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();

    m_monitor.logMessage("[Input] Pipe-Upload gespeichert: " + fullPath + " (" + std::to_string(data.size()) + " Bytes)" );
    m_msgLayer.sendFile(fullPath);
}

void InputHandler::inputLoop() {
    std::string line;
    
    // Prüfen, ob stdin eine Pipe ist (nicht interaktiv)
    bool wasPiped = !isatty(STDIN_FILENO);
    
    if (wasPiped) {
        m_monitor.logMessage("[Input] Pipe erkannt - lese Pipe-Eingaben...");

        // Gesamten Pipe-Inhalt lesen
        std::vector<char> data((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());

        if (data.empty()) {
            m_monitor.logMessage("[Input] Pipe-Upload enthielt keine Daten.");
            return;
        }

        bool binary = isBinaryData(data);
        if (binary) {
            const std::string targetName = m_pipeUploadFilename.value_or("stdin.bin");
            handlePipedBinaryUpload(data, targetName);
        } else {
            // Als Textzeilen senden
            std::string text(data.begin(), data.end());
            std::istringstream iss(text);
            while (m_running && std::getline(iss, line)) {
                processLine(line);
            }
        }

        m_monitor.logMessage("[Input] Pipe beendet.");
        return; // non-interaktiv nach Pipe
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
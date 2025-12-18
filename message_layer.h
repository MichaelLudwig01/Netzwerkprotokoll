#ifndef MESSAGE_LAYER_H
#define MESSAGE_LAYER_H

#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <map>
#include <queue>
#include "transfer_layer.h"
#include "monitor.h"

class MessageLayer {
private:
    TransferLayer& m_transfer;
    Monitor& m_monitor;

    // --- Empfangs-Status ---
    std::vector<uint8_t> m_rxBuffer;
    bool m_isReceivingFrame = false;
    
    // Für Datei-Empfang
    std::ofstream m_fileOutStream;
    bool m_receivingFileMode = false;
    std::string m_currentFileName;

    // --- Fortschrittsanzeige ---
    size_t m_totalFileSize = 0;
    size_t m_currentBytesReceived = 0;
    int m_lastPercentLogged = -1;
    size_t m_rxPacketCount = 0;

    // --- ARQ mit Paket-IDs ---
    std::map<uint8_t, std::string> m_sentChunks;     // Gespeicherte Chunks: ID -> Daten
    std::queue<uint8_t> m_resendRequests;            // Queue mit IDs die erneut gesendet werden sollen
    uint8_t m_expectedPacketId = 1;                  // Erwartete nächste Paket-ID beim Empfang
    std::map<uint8_t, std::string> m_receivedChunks; // Empfangene Chunks (für Reihenfolge)
    
    // --- Warte-Modus für fehlende Pakete ---
    bool m_waitingForResend = false;                 // Warten wir auf erneut gesendete Pakete?
    size_t m_expectedTotalPackets = 0;               // Wie viele Pakete erwarten wir insgesamt?
    int m_resendWaitCycles = 0;                      // Zähler für Retry
    int m_noPacketCycles = 0;                        // Zähler für "keine Pakete empfangen"
    
    void finalizeFileWrite();                        // Schreibt Datei wenn komplett
    void requestFileEndResend();                     // Fordert FILE_END erneut an

    // --- Sende-Status ---
    std::string m_lastSentPayload; 
    uint8_t m_lastSentType;
    uint8_t m_sentTotalPackets = 0;                  // Anzahl gesendeter Pakete (für FILE_END resend)       

    void sendFrameRaw(const std::vector<uint8_t>& frame);
    size_t calculateTotalPackets(size_t fileSize);
    void processResendRequests();  // Verarbeitet Wiederholungsanforderungen

public:
    MessageLayer(TransferLayer& transfer, Monitor& monitor);

    void sendMessage(const std::string& msg);
    void sendFile(const std::string& filepath);
    bool update(std::string& outMessage);
};

#endif
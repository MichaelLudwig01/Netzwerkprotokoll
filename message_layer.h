#ifndef MESSAGE_LAYER_H
#define MESSAGE_LAYER_H

#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <map>
#include <set>
#include <queue>
#include <deque>
#include "transfer_layer.h"
#include "monitor.h"

// Struktur für Pakete in der Sende-Queue
struct SendPacket {
    std::vector<uint8_t> frame;    // Das fertige Frame (mit Header, Checksumme etc.)
    bool highPriority;              // true = Resend-Paket (wird bevorzugt)
    std::string description;        // Für Logging (z.B. "Paket #3" oder "FILE_END")
};

class MessageLayer {
private:
    TransferLayer& m_transfer;
    Monitor& m_monitor;

    // --- SENDE-QUEUE ---
    std::deque<SendPacket> m_sendQueue;              // Queue für zu sendende Pakete
    int m_sendCycleDelay = 0;                        // Verzögerung zwischen Paketen (Zyklen)
    
    // --- SENDE-STATUS ---
    std::map<uint8_t, std::string> m_sentChunks;     // Gespeicherte Chunks für Resend: ID -> Daten
    uint8_t m_sentTotalPackets = 0;                  // Anzahl gesendeter Pakete
    
    // --- EMPFANGS-STATUS ---
    std::vector<uint8_t> m_rxBuffer;
    bool m_isReceivingFrame = false;
    
    // Datei-Empfang
    std::ofstream m_fileOutStream;
    bool m_receivingFileMode = false;                // Empfangen wir gerade eine Datei?
    bool m_waitingForResend = false;                 // Warten wir auf fehlende Pakete?
    bool m_gotFileEnd = false;                       // Haben wir FILE_END schon empfangen?
    std::string m_currentFileName;
    
    // Empfangene Daten
    std::map<uint8_t, std::string> m_receivedChunks; // Empfangene Chunks: ID -> Daten
    std::set<uint8_t> m_requestedResends;            // Pakete für die bereits RESEND_REQ gesendet wurde
    size_t m_expectedTotalPackets = 0;               // Erwartete Gesamtanzahl Pakete
    size_t m_totalFileSize = 0;                      // Erwartete Dateigröße
    size_t m_currentBytesReceived = 0;               // Bisher empfangene Bytes
    
    // Timeout-Zähler
    int m_noPacketCycles = 0;                        // Zyklen ohne neue Pakete
    int m_resendWaitCycles = 0;                      // Zyklen im Warte-Modus
    
    // Interne Methoden
    void queueFrame(const std::vector<uint8_t>& frame, bool highPriority, const std::string& desc);
    void sendFrameRaw(const std::vector<uint8_t>& frame);
    void sendFrameRawPriority(const std::vector<uint8_t>& frame);  // HIGH PRIORITY Senden
    void processSendQueue();
    size_t calculateTotalPackets(size_t fileSize);
    void finalizeFileWrite();
    void requestMissingPackets();                    // Fordert alle fehlenden Pakete an

public:
    MessageLayer(TransferLayer& transfer, Monitor& monitor);

    void sendMessage(const std::string& msg);
    void sendFile(const std::string& filepath);
    bool update(std::string& outMessage);
};

#endif
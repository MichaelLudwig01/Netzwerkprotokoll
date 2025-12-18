#ifndef MESSAGE_LAYER_H
#define MESSAGE_LAYER_H

#include <string>
#include <vector>
#include <fstream>
#include <filesystem> // NEU: Für file_size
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

    // --- NEU: Fortschrittsanzeige ---
    size_t m_totalFileSize = 0;      // Wie groß ist die Datei insgesamt?
    size_t m_currentBytesReceived = 0; // Wie viel haben wir schon?
    int m_lastPercentLogged = -1;    // Damit wir nicht spammen (nur bei Änderung loggen)
    size_t m_rxPacketCount = 0;
    // --------------------------------

    // --- Sende-Status (ARQ) ---
    std::string m_lastSentPayload; 
    uint8_t m_lastSentType;       

    void sendFrameRaw(const std::vector<uint8_t>& frame);
    size_t calculateTotalPackets(size_t fileSize);

public:
    MessageLayer(TransferLayer& transfer, Monitor& monitor);

    void sendMessage(const std::string& msg);
    void sendFile(const std::string& filepath);
    bool update(std::string& outMessage);
};

#endif
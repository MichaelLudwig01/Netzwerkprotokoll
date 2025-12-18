#include "message_layer.h"
#include "protocol.h"
#include <thread>
#include <chrono>
#include <iostream>
#include <algorithm>
#include <filesystem>

// Konfiguration
const size_t CHUNK_SIZE = 200; 

MessageLayer::MessageLayer(TransferLayer& transfer, Monitor& monitor)
    : m_transfer(transfer), m_monitor(monitor) {
}

void MessageLayer::sendFrameRaw(const std::vector<uint8_t>& frame) {
    for (uint8_t byte : frame) {
        m_transfer.sendByte(byte);
        // Kleine Pause für Signalstabilität
        //std::this_thread::sleep_for(std::chrono::microseconds(600)); 
    }
}

// --------------------------------------------------------------------------
// SENDEN
// --------------------------------------------------------------------------
void MessageLayer::sendMessage(const std::string& msg) {
    if (msg.length() > 255) {
        m_monitor.logMessage("[Error] Nachricht zu lang (>255).");
        return;
    }
    m_lastSentPayload = msg;
    m_lastSentType = TYPE_TEXT;
    m_monitor.logSendString("[TX] Msg: " + msg);
    sendFrameRaw(Protocol::packMessage(msg, TYPE_TEXT));
}

void MessageLayer::sendFile(const std::string& filepath) {
    std::ifstream file(filepath, std::ios::binary);
    if (!file.is_open()) {
        m_monitor.logMessage("[Error] Datei nicht gefunden: " + filepath);
        return;
    }

    // Dateigröße ermitteln
    size_t fileSize = 0;
    try { 
        fileSize = std::filesystem::file_size(filepath); 
    } catch (...) {
        m_monitor.logMessage("[Warnung] Dateigröße konnte nicht gelesen werden (setze auf 0).");
        fileSize = 0;
    }

    std::string filenameOnly = filepath.substr(filepath.find_last_of("/\\") + 1);
    
    // Header senden (Dateiname | Größe)
    std::string headerPayload = filenameOnly + "|" + std::to_string(fileSize);
    m_monitor.logMessage("[FileTX] Start: " + filenameOnly + " Size: " + std::to_string(fileSize));
    
    m_lastSentPayload = headerPayload;
    m_lastSentType = TYPE_FILE_START;
    sendFrameRaw(Protocol::packMessage(headerPayload, TYPE_FILE_START));
    
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    char buffer[CHUNK_SIZE];
    int packetCounter = 0; // <--- NEU: Lokaler Zähler für den Sender

    while (true) {
        file.read(buffer, CHUNK_SIZE);
        std::streamsize bytesRead = file.gcount();
        if (bytesRead <= 0) break; 

        packetCounter++; // Paket zählen
        std::string chunk(buffer, bytesRead);
        
        m_lastSentPayload = chunk;
        m_lastSentType = TYPE_FILE_CHUNK;
        
        sendFrameRaw(Protocol::packMessage(chunk, TYPE_FILE_CHUNK));
        
        // Log update (nur jedes 5. Paket, damit die Konsole nicht explodiert, oder bei jedem wenn du willst)
        // \r sorgt dafür, dass die Zeile überschrieben wird (in manchen Terminals)
        if (packetCounter % 1 == 0) { // Hier auf % 10 oder % 5 ändern, wenn es zu schnell scrollt
            m_monitor.logMessage("[FileTX] Sende Paket Nr: " + std::to_string(packetCounter));
        }

        // --- Dein NAK-Fix (behalten wir bei!) ---
        for(int i = 0; i < 5; i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); 
            uint8_t incByte;
            while (m_transfer.receiveByte(incByte)) {
                if (incByte == CHAR_NAK) {
                    m_monitor.logMessage("[FileTX] NAK bei Paket " + std::to_string(packetCounter) + "! Wiederhole...");
                    sendFrameRaw(Protocol::packMessage(m_lastSentPayload, m_lastSentType));
                    i = 0; 
                }
            }
        }
    }

    m_lastSentPayload = "";
    m_lastSentType = TYPE_FILE_END;
    sendFrameRaw(Protocol::packMessage("", TYPE_FILE_END));
    m_monitor.logMessage("[FileTX] Übertragung abgeschlossen. Total Pakete: " + std::to_string(packetCounter));
}

// --------------------------------------------------------------------------
// EMPFANGEN (Die "Intelligente" Anzeige)
// --------------------------------------------------------------------------
bool MessageLayer::update(std::string& outMessage) {
    uint8_t receivedByte;

    while (m_transfer.receiveByte(receivedByte)) {
        
        if (!m_isReceivingFrame) {
            if (receivedByte == CHAR_SOH) {
                m_isReceivingFrame = true;
                m_rxBuffer.clear();
                m_rxBuffer.push_back(receivedByte);
            }
            else if (receivedByte == CHAR_NAK) {
                auto frame = Protocol::packMessage(m_lastSentPayload, m_lastSentType);
                sendFrameRaw(frame);
            }
            continue; 
        }

        m_rxBuffer.push_back(receivedByte);

        if (m_rxBuffer.size() >= 2) {
            uint8_t payloadLen = m_rxBuffer[1];
            size_t totalExpectedSize = payloadLen + 6;

            if (m_rxBuffer.size() >= totalExpectedSize) {
                m_isReceivingFrame = false; 

                if (m_rxBuffer.back() == CHAR_ETX) {
                    DecodedMessage decoded;
                    if (Protocol::unpackMessage(m_rxBuffer, decoded)) {
                         
                         switch(decoded.type) {
                            case TYPE_TEXT:
                                m_monitor.logRecvString(" << " + decoded.payload);
                                outMessage = decoded.payload;
                                return true;

                            case TYPE_FILE_START:
                                {
                                    std::string p = decoded.payload;
                                    size_t sep = p.find('|');
                                    std::string name = (sep != std::string::npos) ? p.substr(0, sep) : "unbekannt.bin";
                                    std::string sizeS = (sep != std::string::npos) ? p.substr(sep+1) : "0";
                                    
                                    try { m_totalFileSize = std::stoull(sizeS); } catch(...) { m_totalFileSize=0; }
                                    
                                    m_currentFileName = "AusgabeOrdner/" + name;
                                    
                                    // Reset Stream
                                    if (m_fileOutStream.is_open()) m_fileOutStream.close();
                                    m_fileOutStream.clear();
                                    m_fileOutStream.open(m_currentFileName, std::ios::binary);
                                    
                                    // Reset Counters
                                    m_receivingFileMode = true;
                                    m_currentBytesReceived = 0;
                                    m_rxPacketCount = 0;    // <--- Reset Paket Zähler
                                    m_lastPercentLogged = -1;

                                    m_monitor.logMessage("[FileRX] Start: " + name + " (Total: " + sizeS + " Bytes)");
                                }
                                break;

                            case TYPE_FILE_CHUNK:
                                if (m_receivingFileMode && m_fileOutStream.is_open()) {
                                    m_fileOutStream.write(decoded.payload.c_str(), decoded.payload.size());
                                    
                                    m_currentBytesReceived += decoded.payload.size();
                                    m_rxPacketCount++; // <--- Paket zählen

                                    // --- Fortschrittsanzeige ---
                                    int percent = 0;
                                    if (m_totalFileSize > 0) {
                                        percent = (int)((m_currentBytesReceived * 100) / m_totalFileSize);
                                    }

                                    // Nur Loggen wenn sich % ändert (alle 10%) ODER jedes 5. Paket anzeigen
                                    // Ich mache hier mal eine Anzeige pro Paket, damit du siehst, dass es läuft:
                                    m_monitor.logMessage("[FileRX] Pkt " + std::to_string(m_rxPacketCount) + 
                                                         " | " + std::to_string(m_currentBytesReceived) + " bytes (" + 
                                                         std::to_string(percent) + "%)");
                                }
                                break;

                            case TYPE_FILE_END:
                                if (m_receivingFileMode) {
                                    m_fileOutStream.close();
                                    m_receivingFileMode = false;
                                    m_monitor.logMessage("[FileRX] FERTIG! Empfangen: " + std::to_string(m_rxPacketCount) + " Pakete.");
                                }
                                break;
                         }
                    } else {
                        m_transfer.sendByte(CHAR_NAK);
                    }
                } else {
                    m_transfer.sendByte(CHAR_NAK);
                }
            }
        }
    }
    return false;
}
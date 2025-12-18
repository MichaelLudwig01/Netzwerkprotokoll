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
    }
}

// Berechnet die totale Paketanzahl basierend auf Dateigröße
size_t MessageLayer::calculateTotalPackets(size_t fileSize) {
    if (fileSize == 0) return 0;
    return (fileSize + CHUNK_SIZE - 1) / CHUNK_SIZE; // Aufrunden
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
    size_t totalPackets = calculateTotalPackets(fileSize);
    
    // Header senden (Dateiname | Größe)
    std::string headerPayload = filenameOnly + "|" + std::to_string(fileSize);
    m_monitor.logMessage("[FileTX] Start: " + filenameOnly + " (" + std::to_string(fileSize) + " Bytes, ~" + std::to_string(totalPackets) + " Pakete)");
    
    m_lastSentPayload = headerPayload;
    m_lastSentType = TYPE_FILE_START;
    sendFrameRaw(Protocol::packMessage(headerPayload, TYPE_FILE_START));
    
    // Kurze Pause nach Header (keine ARQ-Retries mehr, vereinfacht das Protokoll)
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    char buffer[CHUNK_SIZE];
    size_t packetCounter = 0;
    size_t bytesSent = 0;

    while (true) {
        file.read(buffer, CHUNK_SIZE);
        std::streamsize bytesRead = file.gcount();
        if (bytesRead <= 0) break; 

        packetCounter++;
        bytesSent += bytesRead;
        std::string chunk(buffer, bytesRead);
        
        m_lastSentPayload = chunk;
        m_lastSentType = TYPE_FILE_CHUNK;
        
        sendFrameRaw(Protocol::packMessage(chunk, TYPE_FILE_CHUNK));
        
        // Fortschrittsanzeige für jedes Paket
        int percent = (fileSize > 0) ? (int)((bytesSent * 100) / fileSize) : 100;
        m_monitor.logMessage("[FileTX] Paket " + std::to_string(packetCounter) + "/" + 
                             std::to_string(totalPackets) + " | " + std::to_string(bytesSent) + "/" +
                             std::to_string(fileSize) + " Bytes (" + std::to_string(percent) + "%)");

        // Kurze Pause zwischen Chunks für Stabilität
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    // Ende-Paket senden
    m_lastSentPayload = "";
    m_lastSentType = TYPE_FILE_END;
    sendFrameRaw(Protocol::packMessage("", TYPE_FILE_END));
    
    m_monitor.logMessage("[FileTX] FERTIG! Gesendet: " + std::to_string(packetCounter) + " Pakete, " + 
                         std::to_string(bytesSent) + " Bytes");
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
            // NAK-Handling entfernt - vereinfacht Protokoll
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
                                    
                                    try { m_totalFileSize = std::stoull(sizeS); } catch(...) { m_totalFileSize = 0; }
                                    
                                    m_currentFileName = "AusgabeOrdner/" + name;
                                    
                                    // Reset Stream - sicher schließen falls noch offen
                                    if (m_fileOutStream.is_open()) {
                                        m_fileOutStream.flush();
                                        m_fileOutStream.close();
                                    }
                                    m_fileOutStream.clear();
                                    m_fileOutStream.open(m_currentFileName, std::ios::binary | std::ios::trunc);
                                    
                                    if (!m_fileOutStream.is_open()) {
                                        m_monitor.logMessage("[FileRX] FEHLER: Kann Datei nicht öffnen: " + m_currentFileName);
                                        m_receivingFileMode = false;
                                        break;
                                    }
                                    
                                    // Reset Counters
                                    m_receivingFileMode = true;
                                    m_currentBytesReceived = 0;
                                    m_rxPacketCount = 0;
                                    m_lastPercentLogged = -1;
                                    
                                    size_t expectedPackets = calculateTotalPackets(m_totalFileSize);
                                    m_monitor.logMessage("[FileRX] Start: " + name + " (" + sizeS + " Bytes, ~" + 
                                                        std::to_string(expectedPackets) + " Pakete erwartet)");
                                }
                                break;

                            case TYPE_FILE_CHUNK:
                                if (m_receivingFileMode && m_fileOutStream.is_open()) {
                                    // Schreibe Daten direkt in die Datei
                                    m_fileOutStream.write(decoded.payload.data(), decoded.payload.size());
                                    
                                    // Flush alle 10 Pakete für Sicherheit
                                    m_rxPacketCount++;
                                    m_currentBytesReceived += decoded.payload.size();
                                    
                                    if (m_rxPacketCount % 10 == 0) {
                                        m_fileOutStream.flush();
                                    }

                                    // Fortschrittsanzeige für jedes Paket
                                    int percent = 0;
                                    if (m_totalFileSize > 0) {
                                        percent = (int)((m_currentBytesReceived * 100) / m_totalFileSize);
                                    }

                                    size_t expectedPackets = calculateTotalPackets(m_totalFileSize);
                                    m_monitor.logMessage("[FileRX] Paket " + std::to_string(m_rxPacketCount) + "/" + 
                                                        std::to_string(expectedPackets) + " | " + 
                                                        std::to_string(m_currentBytesReceived) + "/" + 
                                                        std::to_string(m_totalFileSize) + " Bytes (" + 
                                                        std::to_string(percent) + "%)");
                                }
                                break;

                            case TYPE_FILE_END:
                                if (m_receivingFileMode) {
                                    // Wichtig: Flush und Close für vollständige Datei
                                    if (m_fileOutStream.is_open()) {
                                        m_fileOutStream.flush();
                                        m_fileOutStream.close();
                                    }
                                    m_receivingFileMode = false;
                                    
                                    m_monitor.logMessage("[FileRX] FERTIG! Empfangen: " + std::to_string(m_rxPacketCount) + 
                                                        " Pakete, " + std::to_string(m_currentBytesReceived) + " Bytes");
                                    m_monitor.logMessage("[FileRX] Gespeichert in: " + m_currentFileName);
                                }
                                break;
                         }
                    } else {
                        // Fehler beim Dekodieren - Frame verwerfen, kein NAK senden
                        m_monitor.logMessage("[RX] Checksummen-Fehler, Frame verworfen");
                    }
                } else {
                    // Kein ETX am Ende - Frame verwerfen
                    m_monitor.logMessage("[RX] Ungültiges Frame-Ende, verworfen");
                }
            }
        }
    }
    return false;
}
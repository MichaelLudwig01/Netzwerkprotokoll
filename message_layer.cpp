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

    size_t fileSize = 0;
    try { fileSize = std::filesystem::file_size(filepath); } catch (...) {}

    std::string filenameOnly = filepath.substr(filepath.find_last_of("/\\") + 1);
    std::string headerPayload = filenameOnly + "|" + std::to_string(fileSize);

    m_monitor.logMessage("[FileTX] Start: " + filenameOnly + " (" + std::to_string(fileSize) + " Bytes)");
    
    m_lastSentPayload = headerPayload;
    m_lastSentType = TYPE_FILE_START;
    sendFrameRaw(Protocol::packMessage(headerPayload, TYPE_FILE_START));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    char buffer[CHUNK_SIZE];
    while (file.read(buffer, CHUNK_SIZE) || file.gcount() > 0) {
        std::string chunk(buffer, file.gcount());
        m_lastSentPayload = chunk;
        m_lastSentType = TYPE_FILE_CHUNK;
        sendFrameRaw(Protocol::packMessage(chunk, TYPE_FILE_CHUNK));
        std::this_thread::sleep_for(std::chrono::milliseconds(20)); 
    }

    m_lastSentPayload = "";
    m_lastSentType = TYPE_FILE_END;
    sendFrameRaw(Protocol::packMessage("", TYPE_FILE_END));
    m_monitor.logMessage("[FileTX] Fertig.");
}

// --------------------------------------------------------------------------
// EMPFANGEN (Die "Intelligente" Anzeige)
// --------------------------------------------------------------------------
bool MessageLayer::update(std::string& outMessage) {
    uint8_t receivedByte;

    while (m_transfer.receiveByte(receivedByte)) {
        
        if (receivedByte == CHAR_NAK) {
            auto frame = Protocol::packMessage(m_lastSentPayload, m_lastSentType);
            sendFrameRaw(frame);
            continue;
        }

        if (receivedByte == CHAR_SOH) {
            m_isReceivingFrame = true;
            m_rxBuffer.clear();
            m_rxBuffer.push_back(receivedByte);
        }
        else if (m_isReceivingFrame) {
            m_rxBuffer.push_back(receivedByte);

            if (receivedByte == CHAR_ETX) {
                m_isReceivingFrame = false;
                
                DecodedMessage decoded;
                if (Protocol::unpackMessage(m_rxBuffer, decoded)) {
                    
                    switch(decoded.type) {
                        case TYPE_TEXT:
                            m_monitor.logRecvString(" << " + decoded.payload);
                            outMessage = decoded.payload;
                            return true;

                        case TYPE_FILE_START: {
                            std::string p = decoded.payload;
                            size_t sep = p.find('|');
                            std::string name = (sep != std::string::npos) ? p.substr(0, sep) : p;
                            std::string sizeS = (sep != std::string::npos) ? p.substr(sep+1) : "0";
                            
                            try { m_totalFileSize = std::stoull(sizeS); } catch(...) { m_totalFileSize=0; }
                            
                            m_currentFileName = "AusgabeOrdner/" + name;
                            m_fileOutStream.open(m_currentFileName, std::ios::binary);
                            m_receivingFileMode = true;
                            m_currentBytesReceived = 0;
                            m_lastPercentLogged = -1;
                            
                            m_monitor.logMessage("[FileRX] Start Download: " + name);
                            break;
                        }

                        case TYPE_FILE_CHUNK:
                            if (m_receivingFileMode && m_fileOutStream.is_open()) {
                                m_fileOutStream.write(decoded.payload.c_str(), decoded.payload.size());
                                m_currentBytesReceived += decoded.payload.size();

                                if (m_totalFileSize > 0) {
                                    int percent = (int)((m_currentBytesReceived * 100) / m_totalFileSize);
                                    
                                    bool showLog = false;

                                    // FALL A: Kleine Datei (< 5000 Byte) -> Immer loggen!
                                    if (m_totalFileSize < 5000) {
                                        showLog = true;
                                    }
                                    // FALL B: Große Datei -> Nur bei neuem % loggen
                                    else if (percent > m_lastPercentLogged) {
                                        showLog = true;
                                    }
                                    // FALL C: Fertig -> Immer loggen
                                    else if (percent == 100 && m_lastPercentLogged != 100) {
                                        showLog = true;
                                    }

                                    if (showLog) {
                                        // String formatieren
                                        std::string msg;
                                        if (m_totalFileSize < 5000) {
                                            // Bei kleinen Dateien Bytes anzeigen
                                            msg = "[FileRX] " + std::to_string(percent) + "% (" 
                                                + std::to_string(m_currentBytesReceived) + "/" + std::to_string(m_totalFileSize) + ")";
                                        } else {
                                            // Bei großen Dateien nur Prozent (sauberer)
                                            msg = "[FileRX] Lade... " + std::to_string(percent) + "%";
                                        }

                                        m_monitor.logMessage(msg);
                                        m_lastPercentLogged = percent;
                                    }
                                } 
                                // Fallback (Keine Größe bekannt)
                                else if (m_currentBytesReceived % 1000 < 250) {
                                     m_monitor.logMessage("[FileRX] Bytes: " + std::to_string(m_currentBytesReceived));
                                }
                            }
                            break;

                        case TYPE_FILE_END:
                            if (m_receivingFileMode) {
                                m_fileOutStream.close();
                                m_receivingFileMode = false;
                                m_monitor.logMessage("[FileRX] Download beendet.");
                            }
                            break;
                    }
                } else {
                    m_transfer.sendByte(CHAR_NAK);
                }
            }
        }
    }
    return false;
}
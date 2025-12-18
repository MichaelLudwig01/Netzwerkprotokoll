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

// Verarbeitet Wiederholungsanforderungen am Ende des Sendens
void MessageLayer::processResendRequests() {
    int resendCount = 0;
    const int MAX_RESENDS = 50;
    
    while (!m_resendRequests.empty() && resendCount < MAX_RESENDS) {
        uint8_t requestedId = m_resendRequests.front();
        m_resendRequests.pop();
        
        auto it = m_sentChunks.find(requestedId);
        if (it != m_sentChunks.end()) {
            resendCount++;
            m_monitor.logMessage("[ARQ] Sende Paket #" + std::to_string(requestedId) + " erneut...");
            
            // Paket mit ID im Payload: ID als erstes Byte
            std::string payload;
            payload += static_cast<char>(requestedId);
            payload += it->second;
            
            sendFrameRaw(Protocol::packMessage(payload, TYPE_FILE_CHUNK));
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }
    
    if (resendCount > 0) {
        m_monitor.logMessage("[ARQ] " + std::to_string(resendCount) + " Pakete erneut gesendet.");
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
    size_t totalPackets = calculateTotalPackets(fileSize);
    
    // Reset für neue Übertragung
    m_sentChunks.clear();
    
    // Header senden (Dateiname | Größe)
    std::string headerPayload = filenameOnly + "|" + std::to_string(fileSize);
    m_monitor.logMessage("[FileTX] Start: " + filenameOnly + " (" + std::to_string(fileSize) + " Bytes, ~" + std::to_string(totalPackets) + " Pakete)");
    
    m_lastSentPayload = headerPayload;
    m_lastSentType = TYPE_FILE_START;
    sendFrameRaw(Protocol::packMessage(headerPayload, TYPE_FILE_START));
    
    // Pause nach Header damit Empfänger bereit ist
    std::this_thread::sleep_for(std::chrono::milliseconds(30));

    char buffer[CHUNK_SIZE];
    uint8_t packetId = 1;  // Paket-IDs starten bei 1
    size_t bytesSent = 0;

    while (true) {
        file.read(buffer, CHUNK_SIZE);
        std::streamsize bytesRead = file.gcount();
        if (bytesRead <= 0) break; 

        bytesSent += bytesRead;
        std::string chunkData(buffer, bytesRead);
        
        // Chunk speichern für mögliche Wiederholung
        m_sentChunks[packetId] = chunkData;
        
        // Payload: ID (1 Byte) + Daten
        std::string payload;
        payload += static_cast<char>(packetId);
        payload += chunkData;
        
        m_lastSentPayload = payload;
        m_lastSentType = TYPE_FILE_CHUNK;
        
        // Sende Paket
        sendFrameRaw(Protocol::packMessage(payload, TYPE_FILE_CHUNK));
        
        // Fortschrittsanzeige
        int percent = (fileSize > 0) ? (int)((bytesSent * 100) / fileSize) : 100;
        m_monitor.logMessage("[FileTX] Paket #" + std::to_string(packetId) + " (" + std::to_string(packetId) + "/" + 
                             std::to_string(totalPackets) + ") | " + std::to_string(bytesSent) + "/" +
                             std::to_string(fileSize) + " Bytes (" + std::to_string(percent) + "%)");
        
        packetId++;
        
        // Pause zwischen Paketen für Stabilität
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }

    // Pause vor Ende-Paket
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    
    // Ende-Paket senden
    m_lastSentPayload = "";
    m_lastSentType = TYPE_FILE_END;
    sendFrameRaw(Protocol::packMessage("", TYPE_FILE_END));
    
    m_monitor.logMessage("[FileTX] Erste Runde fertig. " + std::to_string(packetId - 1) + " Pakete gesendet.");
    m_monitor.logMessage("[FileTX] FERTIG! Gesendet: " + std::to_string(bytesSent) + " Bytes");
    
    // HINWEIS: m_sentChunks werden NICHT geleert!
    // Resend-Anforderungen werden in update() sofort verarbeitet
}

// --------------------------------------------------------------------------
// EMPFANGEN
// --------------------------------------------------------------------------

// Schreibt die Datei wenn alle Pakete komplett sind
void MessageLayer::finalizeFileWrite() {
    // Öffne Datei falls noch nicht offen (im Warte-Modus wurde sie geschlossen)
    if (!m_fileOutStream.is_open()) {
        m_fileOutStream.clear();
        m_fileOutStream.open(m_currentFileName, std::ios::binary | std::ios::trunc);
        if (!m_fileOutStream.is_open()) {
            m_monitor.logMessage("[FileRX] FEHLER: Kann Datei nicht öffnen!");
            m_receivingFileMode = false;
            m_waitingForResend = false;
            m_receivedChunks.clear();
            return;
        }
    }
    
    m_monitor.logMessage("[FileRX] === SCHREIBE DATEI ===");
    m_monitor.logMessage("[FileRX] " + std::to_string(m_receivedChunks.size()) + "/" + 
                        std::to_string(m_expectedTotalPackets) + " Pakete vorhanden");
    
    size_t totalWritten = 0;
    // Schreibe in korrekter Reihenfolge (std::map ist nach Key sortiert)
    for (auto& pair : m_receivedChunks) {
        m_fileOutStream.write(pair.second.data(), pair.second.size());
        totalWritten += pair.second.size();
    }
    
    // Flush und Close
    m_fileOutStream.flush();
    m_fileOutStream.close();
    
    m_receivingFileMode = false;
    m_waitingForResend = false;
    
    if (m_receivedChunks.size() >= m_expectedTotalPackets) {
        m_monitor.logMessage("[FileRX] FERTIG! Alle " + std::to_string(m_receivedChunks.size()) + 
                            " Pakete empfangen, " + std::to_string(totalWritten) + " Bytes");
    } else {
        m_monitor.logMessage("[FileRX] UNVOLLSTÄNDIG! Nur " + std::to_string(m_receivedChunks.size()) + 
                            "/" + std::to_string(m_expectedTotalPackets) + " Pakete, " + 
                            std::to_string(totalWritten) + " Bytes");
    }
    m_monitor.logMessage("[FileRX] Gespeichert in: " + m_currentFileName);
    
    // Cleanup
    m_receivedChunks.clear();
}

bool MessageLayer::update(std::string& outMessage) {
    uint8_t receivedByte;

    while (m_transfer.receiveByte(receivedByte)) {
        
        if (!m_isReceivingFrame) {
            if (receivedByte == CHAR_SOH) {
                m_isReceivingFrame = true;
                m_rxBuffer.clear();
                m_rxBuffer.push_back(receivedByte);
            }
            // Andere Bytes ignorieren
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
                                    
                                    // Reset Stream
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
                                    
                                    // Reset Counters und ARQ-Status
                                    m_receivingFileMode = true;
                                    m_waitingForResend = false;
                                    m_currentBytesReceived = 0;
                                    m_rxPacketCount = 0;
                                    m_lastPercentLogged = -1;
                                    m_expectedPacketId = 1;
                                    m_receivedChunks.clear();
                                    m_expectedTotalPackets = calculateTotalPackets(m_totalFileSize);
                                    m_resendWaitCycles = 0;
                                    
                                    m_monitor.logMessage("[FileRX] Start: " + name + " (" + sizeS + " Bytes, ~" + 
                                                        std::to_string(m_expectedTotalPackets) + " Pakete erwartet)");
                                }
                                break;

                            case TYPE_FILE_CHUNK:
                                // Chunks werden auch im Warte-Modus akzeptiert (das sind die erneut gesendeten!)
                                if ((m_receivingFileMode || m_waitingForResend) && decoded.payload.size() > 1) {
                                    // Erstes Byte ist die Paket-ID
                                    uint8_t packetId = static_cast<uint8_t>(decoded.payload[0]);
                                    std::string chunkData = decoded.payload.substr(1);
                                    
                                    // Nur speichern wenn noch nicht vorhanden (verhindert Duplikate)
                                    if (m_receivedChunks.find(packetId) == m_receivedChunks.end()) {
                                        m_receivedChunks[packetId] = chunkData;
                                        m_rxPacketCount++;
                                        m_currentBytesReceived += chunkData.size();
                                        
                                        // WICHTIG: Timeout zurücksetzen wenn neues Paket kommt!
                                        m_resendWaitCycles = 0;
                                        
                                        // Fortschrittsanzeige
                                        int percent = 0;
                                        if (m_totalFileSize > 0) {
                                            percent = (int)((m_currentBytesReceived * 100) / m_totalFileSize);
                                        }
                                        
                                        std::string prefix = m_waitingForResend ? "[ARQ-RX]" : "[FileRX]";
                                        m_monitor.logMessage(prefix + " Paket #" + std::to_string(packetId) + " (" + 
                                                            std::to_string(m_receivedChunks.size()) + "/" + 
                                                            std::to_string(m_expectedTotalPackets) + ") | " + 
                                                            std::to_string(m_currentBytesReceived) + "/" + 
                                                            std::to_string(m_totalFileSize) + " Bytes (" + 
                                                            std::to_string(percent) + "%)");
                                        
                                        // Wenn wir im Warte-Modus sind und jetzt alle Pakete haben -> Finalisieren!
                                        if (m_waitingForResend && m_receivedChunks.size() >= m_expectedTotalPackets) {
                                            finalizeFileWrite();
                                        }
                                    } else {
                                        m_monitor.logMessage("[ARQ-RX] Paket #" + std::to_string(packetId) + " (Duplikat, ignoriert)");
                                    }
                                }
                                break;

                            case TYPE_FILE_END:
                                if (m_receivingFileMode) {
                                    m_monitor.logMessage("[FileRX] FILE_END empfangen. Prüfe Vollständigkeit...");
                                    
                                    // Prüfe auf fehlende Pakete
                                    if (m_receivedChunks.size() >= m_expectedTotalPackets) {
                                        // Alles komplett! Sofort schreiben.
                                        finalizeFileWrite();
                                    } else {
                                        // Pakete fehlen! In Warte-Modus gehen.
                                        size_t missing = m_expectedTotalPackets - m_receivedChunks.size();
                                        m_monitor.logMessage("[FileRX] WARNUNG: " + std::to_string(missing) + " Pakete fehlen!");
                                        
                                        // Sende Anforderungen für fehlende Pakete
                                        int requestsSent = 0;
                                        for (uint8_t id = 1; id <= m_expectedTotalPackets && id > 0; id++) {
                                            if (m_receivedChunks.find(id) == m_receivedChunks.end()) {
                                                m_monitor.logMessage("[ARQ] Fordere Paket #" + std::to_string(id) + " an...");
                                                std::string reqPayload;
                                                reqPayload += static_cast<char>(id);
                                                sendFrameRaw(Protocol::packMessage(reqPayload, TYPE_RESEND_REQ));
                                                requestsSent++;
                                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                                            }
                                        }
                                        
                                        // In Warte-Modus wechseln
                                        m_waitingForResend = true;
                                        m_receivingFileMode = false; // Normaler Modus aus
                                        m_resendWaitCycles = 0;
                                        
                                        m_monitor.logMessage("[ARQ] Warte auf " + std::to_string(requestsSent) + " fehlende Pakete...");
                                    }
                                }
                                break;
                                
                            case TYPE_RESEND_REQ:
                                // Anforderung ein Paket erneut zu senden - SOFORT verarbeiten!
                                if (decoded.payload.size() >= 1) {
                                    uint8_t requestedId = static_cast<uint8_t>(decoded.payload[0]);
                                    m_monitor.logMessage("[ARQ] Empfangen: Anforderung für Paket #" + std::to_string(requestedId));
                                    
                                    // Sofort senden wenn wir das Paket haben!
                                    auto it = m_sentChunks.find(requestedId);
                                    if (it != m_sentChunks.end()) {
                                        // Kurze Pause damit Empfänger sich synchronisieren kann
                                        std::this_thread::sleep_for(std::chrono::milliseconds(50));
                                        
                                        m_monitor.logMessage("[ARQ] Sende Paket #" + std::to_string(requestedId) + " erneut...");
                                        std::string payload;
                                        payload += static_cast<char>(requestedId);
                                        payload += it->second;
                                        sendFrameRaw(Protocol::packMessage(payload, TYPE_FILE_CHUNK));
                                        
                                        // Pause nach dem Senden
                                        std::this_thread::sleep_for(std::chrono::milliseconds(30));
                                        m_monitor.logMessage("[ARQ] Paket #" + std::to_string(requestedId) + " gesendet!");
                                    } else {
                                        m_monitor.logMessage("[ARQ] FEHLER: Paket #" + std::to_string(requestedId) + " nicht mehr vorhanden!");
                                    }
                                }
                                break;
                         }
                    } else {
                        // Checksummen-Fehler - Paket verworfen, Frame-Parser zurücksetzen
                        m_monitor.logMessage("[RX] Checksummen-Fehler! Paket verworfen.");
                        m_rxBuffer.clear();
                        m_isReceivingFrame = false;
                    }
                } else {
                    // Kein ETX am Ende - Frame-Parser zurücksetzen für nächsten Versuch
                    m_monitor.logMessage("[RX] Frame-Fehler! Paket verworfen.");
                    m_rxBuffer.clear();
                    m_isReceivingFrame = false;
                }
            }
        }
    }
    
    // Timeout für Warte-Modus mit periodischem Retry
    if (m_waitingForResend) {
        m_resendWaitCycles++;
        
        // Alle 3 Sekunden (30000 Zyklen à 100µs) RESEND_REQ wiederholen
        if (m_resendWaitCycles % 30000 == 0) {
            int retryNum = m_resendWaitCycles / 30000;
            m_monitor.logMessage("[ARQ] Retry #" + std::to_string(retryNum) + " - Fordere fehlende Pakete erneut an...");
            
            // Sende erneut RESEND_REQ für alle fehlenden Pakete
            for (uint8_t id = 1; id <= m_expectedTotalPackets && id > 0; id++) {
                if (m_receivedChunks.find(id) == m_receivedChunks.end()) {
                    std::string reqPayload;
                    reqPayload += static_cast<char>(id);
                    sendFrameRaw(Protocol::packMessage(reqPayload, TYPE_RESEND_REQ));
                    m_monitor.logMessage("[ARQ] Fordere Paket #" + std::to_string(id) + " an...");
                }
            }
        }
        
        // Nach ca. 15 Sekunden (150000 Zyklen à 100µs = 5 Retries) aufgeben
        if (m_resendWaitCycles > 150000) {
            m_monitor.logMessage("[ARQ] TIMEOUT nach 5 Retries! Schreibe unvollständige Datei...");
            finalizeFileWrite();
        }
    }
    
    return false;
}

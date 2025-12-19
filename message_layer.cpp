#include "message_layer.h"
#include "protocol.h"
#include <thread>
#include <chrono>
#include <iostream>
#include <algorithm>
#include <filesystem>

// Konfiguration
const size_t CHUNK_SIZE = 200; 
const int SEND_DELAY_CYCLES = 150;  // Verzögerung zwischen Paketen (in update()-Zyklen)

MessageLayer::MessageLayer(TransferLayer& transfer, Monitor& monitor)
    : m_transfer(transfer), m_monitor(monitor) {
}

// Sendet ein Frame direkt (für sofortige Nachrichten wie Chat)
void MessageLayer::sendFrameRaw(const std::vector<uint8_t>& frame) {
    for (uint8_t byte : frame) {
        m_transfer.sendByte(byte);
    }
}

// Fügt ein Frame zur Sende-Queue hinzu
void MessageLayer::queueFrame(const std::vector<uint8_t>& frame, bool highPriority, const std::string& desc) {
    SendPacket packet;
    packet.frame = frame;
    packet.highPriority = highPriority;
    packet.description = desc;
    
    if (highPriority) {
        // High-Priority Pakete (Resends) kommen an den ANFANG der Queue
        m_sendQueue.push_front(packet);
        m_monitor.logMessage("[Queue] PRIO: " + desc + " (Queue: " + std::to_string(m_sendQueue.size()) + ")");
    } else {
        // Normale Pakete ans Ende
        m_sendQueue.push_back(packet);
    }
}

// Verarbeitet die Sende-Queue (wird in update() aufgerufen)
void MessageLayer::processSendQueue() {
    if (m_sendQueue.empty()) {
        return;
    }
    
    // Prüfe ob erstes Paket hochprioritär ist (RESEND) - dann KEIN Delay!
    bool isHighPriority = m_sendQueue.front().highPriority;
    
    // Verzögerung nur für normale Pakete
    if (!isHighPriority && m_sendCycleDelay > 0) {
        m_sendCycleDelay--;
        return;
    }
    
    // Nächstes Paket aus der Queue holen und senden
    SendPacket packet = m_sendQueue.front();
    m_sendQueue.pop_front();
    
    // Frame senden
    sendFrameRaw(packet.frame);
    
    // Logging in TX-Spalte
    m_monitor.logSendString(packet.description + " gesendet");
    
    // Verzögerung nur für normale Pakete setzen
    if (!packet.highPriority) {
        m_sendCycleDelay = SEND_DELAY_CYCLES;
    }
    
    // Status-Update wenn Queue größer
    if (m_sendQueue.size() > 0 && m_sendQueue.size() % 10 == 0) {
        m_monitor.logMessage("[Queue] Noch " + std::to_string(m_sendQueue.size()) + " Pakete...");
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
    
    // Reset für neue Übertragung
    m_sentChunks.clear();
    m_sendQueue.clear();  // Alte Queue leeren
    
    m_monitor.logMessage("[FileTX] Lade " + filenameOnly + " (" + std::to_string(fileSize) + " Bytes) in Queue...");
    
    // Header in Queue (normal priority, aber als erstes)
    std::string headerPayload = filenameOnly + "|" + std::to_string(fileSize);
    queueFrame(Protocol::packMessage(headerPayload, TYPE_FILE_START), false, "FILE_START");

    char buffer[CHUNK_SIZE];
    uint8_t packetId = 1;  // Paket-IDs starten bei 1
    size_t bytesQueued = 0;

    while (true) {
        file.read(buffer, CHUNK_SIZE);
        std::streamsize bytesRead = file.gcount();
        if (bytesRead <= 0) break; 

        bytesQueued += bytesRead;
        std::string chunkData(buffer, bytesRead);
        
        // Chunk speichern für mögliche Wiederholung (ARQ)
        m_sentChunks[packetId] = chunkData;
        
        // Payload: ID (1 Byte) + Daten
        std::string payload;
        payload += static_cast<char>(packetId);
        payload += chunkData;
        
        // In Queue legen (normale Priorität)
        queueFrame(Protocol::packMessage(payload, TYPE_FILE_CHUNK), false, 
                   "Paket #" + std::to_string(packetId));
        
        packetId++;
    }
    
    // Speichere Anzahl Pakete für evtl. Resend
    m_sentTotalPackets = static_cast<uint8_t>(packetId - 1);
    
    // Ende-Pakete in Queue (3x für Zuverlässigkeit)
    for (int i = 0; i < 3; i++) {
        std::string endPayload;
        endPayload += static_cast<char>(m_sentTotalPackets);
        queueFrame(Protocol::packMessage(endPayload, TYPE_FILE_END), false, "FILE_END");
    }
    
    m_monitor.logMessage("[FileTX] " + std::to_string(m_sentTotalPackets) + " Pakete + 3x FILE_END in Queue geladen.");
    m_monitor.logMessage("[FileTX] Queue-Größe: " + std::to_string(m_sendQueue.size()) + " Pakete. Sende läuft...");
    
    // HINWEIS: Pakete werden jetzt asynchron in update() gesendet!
    // m_sentChunks bleiben für ARQ-Resends erhalten
}

// --------------------------------------------------------------------------
// EMPFANGEN
// --------------------------------------------------------------------------

// Fordert alle fehlenden Pakete an
void MessageLayer::requestMissingPackets() {
    for (uint8_t id = 1; id <= m_expectedTotalPackets && id > 0; id++) {
        if (m_receivedChunks.find(id) == m_receivedChunks.end()) {
            std::string reqPayload;
            reqPayload += static_cast<char>(id);
            // RESEND_REQ direkt senden (nicht queuen, hat höchste Priorität)
            sendFrameRaw(Protocol::packMessage(reqPayload, TYPE_RESEND_REQ));
            m_monitor.logSendString("RESEND_REQ #" + std::to_string(id));
        }
    }
}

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
                                    m_gotFileEnd = false;  // Noch kein FILE_END empfangen
                                    m_currentBytesReceived = 0;
                                    m_receivedChunks.clear();
                                    m_expectedTotalPackets = calculateTotalPackets(m_totalFileSize);
                                    m_resendWaitCycles = 0;
                                    m_noPacketCycles = 0;
                                    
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
                                        m_currentBytesReceived += chunkData.size();
                                        
                                        // WICHTIG: Timeout zurücksetzen wenn neues Paket kommt!
                                        m_resendWaitCycles = 0;
                                        m_noPacketCycles = 0;  // Reset auch für FILE_END-Anforderung
                                        
                                        // Fortschrittsanzeige
                                        int percent = 0;
                                        if (m_totalFileSize > 0) {
                                            percent = (int)((m_currentBytesReceived * 100) / m_totalFileSize);
                                        }
                                        
                                        // Logging: RX-Spalte für Paketempfang, INFO für Details
                                        m_monitor.logRecvString("Paket #" + std::to_string(packetId) + " empfangen");
                                        std::string prefix = m_waitingForResend ? "[ARQ]" : "[FileRX]";
                                        m_monitor.logMessage(prefix + " " + std::to_string(m_receivedChunks.size()) + "/" + 
                                                            std::to_string(m_expectedTotalPackets) + " | " + 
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
                                if (m_receivingFileMode || m_waitingForResend) {
                                    m_gotFileEnd = true;  // Merken dass wir FILE_END haben
                                    m_monitor.logMessage("[FileRX] FILE_END empfangen. Prüfe Vollständigkeit...");
                                    
                                    // Prüfe auf fehlende Pakete
                                    if (m_receivedChunks.size() >= m_expectedTotalPackets) {
                                        // Alles komplett! Sofort schreiben.
                                        finalizeFileWrite();
                                    } else {
                                        // Pakete fehlen! In Warte-Modus gehen.
                                        size_t missing = m_expectedTotalPackets - m_receivedChunks.size();
                                        m_monitor.logMessage("[FileRX] " + std::to_string(missing) + " Pakete fehlen. Fordere an...");
                                        
                                        // Sende Anforderungen für fehlende Pakete
                                        requestMissingPackets();
                                        
                                        // In Warte-Modus wechseln
                                        m_waitingForResend = true;
                                        m_receivingFileMode = false;
                                        m_resendWaitCycles = 0;
                                    }
                                }
                                break;
                                
                            case TYPE_RESEND_REQ:
                                // Anforderung ein Paket erneut zu senden
                                if (decoded.payload.size() >= 1) {
                                    uint8_t requestedId = static_cast<uint8_t>(decoded.payload[0]);
                                    m_monitor.logRecvString("RESEND_REQ #" + std::to_string(requestedId) + " empfangen");
                                    
                                    // Haben wir dieses Paket noch?
                                    auto it = m_sentChunks.find(requestedId);
                                    if (it != m_sentChunks.end()) {
                                        m_monitor.logMessage("[ARQ-TX] Sende Paket #" + std::to_string(requestedId) + " erneut...");
                                        std::string payload;
                                        payload += static_cast<char>(requestedId);
                                        payload += it->second;
                                        queueFrame(Protocol::packMessage(payload, TYPE_FILE_CHUNK), true, 
                                                   "RESEND #" + std::to_string(requestedId));
                                    } else {
                                        m_monitor.logMessage("[ARQ-TX] FEHLER: Paket #" + std::to_string(requestedId) + " nicht mehr vorhanden!");
                                    }
                                }
                                break;
                                
                            case TYPE_RESEND_END:
                                // FILE_END Resend-Anforderung - ignorieren wir erstmal komplett
                                // Das führt nur zu Problemen bei Full-Duplex
                                // Die fehlenden Pakete werden über RESEND_REQ angefordert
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
    
    // Warte-Modus: Periodisch RESEND_REQ senden bis ALLE Pakete da sind (KEIN TIMEOUT!)
    if (m_waitingForResend) {
        m_resendWaitCycles++;
        
        // Alle 3 Sekunden (30000 Zyklen à 100µs) RESEND_REQ wiederholen
        if (m_resendWaitCycles % 30000 == 0) {
            // Zähle und fordere fehlende Pakete an
            size_t missingCount = 0;
            for (uint8_t id = 1; id <= m_expectedTotalPackets && id > 0; id++) {
                if (m_receivedChunks.find(id) == m_receivedChunks.end()) {
                    missingCount++;
                }
            }
            
            if (missingCount > 0) {
                m_monitor.logMessage("[ARQ] Fordere " + std::to_string(missingCount) + " fehlende Pakete an...");
                requestMissingPackets();
            }
            // Kein Timeout - wir warten einfach bis alle da sind!
        }
    }
    
    // Empfangsmodus: Warten auf Pakete (kein Timeout, einfach warten)
    // Die Pakete kommen wenn sie kommen - wir loggen nur gelegentlich den Status
    if (m_receivingFileMode && !m_waitingForResend && !m_gotFileEnd) {
        m_noPacketCycles++;
        
        // Alle 10 Sekunden Status loggen (nur zur Info)
        if (m_noPacketCycles % 100000 == 0) {
            m_monitor.logMessage("[FileRX] Warte auf Pakete... (Habe " + 
                                std::to_string(m_receivedChunks.size()) + "/" + 
                                std::to_string(m_expectedTotalPackets) + ")");
        }
    }
    
    // SENDE-QUEUE verarbeiten (sendet ein Paket pro Zyklus mit Delay)
    processSendQueue();
    
    return false;
}

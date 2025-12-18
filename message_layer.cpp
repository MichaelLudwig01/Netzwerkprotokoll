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
    try { fileSize = std::filesystem::file_size(filepath); } catch (...) {}

    std::string filenameOnly = filepath.substr(filepath.find_last_of("/\\") + 1);
    // Header senden
    std::string headerPayload = filenameOnly + "|" + std::to_string(fileSize);
    m_monitor.logMessage("[FileTX] Start: " + filenameOnly + " (" + std::to_string(fileSize) + " Bytes)");
    
    m_lastSentPayload = headerPayload;
    m_lastSentType = TYPE_FILE_START;
    sendFrameRaw(Protocol::packMessage(headerPayload, TYPE_FILE_START));
    
    // Kurze Pause, damit der Empfänger die Datei öffnen kann
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    char buffer[CHUNK_SIZE];

    // --- ÄNDERUNG: Sicherere Leseschleife ---
    while (true) {
        file.read(buffer, CHUNK_SIZE);
        std::streamsize bytesRead = file.gcount();
        if (bytesRead <= 0) break; // Fertig

        std::string chunk(buffer, bytesRead);
        
        // Speichern für mögliches Resend
        m_lastSentPayload = chunk;
        m_lastSentType = TYPE_FILE_CHUNK;
        
        // Senden
        sendFrameRaw(Protocol::packMessage(chunk, TYPE_FILE_CHUNK));
        
        // --- DER FIX: Warten & auf NAK lauschen ---
        // Wir warten 50ms in kleinen 10ms Schritten und prüfen dazwischen den Eingang.
        for(int i = 0; i < 5; i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); 
            
            uint8_t incByte;
            // Wir schauen direkt in den TransferLayer, ob ein NAK kam
            while (m_transfer.receiveByte(incByte)) {
                if (incByte == CHAR_NAK) {
                    m_monitor.logMessage("[FileTX] NAK empfangen! Sende Chunk erneut...");
                    // Sofortiges erneutes Senden des aktuellen Chunks
                    sendFrameRaw(Protocol::packMessage(m_lastSentPayload, m_lastSentType));
                    // Schleifenzähler zurücksetzen, um dem Empfänger Zeit zu geben
                    i = 0; 
                }
            }
        }
    }

    // Ende senden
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
        
        // 1. Wenn wir NICHT empfangen, warten wir auf Start oder NAK
        if (!m_isReceivingFrame) {
            if (receivedByte == CHAR_SOH) {
                m_isReceivingFrame = true;
                m_rxBuffer.clear();
                m_rxBuffer.push_back(receivedByte);
            }
            else if (receivedByte == CHAR_NAK) {
                // NAK empfangen -> Letztes Paket sofort wiederholen
                auto frame = Protocol::packMessage(m_lastSentPayload, m_lastSentType);
                sendFrameRaw(frame);
            }
            continue; // Weiter zum nächsten Byte
        }

        // 2. Wir sind MITTEN im Paket (SOH ignorieren!)
        m_rxBuffer.push_back(receivedByte);

        // Wir brauchen mindestens 2 Bytes (SOH + LENGTH), um zu wissen, wie viel kommt
        if (m_rxBuffer.size() >= 2) {
            uint8_t payloadLen = m_rxBuffer[1];
            // Struktur: SOH(1) + LEN(1) + TYPE(1) + CSUM(1) + STX(1) + Payload(N) + ETX(1)
            // Header=5 Bytes, Footer=1 Byte. Gesamt = Payload + 6.
            size_t totalExpectedSize = payloadLen + 6;

            // Haben wir alles?
            if (m_rxBuffer.size() >= totalExpectedSize) {
                m_isReceivingFrame = false; // Status zurücksetzen

                // Prüfen, ob das Ende auch wirklich ETX ist (als Sicherheit)
                if (m_rxBuffer.back() == CHAR_ETX) {
                    DecodedMessage decoded;
                    // Dein bestehender Unpack-Code...
                    if (Protocol::unpackMessage(m_rxBuffer, decoded)) {
                         // --- HIER DEIN SWITCH CASE EINFÜGEN ---
                         // (Kopiere deinen Switch-Case Block von vorher hier rein)
                         switch(decoded.type) {
                            case TYPE_TEXT:
                                m_monitor.logRecvString(" << " + decoded.payload);
                                outMessage = decoded.payload;
                                return true;
                            // ... CASE FILE_START / FILE_CHUNK / FILE_END ...
                            // (Der Rest bleibt exakt gleich wie in deinem Code)
                            case TYPE_FILE_CHUNK:
                                // ... dein Code ...
                                if (m_receivingFileMode && m_fileOutStream.is_open()) {
                                    m_fileOutStream.write(decoded.payload.c_str(), decoded.payload.size());
                                    m_currentBytesReceived += decoded.payload.size();
                                    // ... Logging Logik ...
                                }
                                break;
                            case TYPE_FILE_START:
                                // ... dein Code ...
                                {
                                    std::string p = decoded.payload;
                                    size_t sep = p.find('|');
                                    std::string name = (sep != std::string::npos) ? p.substr(0, sep) : p;
                                    std::string sizeS = (sep != std::string::npos) ? p.substr(sep+1) : "0";
                                    try { m_totalFileSize = std::stoull(sizeS); } catch(...) { m_totalFileSize=0; }
                                    m_currentFileName = "AusgabeOrdner/" + name;
                                    // Prüfen, ob noch eine alte Datei offen ist (z.B. durch Verbindungsabbruch)
                                    if (m_fileOutStream.is_open()) {
                                        m_monitor.logMessage("[FileRX] Warnung: Alte Datei war noch offen. Schließe sie.");
                                        m_fileOutStream.close();
                                    }
                                    m_fileOutStream.clear();
                                    m_fileOutStream.open(m_currentFileName, std::ios::binary);
                                    m_receivingFileMode = true;
                                    m_currentBytesReceived = 0;
                                    m_monitor.logMessage("[FileRX] Start: " + name);
                                }
                                break;
                            case TYPE_FILE_END:
                                if (m_receivingFileMode) {
                                    m_fileOutStream.close();
                                    m_receivingFileMode = false;
                                    m_monitor.logMessage("[FileRX] Fertig.");
                                }
                                break;
                         }
                         // --- ENDE SWITCH CASE ---
                    } else {
                        // Checksumme falsch -> NAK
                        m_transfer.sendByte(CHAR_NAK);
                    }
                } else {
                    // Framing Fehler (Länge passte, aber kein ETX am Ende) -> NAK
                    m_transfer.sendByte(CHAR_NAK);
                }
            }
        }
    }
    return false;
}
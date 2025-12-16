#include "message_layer.h"
#include "protocol.h"
#include <thread>
#include <chrono>

MessageLayer::MessageLayer(TransferLayer& transfer, Monitor& monitor)
    : m_transfer(transfer), m_monitor(monitor) {
}

// Hilfsfunktion: Sendet Bytes mit kleiner Pause (schont den Treiber)
void MessageLayer::sendFrameRaw(const std::vector<uint8_t>& frame) {
    for (uint8_t byte : frame) {
        m_transfer.sendByte(byte);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void MessageLayer::sendMessage(const std::string& msg) {
    // 1. Merken für potentielle Wiederholung (ARQ)
    m_lastSentMessage = msg;

    // 2. Loggen
    m_monitor.logSendString("[TX] Sende: " + msg);

    // 3. Verpacken & Senden
    std::vector<uint8_t> frame = Protocol::packMessage(msg);
    sendFrameRaw(frame);
}

// Die Herzschlag-Funktion
bool MessageLayer::update(std::string& outMessage) {
    uint8_t receivedByte;
    bool messageReceived = false;

    // "Gieriges" Empfangen: Puffer leersaugen
    while (m_transfer.receiveByte(receivedByte)) {
        
        // --- FALL 1: NAK empfangen (Wir müssen wiederholen) ---
        if (receivedByte == CHAR_NAK) {
            m_monitor.logMessage(" !! [RX NAK] Partner meldet Fehler! Wiederhole...");
            if (!m_lastSentMessage.empty()) {
                std::vector<uint8_t> frame = Protocol::packMessage(m_lastSentMessage);
                sendFrameRaw(frame);
            }
        }
        
        // --- FALL 2: Start of Header ---
        else if (receivedByte == CHAR_SOH) {
            m_isReceivingFrame = true;
            m_rxBuffer.clear();
            m_rxBuffer.push_back(receivedByte);
        }
        
        // --- FALL 3: Mitten im Paket ---
        else if (m_isReceivingFrame) {
            m_rxBuffer.push_back(receivedByte);

            // Ende erkannt?
            if (receivedByte == CHAR_ETX) {
                m_isReceivingFrame = false;

                // Entpacken versuchen
                if (Protocol::unpackMessage(m_rxBuffer, outMessage)) {
                    // ERFOLG!
                    m_monitor.logRecvString(" << [RX VALID] " + outMessage);
                    messageReceived = true; // Wir haben was für die Main!
                } else {
                    // FEHLER (Checksumme)
                    m_monitor.logMessage(" !! [RX ERROR] Frame korrupt! Sende NAK.");
                    m_transfer.sendByte(CHAR_NAK);
                }
            }
        }
    }
    return messageReceived;
}
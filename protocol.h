#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <vector>
#include <string>
#include <iostream>
#include <cstdint>

// Steuerzeichen
constexpr uint8_t CHAR_SOH = 0x01; 
constexpr uint8_t CHAR_STX = 0x02; 
constexpr uint8_t CHAR_ETX = 0x03; 
constexpr uint8_t CHAR_ACK = 0x06;  // NEU: Acknowledge
constexpr uint8_t CHAR_NAK = 0x15; 

// Paket-Typen
constexpr uint8_t TYPE_TEXT       = 0x10; 
constexpr uint8_t TYPE_FILE_START = 0x20; 
constexpr uint8_t TYPE_FILE_CHUNK = 0x21; 
constexpr uint8_t TYPE_FILE_END   = 0x22;
constexpr uint8_t TYPE_RESEND_REQ = 0x30;  // Anforderung Paket X erneut senden 
constexpr uint8_t TYPE_RESEND_END = 0x31;  // Anforderung FILE_END erneut senden 

struct DecodedMessage {
    std::string payload;
    uint8_t type;
};

class Protocol {
public:
    static std::vector<uint8_t> packMessage(const std::string& message, uint8_t msgType) {
        std::vector<uint8_t> frame;
        frame.reserve(message.size() + 6); // Performance-Optimierung
        
        frame.push_back(CHAR_SOH);                       // 0: Start
        frame.push_back(static_cast<uint8_t>(message.size())); // 1: Länge
        frame.push_back(msgType);                        // 2: Typ
        
        // 3: Checksumme (berechnet über Text + Typ)
        uint8_t csum = calculateChecksum(message, msgType);
        frame.push_back(csum);

        frame.push_back(CHAR_STX);                       // 4: Start Text
        
        // 5...: Payload
        for (char c : message) {
            frame.push_back(static_cast<uint8_t>(c));
        }
        
        frame.push_back(CHAR_ETX);                       // Ende
        return frame;
    }

    static bool unpackMessage(const std::vector<uint8_t>& rawFrame, DecodedMessage& outMsg) {
        // Minimum Größe: SOH(1) + LEN(1) + TYP(1) + CSUM(1) + STX(1) + ETX(1) = 6 Bytes
        if (rawFrame.size() < 6) return false;

        // 1. Header Struktur prüfen
        if (rawFrame[0] != CHAR_SOH) return false;
        if (rawFrame[4] != CHAR_STX) return false;
        if (rawFrame.back() != CHAR_ETX) return false;

        uint8_t expectedLen = rawFrame[1];
        uint8_t msgType     = rawFrame[2];
        uint8_t receivedSum = rawFrame[3];

        // 2. Payload extrahieren
        std::string extractedText;
        // Daten liegen zwischen Index 5 und dem letzten Byte (ETX)
        if (rawFrame.size() > 6) {
            // Kopiere von Index 5 bis Ende-1
            for (size_t i = 5; i < rawFrame.size() - 1; ++i) {
                extractedText += static_cast<char>(rawFrame[i]);
            }
        }

        // 3. Länge prüfen
        if (extractedText.length() != expectedLen) {
            return false; // Länge passt nicht zum Header
        }

        // 4. Checksumme prüfen
        uint8_t calcSum = calculateChecksum(extractedText, msgType);
        if (calcSum != receivedSum) {
            return false; // Daten korrupt
        }

        outMsg.payload = extractedText;
        outMsg.type = msgType;
        
        return true;
    }

private:
    static uint8_t calculateChecksum(const std::string& text, uint8_t type) {
        uint8_t checksum = 0;
        checksum ^= type; // Typ muss mit in die Checksumme!
        for (char c : text) {
            checksum ^= static_cast<uint8_t>(c);
        }
        return checksum;
    }
};

#endif
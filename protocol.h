#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <vector>
#include <string>
#include <iostream>
#include <cstdint>

/**
 * @brief Definition der Steuerzeichen für das Framing.
 */
constexpr uint8_t CHAR_SOH = 0x01; // Start of Header
constexpr uint8_t CHAR_STX = 0x02; // Start of Text
constexpr uint8_t CHAR_ETX = 0x03; // End of Text
constexpr uint8_t CHAR_NAK = 0x15; // Payload Fehlerhaft

class Protocol {
public:
    /**
     * @brief Verpackt einen String in ein Byte-Paket (Frame).
     *
     * Struktur des Frames:
     * [SOH] [LÄNGE] [PRÜFSUMME] [STX] [ ... TEXT ... ] [ETX]
     *
     * @param message Die zu versendende Nachricht.
     * @return Ein Vector mit Bytes, bereit zum Senden via TransferLayer.
     */
    static std::vector<uint8_t> packMessage(const std::string& message) {
        std::vector<uint8_t> frame;
        
        // --- 1. Header ---
        frame.push_back(CHAR_SOH);
        
        // Wir casten die Länge auf 1 Byte. Achtung: Max 255 Zeichen pro Nachricht!
        uint8_t len = static_cast<uint8_t>(message.length());
        frame.push_back(len);

        // Die Prüfsumme berechnen wir nur über den eigentlichen Text
        uint8_t checksum = calculateChecksum(message);
        frame.push_back(checksum);
        
        // --- 2. Body ---
        frame.push_back(CHAR_STX);
        for (char c : message) {
            frame.push_back(static_cast<uint8_t>(c));
        }
        
        // --- 3. Footer ---
        frame.push_back(CHAR_ETX);
        
        return frame;
    }

    /**
     * @brief Entpackt ein empfangenes Paket und validiert es.
     *
     * Prüft:
     * 1. Start- (SOH) und End-Byte (ETX)
     * 2. Ob die empfangene Länge zur Header-Länge passt
     * 3. Ob die Prüfsumme (XOR) stimmt (Integritäts-Check)
     *
     * @param rawFrame Der gesammelte Buffer (muss mit SOH beginnen und ETX enden).
     * @param outMessage Referenz, in die der extrahierte Text geschrieben wird.
     * @return true, wenn das Paket valide war, sonst false.
     */
    static bool unpackMessage(const std::vector<uint8_t>& rawFrame, std::string& outMessage) {
        // Minimalgröße: SOH + LEN + CRC + STX + ETX = 5 Bytes (bei leerem Text)
        if (rawFrame.size() < 5) {
            std::cerr << "[Protocol] Fehler: Frame zu kurz (" << rawFrame.size() << " Bytes)" << std::endl;
            return false;
        }

        // Rahmen-Check
        if (rawFrame.front() != CHAR_SOH || rawFrame.back() != CHAR_ETX) {
            std::cerr << "[Protocol] Fehler: Frame-Grenzen (SOH/ETX) falsch." << std::endl;
            return false;
        }

        // Header auslesen
        // Index 0: SOH
        uint8_t expectedLen = rawFrame[1];      // Index 1: Länge
        uint8_t receivedChecksum = rawFrame[2]; // Index 2: Checksumme
        // Index 3: STX (Muss da sein)
        
        if (rawFrame[3] != CHAR_STX) {
            std::cerr << "[Protocol] Fehler: STX fehlt an Position 3." << std::endl;
            return false;
        }

        // Daten extrahieren (Alles zwischen STX und ETX)
        std::string extractedText;
        // Wir starten bei Index 4 und laufen bis zum vorletzten Element
        for (size_t i = 4; i < rawFrame.size() - 1; ++i) {
            extractedText += static_cast<char>(rawFrame[i]);
        }

        // Länge prüfen
        if (extractedText.length() != expectedLen) {
            std::cerr << "[Protocol] Fehler: Laenge stimmt nicht! (Header: " 
                      << (int)expectedLen << ", Echt: " << extractedText.length() << ")" << std::endl;
            return false;
        }

        // Checksumme prüfen (Hash-Check)
        uint8_t calculatedChecksum = calculateChecksum(extractedText);
        if (calculatedChecksum != receivedChecksum) {
            std::cerr << "[Protocol] Fehler: Checksumme falsch! (Empfangen: " 
                      << (int)receivedChecksum << ", Berechnet: " << (int)calculatedChecksum << ")" << std::endl;
            return false;
        }

        // Wenn wir hier sind, ist alles perfekt.
        outMessage = extractedText;
        return true;
    }

private:
    /**
     * @brief Einfache XOR-Prüfsumme (LRC)
     */
    static uint8_t calculateChecksum(const std::string& text) {
        uint8_t checksum = 0;
        for (char c : text) {
            checksum ^= static_cast<uint8_t>(c);
        }
        return checksum;
    }
};

#endif // PROTOCOL_H

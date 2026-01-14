#ifndef MESSAGE_LAYER_H
#define MESSAGE_LAYER_H

#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <map>
#include <chrono>
#include <sstream>
#include <atomic>
#include "monitor.h"
#include "transfer_layer.h"

class MessageLayer {
    private:
        TransferLayer& m_transfer;
        Monitor& m_monitor;

        // --- STOP-AND-WAIT TX-STATE ---
        struct PendingTx {
            std::vector<uint8_t> frame;   // Fertiges Frame
            std::string desc;             // Für Logging
            uint8_t type = 0;             // Protokoll-Typ (z. B. TYPE_FILE_CHUNK)
            uint8_t packetId = 0;         // Paket-ID für File-Chunks
            bool valid = false;
        };

        PendingTx m_pendingTx;            // Aktuell gesendetes Frame, auf ACK wartend
        bool m_waitingForAck = false;     // Stop-and-Wait: true -> nichts Neues senden
        int m_ackWaitCycles = 0;          // Zyklen seit letztem Send
        static constexpr int ACK_TIMEOUT_CYCLES = 600000; // ~60 s bei 100 µs update() (langsamere Hardware)
        static constexpr int ACK_MAX_RETRIES = 5;         // Danach wird der TX abgebrochen
        int m_retryCount = 0;             // Anzahl Wiederholungen für aktuelles Frame

        // --- FILE-TX STATUS ---
        std::map<uint8_t, std::string> m_sentChunks;     // Gespeicherte Chunks für Resend: ID -> Daten
        uint8_t m_sentTotalPackets = 0;                  // Anzahl gesendeter Pakete
        uint8_t m_nextPacketToSend = 1;                  // Stop-and-Wait Zeiger
        bool m_sendingFile = false;                      // Läuft gerade ein Datei-TX?
        bool m_fileEndSent = false;                      // FILE_END bereits gesendet?
        bool m_fileEndAcked = false;                     // FILE_END bestätigt?
        std::chrono::steady_clock::time_point m_fileTxStart{}; // Startzeit TX
        bool m_fileTxTimingValid = false;                // Timing aktiv?
        std::string m_currentTxFilename;                 // Name der sendenden Datei
        size_t m_currentTxSize = 0;                      // Größe der sendenden Datei

        // --- EMPFANGS-STATUS ---
        std::vector<uint8_t> m_rxBuffer;
        bool m_isReceivingFrame = false;

        // Datei-Empfang
        std::ofstream m_fileOutStream;
        bool m_receivingFileMode = false;                // Empfangen wir gerade eine Datei?
        bool m_waitingForResend = false;                 // Warten wir auf fehlende Pakete?
        bool m_gotFileEnd = false;                       // Haben wir FILE_END schon empfangen?
        bool m_fileEndPendingAck = false;                // Haben wir dem Sender FILE_END schon bestätigt?
        std::string m_currentFileName;

        // Empfangene Daten
        std::map<uint8_t, std::string> m_receivedChunks; // Empfangene Chunks: ID -> Daten
        size_t m_expectedTotalPackets = 0;               // Erwartete Gesamtanzahl Pakete
        size_t m_totalFileSize = 0;                      // Erwartete Dateigröße
        size_t m_currentBytesReceived = 0;               // Bisher empfangene Bytes
        std::chrono::steady_clock::time_point m_fileRxStart{}; // Startzeit RX
        bool m_fileRxTimingValid = false;                // Timing aktiv?

        // Timeout-Zähler
        int m_noPacketCycles = 0;                        // Zyklen ohne neue Pakete
        int m_resendWaitCycles = 0;                      // Zyklen im Warte-Modus

        // Link-Reset Signalisierung (aus ConnectionHandler-Thread)
        std::atomic<bool> m_linkResetPending{false};

        // Interne Methoden
        void sendFrameRaw(const std::vector<uint8_t>& frame);
        void startPendingTx(const PendingTx& tx);        // Sendet und aktiviert ACK-Warte-Status
        void resendPendingTx();                          // Wiederholung bei Timeout / NAK / RESEND_REQ
        void maybeSendNextTx();                          // Stop-and-Wait Scheduler
        void handleAck(uint8_t ackType, uint8_t ackId);  // Eingehendes ACK auswerten
        void handleNak(uint8_t nakType, uint8_t nakId);  // Eingehendes NAK auswerten
        void sendAckFrame(uint8_t type, uint8_t id = 0, bool withId = false);
        void sendNakFrame(uint8_t type, uint8_t id = 0, bool withId = false);
        void resetTxState(const std::string& reason);    // Bricht aktuellen TX ab

        bool isBinaryData(const std::vector<char>& data) const;
        void printFilePreview(const std::string& filepath, size_t totalSize, const std::string& label);
        std::string formatDurationMs(long long ms) const; // Hilfsfunktion Dauerformat

        size_t calculateTotalPackets(size_t fileSize);
        void finalizeFileWrite();
        void requestMissingPackets();                    // Fordert alle fehlenden Pakete an

    public:
        MessageLayer(TransferLayer& transfer, Monitor& monitor);

        // Wird vom ConnectionHandler aufgerufen, wenn der Link neu aufgebaut wird
        void onLinkReset();

        void sendMessage(const std::string& msg);
        void sendFile(const std::string& filepath);
        bool update(std::string& outMessage);
    };

#endif
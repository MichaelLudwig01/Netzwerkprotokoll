#include "message_layer.h"
#include "protocol.h"
#include <chrono>
#include <iostream>
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <fstream>
#include <iomanip>
#include <limits>
#include <system_error>
#include <unistd.h>

// Konfiguration
const size_t CHUNK_SIZE = 200; 

std::string MessageLayer::formatDurationMs(long long ms) const {
    if (ms < 1000) {
        return std::to_string(ms) + " ms";
    }
    double seconds = ms / 1000.0;
    if (seconds < 60.0) {
        std::ostringstream oss;
        oss.setf(std::ios::fixed);
        oss.precision(seconds < 10 ? 2 : 1);
        oss << seconds << " s";
        return oss.str();
    }
    long long totalSec = ms / 1000;
    long long minutes = totalSec / 60;
    long long remSec = totalSec % 60;
    std::ostringstream oss;
    oss << minutes << ":" << (remSec < 10 ? "0" : "") << remSec << " min";
    return oss.str();
}

MessageLayer::MessageLayer(TransferLayer& transfer, Monitor& monitor)
    : m_transfer(transfer), m_monitor(monitor) {
}

void MessageLayer::onLinkReset() {
    m_linkResetPending.store(true);
}

void MessageLayer::sendFrameRaw(const std::vector<uint8_t>& frame) {
    for (uint8_t byte : frame) {
        m_transfer.sendByte(byte);
    }
}

void MessageLayer::startPendingTx(const PendingTx& tx) {
    m_pendingTx = tx;
    m_waitingForAck = true;
    m_ackWaitCycles = 0;
    m_retryCount = 0;
    if (m_pendingTx.valid) {
        sendFrameRaw(m_pendingTx.frame);
        m_monitor.logSendString(m_pendingTx.desc + " gesendet");
    }
}

void MessageLayer::resendPendingTx() {
    if (!m_pendingTx.valid) return;
    m_retryCount++;
    m_ackWaitCycles = 0;
    if (m_retryCount % 2 == 1) { // nur jede zweite Wiederholung loggen, um Spam zu reduzieren
        m_monitor.logMessage("[ARQ] Wiederhole " + m_pendingTx.desc + " (Versuch " + std::to_string(m_retryCount) + ")");
    }
    sendFrameRaw(m_pendingTx.frame);
}

void MessageLayer::resetTxState(const std::string& reason) {
    m_monitor.logMessage("[ARQ] Abbruch: " + reason);
    m_waitingForAck = false;
    m_pendingTx = PendingTx{};
    m_sendingFile = false;
    m_fileEndSent = false;
    m_fileEndAcked = false;
    m_nextPacketToSend = 1;
    m_fileTxTimingValid = false;
    m_currentTxFilename.clear();
    m_currentTxSize = 0;
}

void MessageLayer::maybeSendNextTx() {
    if (m_waitingForAck) return;

    // Dateiübertragung: Stop-and-Wait -> immer nur EIN Frame aktiv
    if (m_sendingFile) {
        if (m_nextPacketToSend <= m_sentTotalPackets) {
            // Nächstes Datenpaket schicken
            const auto it = m_sentChunks.find(m_nextPacketToSend);
            if (it != m_sentChunks.end()) {
                std::string payload;
                payload += static_cast<char>(m_nextPacketToSend);
                payload += it->second;
                PendingTx tx{Protocol::packMessage(payload, TYPE_FILE_CHUNK),
                             "Paket #" + std::to_string(m_nextPacketToSend),
                             TYPE_FILE_CHUNK,
                             m_nextPacketToSend,
                             true};
                startPendingTx(tx);
                m_nextPacketToSend++;
                return;
            }
        }

        if (!m_fileEndSent && m_nextPacketToSend > m_sentTotalPackets) {
            std::string endPayload;
            endPayload += static_cast<char>(m_sentTotalPackets);
            PendingTx tx{Protocol::packMessage(endPayload, TYPE_FILE_END),
                         "FILE_END",
                         TYPE_FILE_END,
                         0,
                         true};
            m_fileEndSent = true;
            startPendingTx(tx);
            return;
        }

        if (m_fileEndSent && m_fileEndAcked) {
            m_sendingFile = false;
            m_monitor.logMessage("[FileTX] Abschluss bestätigt.");
        }
    }
}

void MessageLayer::handleAck(uint8_t ackType, uint8_t ackId) {
    if (!m_waitingForAck || !m_pendingTx.valid) return;

    if (ackType != m_pendingTx.type) return;
    if (m_pendingTx.type == TYPE_FILE_CHUNK && ackId != m_pendingTx.packetId) return;

    m_waitingForAck = false;
    m_ackWaitCycles = 0;
    m_retryCount = 0;
    m_monitor.logMessage("[ARQ] ACK für " + m_pendingTx.desc + " erhalten");

    if (m_pendingTx.type == TYPE_FILE_END) {
        if (!m_currentTxFilename.empty()) {
            printFilePreview(m_currentTxFilename, m_currentTxSize, "Sent file");
        }
        m_fileEndAcked = true;
        if (m_fileTxTimingValid) {
            auto durMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - m_fileTxStart).count();
            m_monitor.logMessage("\033[32m[FileTX] ✅ " + m_currentTxFilename + " | " +
                                 std::to_string(m_currentTxSize) + " Bytes | " + formatDurationMs(durMs) + "\033[0m");
            m_fileTxTimingValid = false;
        }
    }
}

void MessageLayer::handleNak(uint8_t nakType, uint8_t nakId) {
    // Sofort erneut senden
    if (!m_pendingTx.valid) return;
    if (nakType != m_pendingTx.type) return;
    if (m_pendingTx.type == TYPE_FILE_CHUNK && nakId != m_pendingTx.packetId) return;
    m_monitor.logMessage("[ARQ] NAK für " + m_pendingTx.desc + " - sende erneut");
    resendPendingTx();
}

void MessageLayer::sendAckFrame(uint8_t type, uint8_t id, bool withId) {
    std::string payload;
    payload += static_cast<char>(type);
    if (withId) payload += static_cast<char>(id);
    sendFrameRaw(Protocol::packMessage(payload, CHAR_ACK));
    m_monitor.logSendString("ACK " + std::to_string(type) + (withId ? (" #" + std::to_string(id)) : ""));
}

void MessageLayer::sendNakFrame(uint8_t type, uint8_t id, bool withId) {
    std::string payload;
    payload += static_cast<char>(type);
    if (withId) payload += static_cast<char>(id);
    sendFrameRaw(Protocol::packMessage(payload, CHAR_NAK));
    m_monitor.logSendString("NAK " + std::to_string(type) + (withId ? (" #" + std::to_string(id)) : ""));
}

// Berechnet die totale Paketanzahl basierend auf Dateigröße
size_t MessageLayer::calculateTotalPackets(size_t fileSize) {
    if (fileSize == 0) return 0;
    return (fileSize + CHUNK_SIZE - 1) / CHUNK_SIZE; // Aufrunden
}

bool MessageLayer::isBinaryData(const std::vector<char>& data) const {
    if (data.empty()) return false;
    size_t nonPrintable = 0;
    for (unsigned char c : data) {
        if (c == 0) return true;
        if (c == '\n' || c == '\r' || c == '\t') continue;
        if (c < 0x20 || c > 0x7E) nonPrintable++;
    }
    double ratio = static_cast<double>(nonPrintable) / static_cast<double>(data.size());
    return ratio > 0.05;
}

void MessageLayer::printFilePreview(const std::string& filepath, size_t totalSize, const std::string& label) {
    const size_t previewLimit = 65536; // 64 KiB
    std::vector<char> buf;

    std::error_code ec;
    if (totalSize == 0) {
        auto sizeRaw = std::filesystem::file_size(filepath, ec);
        if (!ec) {
            if (sizeRaw > static_cast<uintmax_t>(std::numeric_limits<size_t>::max())) {
                totalSize = std::numeric_limits<size_t>::max();
            } else {
                totalSize = static_cast<size_t>(sizeRaw);
            }
        }
    }

    size_t toRead = previewLimit;
    if (totalSize > 0) toRead = std::min(previewLimit, totalSize);
    buf.resize(toRead);

    std::ifstream in(filepath, std::ios::binary);
    if (in.is_open()) {
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize got = in.gcount();
        buf.resize(static_cast<size_t>(got));
    } else {
        buf.clear();
    }

    bool binary = isBinaryData(buf);

    std::cout << "[Preview] " << label << " (" << totalSize << " Bytes)";
    if (buf.size() < totalSize) {
        std::cout << " - zeige " << buf.size() << " Bytes";
    }
    std::cout << std::endl;

    if (!binary) {
        std::cout.write(buf.data(), static_cast<std::streamsize>(buf.size()));
        if (buf.size() < totalSize) {
            std::cout << "\n[Preview] ... gekuerzt ...";
        }
        std::cout << std::endl;
    } else {
        for (size_t i = 0; i < buf.size(); ++i) {
            if (i % 16 == 0) std::cout << "\n";
            std::cout << std::hex << std::setw(2) << std::setfill('0')
                      << static_cast<unsigned int>(static_cast<unsigned char>(buf[i])) << ' ';
        }
        std::cout << std::dec;
        if (buf.size() < totalSize) {
            std::cout << "\n[Preview] ... gekuerzt ...";
        }
        std::cout << std::endl;
    }
}

// --------------------------------------------------------------------------
// SENDEN
// --------------------------------------------------------------------------
void MessageLayer::sendMessage(const std::string& msg) {
    if (msg.length() > 255) {
        m_monitor.logMessage("[Error] Nachricht zu lang (>255).");
        return;

        // Inhalt auf stdout ausgeben (z. B. fuer Shell-Redirection: ./main > datei)
        std::ifstream out(m_currentFileName, std::ios::binary);
        if (out.is_open()) {
            std::vector<char> buffer(8192);
            while (out) {
                out.read(buffer.data(), buffer.size());
                std::streamsize got = out.gcount();
                if (got > 0) {
                    std::cout.write(buffer.data(), got);
                }
            }
            std::cout.flush();
        }
    }
    if (m_waitingForAck || m_sendingFile || m_receivingFileMode || m_waitingForResend) {
        m_monitor.logMessage("[TX] Busy. Warte auf ACK...");
        return;
    }
    PendingTx tx{Protocol::packMessage(msg, TYPE_TEXT), "[TX] Msg", TYPE_TEXT, 0, true};
    startPendingTx(tx);
}

void MessageLayer::sendFile(const std::string& filepath) {
    if (m_waitingForAck || m_sendingFile || m_receivingFileMode || m_waitingForResend) {
        m_monitor.logMessage("[FileTX] Busy (laufender Transfer oder Empfang). Später erneut versuchen.");
        return;
    }

    std::ifstream file(filepath, std::ios::binary);
    if (!file.is_open()) {
        m_monitor.logMessage("[Error] Datei nicht gefunden: " + filepath);
        return;
    }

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
    m_sentTotalPackets = 0;
    m_nextPacketToSend = 1;
    m_fileEndSent = false;
    m_fileEndAcked = false;
    m_fileTxStart = std::chrono::steady_clock::now();
    m_fileTxTimingValid = true;
    m_currentTxFilename = filenameOnly;
    m_currentTxSize = fileSize;

    m_monitor.logMessage("[FileTX] Lade " + filenameOnly + " (" + std::to_string(fileSize) + " Bytes)...");

    char buffer[CHUNK_SIZE];
    uint8_t packetId = 1;
    while (true) {
        file.read(buffer, CHUNK_SIZE);
        std::streamsize bytesRead = file.gcount();
        if (bytesRead <= 0) break;
        m_sentChunks[packetId] = std::string(buffer, bytesRead);
        packetId++;
    }
    m_sentTotalPackets = static_cast<uint8_t>(packetId - 1);

    // Start mit FILE_START im Stop-and-Wait Modus
    std::string headerPayload = filenameOnly + "|" + std::to_string(fileSize);
    m_sendingFile = true;
    PendingTx tx{Protocol::packMessage(headerPayload, TYPE_FILE_START),
                 "FILE_START",
                 TYPE_FILE_START,
                 0,
                 true};
    startPendingTx(tx);
}

// --------------------------------------------------------------------------
// EMPFANGEN
// --------------------------------------------------------------------------

void MessageLayer::requestMissingPackets() {
    for (uint8_t id = 1; id <= m_expectedTotalPackets && id > 0; id++) {
        if (m_receivedChunks.find(id) == m_receivedChunks.end()) {
            std::string reqPayload;
            reqPayload += static_cast<char>(id);
            sendFrameRaw(Protocol::packMessage(reqPayload, TYPE_RESEND_REQ));
            m_monitor.logSendString("RESEND_REQ #" + std::to_string(id));
        }
    }
}

void MessageLayer::finalizeFileWrite() {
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
    for (auto& pair : m_receivedChunks) {
        m_fileOutStream.write(pair.second.data(), pair.second.size());
        totalWritten += pair.second.size();
    }

    m_fileOutStream.flush();
    m_fileOutStream.close();

    m_receivingFileMode = false;
    m_waitingForResend = false;
    m_fileEndPendingAck = false;

    if (m_receivedChunks.size() >= m_expectedTotalPackets) {
        m_monitor.logMessage("[FileRX] FERTIG! Alle " + std::to_string(m_receivedChunks.size()) +
                            " Pakete empfangen, " + std::to_string(totalWritten) + " Bytes");
    } else {
        m_monitor.logMessage("[FileRX] UNVOLLSTÄNDIG! Nur " + std::to_string(m_receivedChunks.size()) +
                            "/" + std::to_string(m_expectedTotalPackets) + " Pakete, " +
                            std::to_string(totalWritten) + " Bytes");
    }
    m_monitor.logMessage("[FileRX] Gespeichert in: " + m_currentFileName);
    m_monitor.logMessage("[FileRX] Dauer: " + formatDurationMs(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - m_fileRxStart).count()));

    if (m_fileRxTimingValid) {
        auto durMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - m_fileRxStart).count();
        m_monitor.logMessage("\033[0m\033[32m[FileRX] ✅ " + m_currentFileName + " | " +
                             std::to_string(totalWritten) + " Bytes | " + formatDurationMs(durMs) + "\033[0m");
        m_fileRxTimingValid = false;
    }

    m_monitor.logMessage("\033[0m[FileRX] ====================");

    m_receivedChunks.clear();
}

bool MessageLayer::update(std::string& outMessage) {
    if (m_linkResetPending.exchange(false)) {
        m_monitor.logMessage("[ARQ] Link-Reset erkannt – Zustände werden bereinigt");
        m_isReceivingFrame = false;
        m_rxBuffer.clear();
        m_noPacketCycles = 0;
        m_resendWaitCycles = 0;

        // Falls wir auf ein ACK warten, sende das letzte Frame erneut
        if (m_pendingTx.valid) {
            m_ackWaitCycles = 0;
            resendPendingTx();
            m_waitingForAck = true;
        }

        // Falls wir auf fehlende Pakete warten und FILE_END schon kennen, Anfrage erneut schicken
        if (m_waitingForResend && m_gotFileEnd) {
            requestMissingPackets();
        }
    }

    uint8_t receivedByte;

    while (m_transfer.receiveByte(receivedByte)) {

        if (!m_isReceivingFrame) {
            if (receivedByte == CHAR_SOH) {
                m_isReceivingFrame = true;
                m_rxBuffer.clear();
                m_rxBuffer.push_back(receivedByte);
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
                                sendAckFrame(TYPE_TEXT);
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

                                    if (m_fileOutStream.is_open()) {
                                        m_fileOutStream.flush();
                                        m_fileOutStream.close();
                                    }
                                    m_fileOutStream.clear();
                                    m_fileOutStream.open(m_currentFileName, std::ios::binary | std::ios::trunc);

                                    if (!m_fileOutStream.is_open()) {
                                        m_monitor.logMessage("[FileRX] FEHLER: Kann Datei nicht öffnen: " + m_currentFileName);
                                        m_receivingFileMode = false;
                                        sendNakFrame(TYPE_FILE_START);
                                        break;
                                    }

                                    m_receivingFileMode = true;
                                    m_waitingForResend = false;
                                    m_gotFileEnd = false;
                                    m_fileEndPendingAck = false;
                                    m_currentBytesReceived = 0;
                                    m_receivedChunks.clear();
                                    m_expectedTotalPackets = calculateTotalPackets(m_totalFileSize);
                                    m_resendWaitCycles = 0;
                                    m_noPacketCycles = 0;
                                    m_fileRxStart = std::chrono::steady_clock::now();
                                    m_fileRxTimingValid = true;

                                    m_monitor.logMessage("[FileRX] Start: " + name + " (" + sizeS + " Bytes, ~" +
                                                        std::to_string(m_expectedTotalPackets) + " Pakete erwartet)");
                                    sendAckFrame(TYPE_FILE_START);
                                }
                                break;

                            case TYPE_FILE_CHUNK:
                                if ((m_receivingFileMode || m_waitingForResend) && decoded.payload.size() > 1) {
                                    uint8_t packetId = static_cast<uint8_t>(decoded.payload[0]);
                                    std::string chunkData = decoded.payload.substr(1);

                                    if (m_receivedChunks.find(packetId) == m_receivedChunks.end()) {
                                        m_receivedChunks[packetId] = chunkData;
                                        m_currentBytesReceived += chunkData.size();
                                        m_resendWaitCycles = 0;
                                        m_noPacketCycles = 0;

                                        int percent = 0;
                                        if (m_totalFileSize > 0) {
                                            percent = static_cast<int>((m_currentBytesReceived * 100) / m_totalFileSize);
                                        }

                                        m_monitor.logRecvString("Paket #" + std::to_string(packetId) + " empfangen");
                                        std::string prefix = m_waitingForResend ? "[ARQ]" : "[FileRX]";
                                        m_monitor.logMessage(prefix + " " + std::to_string(m_receivedChunks.size()) + "/" +
                                                            std::to_string(m_expectedTotalPackets) + " | " +
                                                            std::to_string(m_currentBytesReceived) + "/" +
                                                            std::to_string(m_totalFileSize) + " Bytes (" +
                                                            std::to_string(percent) + "%)");

                                        if (m_waitingForResend && m_receivedChunks.size() >= m_expectedTotalPackets && m_gotFileEnd) {
                                            finalizeFileWrite();
                                            sendAckFrame(TYPE_FILE_END);
                                        }
                                    } else {
                                        m_monitor.logMessage("[ARQ-RX] Paket #" + std::to_string(packetId) + " (Duplikat, ignoriert)");
                                    }
                                    sendAckFrame(TYPE_FILE_CHUNK, packetId, true);
                                }
                                break;

                            case TYPE_FILE_END:
                                if (m_receivingFileMode || m_waitingForResend) {
                                    m_gotFileEnd = true;
                                    m_monitor.logMessage("[FileRX] FILE_END empfangen. Prüfe Vollständigkeit...");

                                    if (m_receivedChunks.size() >= m_expectedTotalPackets) {
                                        finalizeFileWrite();
                                        sendAckFrame(TYPE_FILE_END);
                                    } else {
                                        size_t missing = m_expectedTotalPackets - m_receivedChunks.size();
                                        m_monitor.logMessage("[FileRX] " + std::to_string(missing) + " Pakete fehlen. Fordere an...");
                                        sendNakFrame(TYPE_FILE_END);
                                        requestMissingPackets();
                                        m_waitingForResend = true;
                                        m_receivingFileMode = false;
                                        m_fileEndPendingAck = true; // Später ACK senden, wenn vollständig
                                        m_resendWaitCycles = 0;
                                    }
                                }
                                break;

                            case TYPE_RESEND_REQ:
                                if (decoded.payload.size() >= 1) {
                                    uint8_t requestedId = static_cast<uint8_t>(decoded.payload[0]);
                                    m_monitor.logRecvString("RESEND_REQ #" + std::to_string(requestedId) + " empfangen");

                                    auto it = m_sentChunks.find(requestedId);
                                    if (it != m_sentChunks.end()) {
                                        std::string payload;
                                        payload += static_cast<char>(requestedId);
                                        payload += it->second;
                                        PendingTx tx{Protocol::packMessage(payload, TYPE_FILE_CHUNK),
                                                     "RESEND #" + std::to_string(requestedId),
                                                     TYPE_FILE_CHUNK,
                                                     requestedId,
                                                     true};
                                        startPendingTx(tx);
                                    } else {
                                        m_monitor.logMessage("[ARQ-TX] FEHLER: Paket #" + std::to_string(requestedId) + " nicht mehr vorhanden!");
                                    }
                                }
                                break;

                            case CHAR_ACK:
                                if (!decoded.payload.empty()) {
                                    uint8_t ackType = static_cast<uint8_t>(decoded.payload[0]);
                                    uint8_t ackId = decoded.payload.size() > 1 ? static_cast<uint8_t>(decoded.payload[1]) : 0;
                                    std::string ackText = "ACK " + std::to_string(ackType);
                                    if (decoded.payload.size() > 1) {
                                        ackText += " #" + std::to_string(ackId);
                                    }
                                    m_monitor.logRecvString(ackText);
                                    handleAck(ackType, ackId);
                                }
                                break;

                            case CHAR_NAK:
                                if (!decoded.payload.empty()) {
                                    uint8_t nakType = static_cast<uint8_t>(decoded.payload[0]);
                                    uint8_t nakId = decoded.payload.size() > 1 ? static_cast<uint8_t>(decoded.payload[1]) : 0;
                                    std::string nakText = "NAK " + std::to_string(nakType);
                                    if (decoded.payload.size() > 1) {
                                        nakText += " #" + std::to_string(nakId);
                                    }
                                    m_monitor.logRecvString(nakText);
                                    handleNak(nakType, nakId);
                                }
                                break;
                        }
                    } else {
                        uint8_t msgType = m_rxBuffer.size() > 2 ? m_rxBuffer[2] : 0;
                        uint8_t packetId = 0;
                        bool withId = false;
                        // Wenn es wie ein FILE_CHUNK aussieht, die vermeintliche ID aus dem Payload nehmen
                        if (msgType == TYPE_FILE_CHUNK && m_rxBuffer.size() > 5) {
                            packetId = m_rxBuffer[5];
                            withId = true;
                        }
                        m_monitor.logMessage("[RX] Checksummen-Fehler! Paket verworfen. Sende NAK...");
                        sendNakFrame(msgType, packetId, withId);
                        m_rxBuffer.clear();
                        m_isReceivingFrame = false;
                    }
                } else {
                    uint8_t msgType = m_rxBuffer.size() > 2 ? m_rxBuffer[2] : 0;
                    uint8_t packetId = 0;
                    bool withId = false;
                    if (msgType == TYPE_FILE_CHUNK && m_rxBuffer.size() > 5) {
                        packetId = m_rxBuffer[5];
                        withId = true;
                    }
                    m_monitor.logMessage("[RX] Frame-Fehler! Paket verworfen. Sende NAK...");
                    sendNakFrame(msgType, packetId, withId);
                    m_rxBuffer.clear();
                    m_isReceivingFrame = false;
                }
            }
        }
    }

    // Wenn wir im Warte-Modus sind (fehlende Pakete), regelmäßig erneut anfordern
    if (m_waitingForResend) {
        m_resendWaitCycles++;
        if (m_resendWaitCycles % 30000 == 0) {
            size_t missingCount = 0;
            for (uint8_t id = 1; id <= m_expectedTotalPackets && id > 0; id++) {
                if (m_receivedChunks.find(id) == m_receivedChunks.end()) {
                    missingCount++;
                }
            }
            if (missingCount > 0) {
                m_monitor.logMessage("[ARQ] Fordere " + std::to_string(missingCount) + " fehlende Pakete an...");
                requestMissingPackets();
            } else if (m_fileEndPendingAck) {
                // Alle Pakete da -> verspätetes ACK für FILE_END senden
                finalizeFileWrite();
                sendAckFrame(TYPE_FILE_END);
            }
        }
    }

    if (m_receivingFileMode && !m_waitingForResend && !m_gotFileEnd) {
        m_noPacketCycles++;
        if (m_noPacketCycles % 100000 == 0) {
            m_monitor.logMessage("[FileRX] Warte auf Pakete... (Habe " +
                                 std::to_string(m_receivedChunks.size()) + "/" +
                                 std::to_string(m_expectedTotalPackets) + ")");
        }
    }

    // 2.1) ACK-Timeout überwachen und ggf. erneut senden oder abbrechen
    if (m_waitingForAck) {
        m_ackWaitCycles++;
        if (m_ackWaitCycles >= ACK_TIMEOUT_CYCLES) {
            if (m_retryCount >= ACK_MAX_RETRIES) {
                resetTxState("ACK Timeout nach " + std::to_string(ACK_MAX_RETRIES) + " Wiederholungen");
            } else {
                m_monitor.logMessage("[ARQ] ACK Timeout - sende erneut (" +
                                     std::to_string(m_retryCount + 1) + "/" +
                                     std::to_string(ACK_MAX_RETRIES) + ")");
                resendPendingTx();
            }
        }
    }

    // 3) Falls kein ACK aussteht: nächsten Frame schicken
    maybeSendNextTx();

    return false;
}

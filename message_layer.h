#ifndef MESSAGE_LAYER_H
#define MESSAGE_LAYER_H

#include <string>
#include <vector>
#include "transfer_layer.h"
#include "monitor.h"

// WICHTIG: Heißt die Klasse hier wirklich exakt "MessageLayer"?
class MessageLayer {
private:
    TransferLayer& m_transfer;
    Monitor& m_monitor;

    // --- Empfangs-Status ---
    std::vector<uint8_t> m_rxBuffer;
    bool m_isReceivingFrame = false;

    // --- Sende-Status (für NAK / Wiederholung) ---
    std::string m_lastSentMessage; 

    // Interne Hilfsfunktion
    void sendFrameRaw(const std::vector<uint8_t>& frame);

public:
    MessageLayer(TransferLayer& transfer, Monitor& monitor);

    void sendMessage(const std::string& msg);
    bool update(std::string& outMessage);
};

#endif // MESSAGE_LAYER_H
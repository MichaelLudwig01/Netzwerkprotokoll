#include "transfer_layer.h"
#include <iostream>

TransferLayer::TransferLayer(ConnectionHandler& handler) : m_connection(handler) {
    m_currentByteConstruct = 0;
    m_nibbleCounter = 0;
}

void TransferLayer::sendByte(uint8_t inByte) {

    m_connection.send3Bit((inByte >> 5) & 0x07);    // sende bits: 765.....
    m_connection.send3Bit((inByte >> 2) & 0x07);    // sende bits: ...432..
    m_connection.send3Bit((inByte & 0x03));         // sende bits: .....*10 (* wird generell auf 0 gesetzt)
}

bool TransferLayer::receiveByte(uint8_t& outByte) {
    uint8_t inbox = 0;

    if (!m_connection.getReceived3Bit(inbox)) {             // breche direkt ab, falls kein 3 Bit Paket anliegt
        return false;
    }

    switch (m_nibbleCounter) {
        case 0:
            m_currentByteConstruct = 0;                        // reset variable
            m_currentByteConstruct |= (inbox & 0x07) << 5;     // bits: 765.....
            m_nibbleCounter++;
            break;
        case 1:
            m_currentByteConstruct |= (inbox & 0x07) << 2;     // bits: ...432..
            m_nibbleCounter++;
            break;
        case 2:
            m_currentByteConstruct |= (inbox & 0x03);          // bits: ......10
            outByte = m_currentByteConstruct;
            m_nibbleCounter = 0;
            return true;                                       // fertich
    }
    return false;                                              // da kommt noch was
}
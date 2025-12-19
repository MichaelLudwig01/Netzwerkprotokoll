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

void TransferLayer::sendBytePriority(uint8_t inByte) {
    // HIGH-PRIORITY: Nutzt die Priority-Queue im ConnectionHandler
    m_connection.send3BitPriority((inByte >> 5) & 0x07);
    m_connection.send3BitPriority((inByte >> 2) & 0x07);
    m_connection.send3BitPriority((inByte & 0x03));
}

bool TransferLayer::receiveByte(uint8_t& outByte) {
    uint8_t inbox = 0;

    // ÄNDERUNG: 'while' statt 'if'.
    // Wir holen so lange 3-Bit-Pakete, bis die Queue leer ist ODER wir fertig sind.
    while (m_connection.getReceived3Bit(inbox)) {

        switch (m_nibbleCounter) {
            case 0:
                m_currentByteConstruct = 0;
                m_currentByteConstruct |= (inbox & 0x07) << 5;
                m_nibbleCounter++;
                break;
            case 1:
                m_currentByteConstruct |= (inbox & 0x07) << 2;
                m_nibbleCounter++;
                break;
            case 2:
                m_currentByteConstruct |= (inbox & 0x03);
                outByte = m_currentByteConstruct;
                m_nibbleCounter = 0;
                return true; // Byte fertig! Wir geben true zurück.
        }
    }
    
    // Wenn wir hier ankommen, war die Queue leer, bevor ein Byte fertig wurde.
    return false;
}
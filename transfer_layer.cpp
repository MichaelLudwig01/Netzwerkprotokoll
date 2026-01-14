#include "transfer_layer.h"
#include <iostream>

TransferLayer::TransferLayer(ConnectionHandler& handler) : m_connection(handler) {
    m_currentByteConstruct = 0;
    m_nibbleCounter = 0;
}

void TransferLayer::sendByte(uint8_t inByte) {

    m_connection.send3Bit((inByte >> 5) & 0x07);
    m_connection.send3Bit((inByte >> 2) & 0x07);
    m_connection.send3Bit((inByte & 0x03));
}

bool TransferLayer::receiveByte(uint8_t& outByte) {
    uint8_t inbox = 0;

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
                return true;
        }
    }

    return false;
}

void TransferLayer::resetRxState() {
    m_currentByteConstruct = 0;
    m_nibbleCounter = 0;
}
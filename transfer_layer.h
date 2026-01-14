#ifndef TRANSFER_LAYER_H
#define TRANSFER_LAYER_H

#include <cstdint>
#include "connection_handler.h"
#include <vector>

class TransferLayer {
private:
  ConnectionHandler& m_connection;
  uint8_t m_currentByteConstruct = 0;
  uint8_t m_nibbleCounter = 0;

public:
  explicit TransferLayer(ConnectionHandler& handler);

  void sendByte(uint8_t inByte);
  bool receiveByte(uint8_t& outByte);

  void resetRxState();
};

#endif //TRANSFER_LAYER_H

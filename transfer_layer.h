#ifndef TRANSFER_LAYER_H
#define TRANSFER_LAYER_H

#include <cstdint>
#include "connection_handler.h"
#include <vector>

class TransferLayer {
  private:
    ConnectionHandler& m_connection;                      // das m_ steht für Member und kommunizieren:
                                                          // 'Das gehört zur Klasse, es ist keine Variable.'
                                                          // (etabliere ich hier ausnahmsweise, weil die
                                                          // ConnectionHandler Aliases sonst verwirrend sind.)
    uint8_t m_currentByteConstruct = 0;
    uint8_t m_nibbleCounter = 0;

  public:
    explicit TransferLayer(ConnectionHandler& handler);   // auch Alias von ConnectionHandler, aber diesmal Parameter

    void sendByte(uint8_t inByte);                        //
    bool receiveByte(uint8_t& outByte);                   // true wenn vollständig erhalten
};

#endif //TRANSFER_LAYER_H

#ifndef TRANSFER_LAYER_H
#define TRANSFER_LAYER_H

#include <cstdint>
#include "connection_handler.h"
#include <vector>

struct controlByte {

  STX = 0x02, //startText
  ETX = 0x03, //endText
  SOH = 0x01, //startHeader
  EOT = 0x04  //Ende Übertragung

}

class TransferLayer {
  private:
    ConnectionHandler& m_connection;                      // das m_ steht für Member und kommunizieren:
                                                          // 'Das gehört zur Klasse, es ist keine Variable.'
                                                          // (etabliere ich hier ausnahmsweise, weil die
                                                          // ConnectionHandler Aliases sonst verwirrend sind.)
    uint8_t m_currentByteConstruct = 0;
    uint8_t m_nibbleCounter = 0;

    void sendByte(uint8_t inByte);
    bool receiveByte(uint8_t& outByte);
    
    void buildPackage(uint8_t[] input);
    uint8_t[] parsePackage();

  public:
    explicit TransferLayer(ConnectionHandler& handler);   // auch Alias von ConnectionHandler, aber diesmal Parameter

    void sendPayload(std::string input); 
    std::string getMessage();
};

#endif //TRANSFER_LAYER_H

//
// Methode zum setzen von sendeBits über outPortValue
// und einlesen von empfangeBits über inPortValue
//
// Bin mir nicht sicher, ob die Ports jetzt auch richtig sind.
// anordungn ist der leitungen ist nicht symetrisch, sondern
// so wie im in der Grafik im Obsiaden Dokument.




#include <b15f/b15f.h>

// Inlines um spezifische Bits aus einem Byte zu ziehen
inline uint8_t bit765(uint8_t value) { return (value >> 5) & 0x07;}    // 765.....
inline uint8_t bit432(uint8_t value) { return (value >> 2) & 0x07;}    // ...432..
inline uint8_t bit10 (uint8_t value) { return (value & 0x03) << 1;}    // .....10* (* wird generell auf 0 gesetzt)

// setze ausgangspins und gebe wert der eingangspins zurück
uint8_t sendeUndEmpfange(B15F& drv, uint8_t sendeBits) {
  // bereite vor sendeBits (mit taktleitung auf LOW)
  uint8_t outPortValue = (sendeBits & 0x07);

  // setze sendeBits (taktl. LOW)
  drv.setRegister(&PORTA, outPortValue);
  drv.delay_ms(1);

  // bereite vor sendeBits (taktl. HIGH)
  outPortValue |= (1 << 3);            // performater befehl um ....1... zu setzen

  // setze sendBits (taktl. HIGH)
  drv.setRegister(&PORTA, outPortValue);
  drv.delay_ms(1);

  // empfangeBits lesen (nur PA0-2 auswerten)
  uint8_t inPortValue = drv.readRegister(&PORTA) & 0x07;

  // bereite vor sendeBits (taktl. LOW)
  outPortValue &= ~(1 << 3);           // performanter befehl um ....0... zu setzen

  // setze sendeBits (taktl. LOW)
  drv.setRegister(&PORTA, outPortValue);
  drv.delay_ms(1);

  return inPortValue;
}

// inline lässt sich folgendermaßen anwenden:
//    uint8_t in1 = sendeUndEmpfange(drv, bit765(outByte));
//    uint8_t in2 = sendeUndEmpfange(drv, bit432(outByte));
//    uint8_t in3 = sendeUndEmpfange(drv, bit10 (outByte));


// Hinweise: sendBuffer = zu sendende Daten, recvBuffer = Array für empfangene Bytes, count = Länge
void transferTextAsSymbols(B15F& drv, const uint8_t* sendBuffer, uint8_t* recvBuffer, size_t count) {
  for(size_t i = 0; i < count; ++i) {
    uint8_t outByte = sendBuffer[i];

    // Sende und empfange jeweils (immer 3 Bits, bei Symbol 3 ist Bit2 ggf. immer 0)
    uint8_t in1 = sendeUndEmpfange(drv, bit765(outByte));
    uint8_t in2 = sendeUndEmpfange(drv, bit432(outByte));
    uint8_t in3 = sendeUndEmpfange(drv, bit10(outByte));

    // Zusammensetzen: Symbol 1 ([2:0]): 7..5, Symbol 2 ([2:0]): 4..2, Symbol 3 ([2:1]): 1..0, Bit0=0
    uint8_t inByte = 0;
    inByte |= (in1 & 0x07) << 5;
    inByte |= (in2 & 0x07) << 2;
    inByte |= (in3 & 0x06) >> 1; // Bit2/Bit1 der letzten Kette werden Bits 1,0

    recvBuffer[i] = inByte;
  }
}











#include <cstdint>
#include <vector>
#include <b15f/b15f.h>

using namespace std;

// Inlines um spezifische Bits aus einem Byte zu ziehen
inline uint8_t bit765(uint8_t value) { 
    return (value >> 5) & 0x07; // 765.....
}

inline uint8_t bit432(uint8_t value) { 
    return (value >> 2) & 0x07; // ...432..
}

inline uint8_t bit10(uint8_t value) { 
    return (value & 0x03) << 1;  // .....10* (* wird generell auf 0 gesetzt)
}


void printBin(uint8_t value){
    std::cout << "Write: Binär=" << std::bitset<3>(value)  // nur 3 Bits anzeigen
        << " Hex=0x" << std::hex << std::setw(2) << std::setfill('0')
        << static_cast<int>(value)
        << std::dec << std::endl;
}

// Hilfsfunktion: einzelne Leitungen auf HIGH setzen
uint8_t activateLines(const std::vector<int>& lines, uint8_t value) {
    uint8_t result = 0x00;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (value & (1 << i)) {
            result |= (1 << lines[i]);
        }
    }
    return result;
}

// Nibble auf die richtigen Leitungen schreiben, ohne andere Bits zu löschen
void writeNipple(B15F& drv, uint8_t nipple, bool isDevice1) {
    nipple &= 0b00000111; // nur die unteren 3 Bits verwenden

    uint8_t portVal = drv.getRegister(&PORTA); // aktuellen Portwert lesen

    if (isDevice1) {
        // Bits 1-3 löschen
        portVal &= ~(0b00000111);
        // Spiegelverkehrte Bits erzeugen
        uint8_t reversed = ((nipple & 0b001) << 2) |  // Bit0 -> Bit2
                           (nipple & 0b010) |         // Bit1 bleibt Bit1
                           ((nipple & 0b100) >> 2);   // Bit2 -> Bit0

        // neue Bits setzen
        portVal |= activateLines({0,1,2}, reversed);
    } else {
        // Bits 5-7 löschen
        portVal &= ~(0b11100000);
        // neue Bits setzen
        portVal |= activateLines({5,6,7}, nipple);
    }

    drv.setRegister(&PORTA, portVal);
}

// Wandelt einen String in ein Array von 3-Bit-Nipples (0-7) um
vector<uint8_t> stringToNipples(const string& input) {
    vector<uint8_t> result;
    for (char c : input) {
        // Beispiel: nur Ziffern '0' bis '7' zulassen
        if (c >= '0' && c <= '7') {
            result.push_back(static_cast<uint8_t>(c - '0'));
        } else {
            throw invalid_argument("String enthält Zeichen außerhalb 0-7");
        }
    }
    return result;
}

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
  uint8_t inPortValue = drv.getRegister(&PORTA) & 0x07;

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


/*int main() {
    // B15 initialisieren
    B15F& drv = B15F::getInstance();

    // Ports setzen (Bits 1–3 = Ausgang, 5–7 = Eingang, Beispiel)
    drv.setRegister(&DDRA, 0b00001110);  // nur Beispiel!

    // ---- Text vorbereiten ----
    const char* text = "Hallo B15! Was geht ab";
    size_t len = strlen(text);

    // Sendepuffer (ASCII → Bytes)
    uint8_t sendBuffer[64];
    memcpy(sendBuffer, text, len);

    // Puffer für empfangene Bytes
    uint8_t recvBuffer[64] = {0};

    cout << "Sende Text: " << text << endl;

    // ---- Übertragung ----
    transferTextAsSymbols(drv, sendBuffer, recvBuffer, len);

    // ---- Empfang ausgeben ----
    cout << "Empfangen:\n";
    for (size_t i = 0; i < len; ++i) {
        cout << recvBuffer[i] << "  (ASCII: '" 
             << static_cast<char>(recvBuffer[i]) << "')\n";
    }

    // Optional: als String zusammensetzen
    string receivedText(reinterpret_cast<char*>(recvBuffer), len);
    cout << "Empfangener Text komplett: " << receivedText << endl;

    return 0;
}*/

int main() {
    B15F& drv = B15F::getInstance();

    // Setze Leitungen 1-3 (Gerät1) und 5-7 (Gerät2) als Ausgang
    drv.setRegister(&DDRA, 0b11100111);
    
    // Setze Initiale Erkennung des Geräts
    bool geraet1 = true;

    // Zerlegung in Nipples
    string data = "01234567";
    try {
        vector<uint8_t> nipples = stringToNipples(data);

        cout << "Nipples: ";
        for (uint8_t n : nipples) {
            printBin(n);
        }
        cout << endl;
    } catch (const exception& e) {
        cerr << "Fehler: " << e.what() << endl;
    }


    uint8_t value = 0b000;

    while (true){
        value = 0b001;
        printBin(value);
        writeNipple(drv, value, geraet1);  // Gerät1, Nibble=1
        writeNipple(drv, value, false); // Gerät2, Nibble=1
        sleep(2);
        value = 0b000;
        printBin(value);
        writeNipple(drv, 0, geraet1);
        writeNipple(drv, 0, false);
        sleep(2);
    }

    return 0;
}
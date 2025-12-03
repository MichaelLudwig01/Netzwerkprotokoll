#include <cstdint>
#include <vector>
#include <b15f/b15f.h>
#include <iostream>
#include <bitset>
#include <iomanip>
#include <cstring>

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

// Hilfsfunktion: Bits binär ausgeben (3 Bit)
void printBin(uint8_t value){
    cout << "Write: Binär=" << bitset<3>(value)
         << " Hex=0x" << hex << setw(2) << setfill('0')
         << static_cast<int>(value)
         << dec << endl;
}

// Pins für Senden und Empfangen festlegen
const vector<int> SEND_PINS = {1,2,3};   // PA1-PA3 senden
const vector<int> RECV_PINS = {5,6,7};   // PA5-PA7 empfangen
const int CLOCK_PIN = 0;                 // PA0 als Taktleitung

// Setze ausgangspins und lese Empfangspins gleichzeitig
uint8_t sendeUndEmpfange(B15F& drv, uint8_t sendeBits) {
    sendeBits &= 0x07; // nur 3 Bits verwenden

    uint8_t portVal = drv.getRegister(&PORTA);

    // alte Sendepins löschen
    for(int pin : SEND_PINS)
        portVal &= ~(1 << pin);

    // neue Bits setzen
    for(size_t i=0; i<SEND_PINS.size(); ++i)
        if(sendeBits & (1 << i))
            portVal |= (1 << SEND_PINS[i]);

    // Takt LOW
    portVal &= ~(1 << CLOCK_PIN);
    drv.setRegister(&PORTA, portVal);
    drv.delay_ms(1);

    // Takt HIGH
    portVal |= (1 << CLOCK_PIN);
    drv.setRegister(&PORTA, portVal);
    drv.delay_ms(1);

    // Empfang: nur RECV_PINS
    uint8_t inBits = 0;
    uint8_t inPort = drv.getRegister(&PORTA);
    for(size_t i=0; i<RECV_PINS.size(); ++i)
        if(inPort & (1 << RECV_PINS[i]))
            inBits |= (1 << i);

    // Takt wieder LOW
    portVal &= ~(1 << CLOCK_PIN);
    drv.setRegister(&PORTA, portVal);
    drv.delay_ms(1);

    return inBits & 0x07;
}

// Wandelt einen String in ein Array von 3-Bit-Nipples (0-7) um
vector<uint8_t> stringToNipples(const string& input) {
    vector<uint8_t> result;
    for (char c : input) {
        if (c >= '0' && c <= '7') {
            result.push_back(static_cast<uint8_t>(c - '0'));
        } else {
            throw invalid_argument("String enthält Zeichen außerhalb 0-7");
        }
    }
    return result;
}

// Übertragung eines Buffers als 3-Bit-Symbole
void transferTextAsSymbols(B15F& drv, const uint8_t* sendBuffer, uint8_t* recvBuffer, size_t count) {
    for(size_t i = 0; i < count; ++i) {
        uint8_t outByte = sendBuffer[i];

        uint8_t in1 = sendeUndEmpfange(drv, bit765(outByte));
        uint8_t in2 = sendeUndEmpfange(drv, bit432(outByte));
        uint8_t in3 = sendeUndEmpfange(drv, bit10(outByte));

        uint8_t inByte = 0;
        inByte |= (in1 & 0x07) << 5;
        inByte |= (in2 & 0x07) << 2;
        inByte |= (in3 & 0x06) >> 1; // Bit2/Bit1 → Bits 1,0

        recvBuffer[i] = inByte;
    }
}

int main() {
    // B15 initialisieren
    B15F& drv = B15F::getInstance();

    // Ports setzen (Bits 1–3 = Ausgang, 5–7 = Eingang, PA0 Takt)
    drv.setRegister(&DDRA, 0b00001111);  // PA0,1,2,3,5,6,7 als Ausgang/Empfang passend

    // ---- Text vorbereiten ----
    const char* text = "Hallo B15!";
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
}

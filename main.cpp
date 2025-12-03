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

        // Senden
        uint8_t in1 = sendeUndEmpfange(drv, bit765(outByte)); // Sendet B7, B6, B5
        uint8_t in2 = sendeUndEmpfange(drv, bit432(outByte)); // Sendet B4, B3, B2
        uint8_t in3 = sendeUndEmpfange(drv, bit10(outByte));  // Sendet 0, B1, B0 (wobei 0 fest gesetzt ist)

        // Empfangen und Zusammenbauen (Die Bits, die wir senden, werden zurückgespiegelt)
        uint8_t inByte = 0;

        // 1. Nibble (Bits 7,6,5)
        inByte |= (in1 & 0x07) << 5;

        // 2. Nibble (Bits 4,3,2)
        inByte |= (in2 & 0x07) << 2;

        // 3. Nibble (Bits 1,0) - KORRIGIERT
        inByte |= (in3 >> 1) & 0x03;

        recvBuffer[i] = inByte;
    }
}

void receiver_simple_loop(B15F& drv, size_t count) {
    // Hier müsste die Logik aus dem receiver_thread hin
    // Da dies komplex ist, lassen wir es vorerst, aber es ist der fehlende Teil!
    // Wenn das Partnerboard ebenfalls diesen Code läuft, wird es nichts Korrektes empfangen.
    std::cerr << "ACHTUNG: Es fehlt hier der dedizierte Empfänger-Loop." << std::endl;
}

int main(int argc, char* argv[]) {
    // B15 initialisieren
    B15F& drv = B15F::getInstance();

    // Ports setzen (Bits 1–3 = Ausgang, 5–7 = Eingang, PA0 Takt)
    drv.setRegister(&DDRA, 0b00001111); // PA0,1,2,3,5,6,7 als Ausgang/Empfang passend

    if (argc > 1 && strcmp(argv[1], "RECV") == 0) {
        // Starte als einfacher Empfänger (FEHLENDE LOGIK!)
        std::cerr << "Starte als Empfänger (Nur zur Demonstration, Empfangslogik fehlt)." << std::endl;
        // ... hier müsste die Endlos-Empfangs-Logik hin
        return 0;
    }

    // Ansonsten: Starte als Sender (wie bisher)

    const char* text = "Hallo B15!";
    // ... Rest des Sender-Codes (wie bisher)

    // ...
    return 0;
}

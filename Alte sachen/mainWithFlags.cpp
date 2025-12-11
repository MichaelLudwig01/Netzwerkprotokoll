#include <cstdint>
#include <vector>
#include <b15f/b15f.h>

using namespace std;

enum class DeviceRole { Device1, Device2 };
DeviceRole role = DeviceRole::Device1; // z.B. über Kommandozeile setzen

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

uint8_t sendeUndEmpfange(B15F& drv, uint8_t sendeBits, DeviceRole role) {
    uint8_t outPortValue = drv.getRegister(&PORTA);

    if(role == DeviceRole::Device1) {
        outPortValue &= ~(0b00001110); // Bits 1-3 löschen
        outPortValue |= (sendeBits & 0x07) << 1; // Bits 1-3 setzen
    } else {
        outPortValue &= ~(0b11100000); // Bits 5-7 löschen
        outPortValue |= (sendeBits & 0x07) << 5; // Bits 5-7 setzen
    }

    // Taktleitung (PA0 oder PA3, je nach Hardware) HIGH/LOW wie vorher
    outPortValue &= ~(1 << 0);
    drv.setRegister(&PORTA, outPortValue);
    drv.delay_ms(1);
    outPortValue |= (1 << 0); // Takt HIGH
    drv.setRegister(&PORTA, outPortValue);
    drv.delay_ms(1);

    // Daten vom jeweils anderen Device lesen
    uint8_t inPortValue = drv.getRegister(&PORTA);
    uint8_t inBits;
    if(role == DeviceRole::Device1)
        inBits = (inPortValue >> 5) & 0x07; // Device2 sendet über Bits 5-7
    else
        inBits = (inPortValue >> 1) & 0x07; // Device1 sendet über Bits 1-3

    // Takt wieder LOW
    outPortValue &= ~(1 << 0);
    drv.setRegister(&PORTA, outPortValue);
    drv.delay_ms(1);

    return inBits;
}


// Hinweise: sendBuffer = zu sendende Daten, recvBuffer = Array für empfangene Bytes, count = Länge
void transferTextAsSymbols(B15F& drv, const uint8_t* sendBuffer,
                           uint8_t* recvBuffer, size_t count, DeviceRole role) {
    for(size_t i = 0; i < count; ++i) {
        uint8_t outByte = sendBuffer[i];

        uint8_t in1 = sendeUndEmpfange(drv, bit765(outByte), role);
        uint8_t in2 = sendeUndEmpfange(drv, bit432(outByte), role);
        uint8_t in3 = sendeUndEmpfange(drv, bit10(outByte), role);

        uint8_t inByte = 0;
        inByte |= (in1 & 0x07) << 5;
        inByte |= (in2 & 0x07) << 2;
        inByte |= (in3 & 0x06) >> 1;

        recvBuffer[i] = inByte;
    }
}




int main(int argc, char* argv[]) {
    if(argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <1|2>" << std::endl;
        return 1;
    }

    DeviceRole role = (std::string(argv[1]) == "1") ? DeviceRole::Device1 : DeviceRole::Device2;

    B15F& drv = B15F::getInstance();

    // DDRA: Bits 1-3 Ausgang für Device1, Bits 5-7 Ausgang für Device2
    if(role == DeviceRole::Device1)
        drv.setRegister(&DDRA, 0b00001110);
    else
        drv.setRegister(&DDRA, 0b11100000);

    const char* text = (role == DeviceRole::Device1) ? "Hallo Device2" : "Antwort!";
    size_t len = strlen(text);

    uint8_t sendBuffer[64];
    memcpy(sendBuffer, text, len);

    uint8_t recvBuffer[64] = {0};

    transferTextAsSymbols(drv, sendBuffer, recvBuffer, len, role);

    std::cout << "Empfangen:\n";
    for(size_t i = 0; i < len; ++i)
        std::cout << static_cast<int>(recvBuffer[i]) << " ('" << static_cast<char>(recvBuffer[i]) << "')\n";

    return 0;
}

//
// Created by Florian Fischer on 03.12.25.
//

#include "b15fProtokollTest_01.h"

#include <cstdint>
#include <vector>
#include <string>
#include <iostream>
#include <iomanip>
#include <bitset>
#include <stdexcept>
#include <thread>
#include <chrono>

// --- Pin-Konfiguration zentral! ---
struct PinConfig {
    // Liste der zu benutzenden Leitungen pro Gerät (indexierte Reihenfolge: Bit 0 → lines[0] ...)
    std::vector<int> device1_lines{1, 2, 3};
    std::vector<int> device2_lines{5, 6, 7};
};

// Hilfsfunktion für Bit-Operationen (wie gehabt)
inline uint8_t bit765(uint8_t value) { return (value >> 5) & 0x07; }
inline uint8_t bit432(uint8_t value) { return (value >> 2) & 0x07; }
inline uint8_t bit10 (uint8_t value) { return (value & 0x03) << 1; }

void printBin(uint8_t value){
    std::cout << "Write: Binär=" << std::bitset<3>(value)  // nur 3 Bits anzeigen
              << " Hex=0x" << std::hex << std::setw(2) << std::setfill('0')
              << static_cast<int>(value)
              << std::dec << std::endl;
}

// Pin-Aktivierung abstrakt: für jede beliebige Leitungskombi nutzbar!
uint8_t activateLines(const std::vector<int>& lines, uint8_t value) {
    uint8_t result = 0x00;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (value & (1 << i)) {
            result |= (1 << lines[i]);
        }
    }
    return result;
}

struct SimDevice {
    uint8_t PORTA{};
    uint8_t DDRA{};

    uint8_t getRegister(uint8_t* reg) {
        if (reg == &PORTA) return PORTA;
        if (reg == &DDRA)  return DDRA;
        return 0;
    }
    void setRegister(uint8_t* reg, uint8_t value) {
        if (reg == &PORTA) PORTA = value;
        if (reg == &DDRA)  DDRA  = value;
    }
};

// Jetzt per PinConfig beliebige Pinzuordnungen!
void writeNipple(SimDevice& dev, uint8_t nipple, const std::vector<int>& lines) {
    nipple &= 0b00000111; // nur die unteren 3 Bits verwenden
    uint8_t portVal = dev.getRegister(&dev.PORTA);

    // Vorbelegung aller Zielbits mit 0 ("löschen", entspricht Maske)
    for (int pin : lines) { portVal &= ~(1 << pin); }
    // Setze gewünschte Bits
    portVal |= activateLines(lines, nipple);

    dev.setRegister(&dev.PORTA, portVal);
    std::cout << "[SimDevice] PORTA jetzt: 0b" << std::bitset<8>(portVal) << std::endl;
}

std::vector<uint8_t> stringToNipples(const std::string& input) {
    std::vector<uint8_t> result;
    for (char c : input) {
        if (c >= '0' && c <= '7') result.push_back(static_cast<uint8_t>(c - '0'));
        else throw std::invalid_argument("String enthält Zeichen außerhalb 0-7");
    }
    return result;
}

int main() {
    PinConfig config;

    // Um die Pinbelegung zu ändern, nur hier anpassen! z.B.:
    // config.device1_lines = {0, 1, 2};   // andere Pins, falls nötig

    SimDevice dev;
    // Optional: DDRA Bits setzen (Simulation)
    dev.setRegister(&dev.DDRA, 0b11101110);

    std::string data = "01234567";
    try {
        auto nipples = stringToNipples(data);
        std::cout << "Nipples:\n";
        for (uint8_t n : nipples) printBin(n);
        std::cout << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "Fehler: " << e.what() << std::endl;
    }

    uint8_t value = 0b000;
    for(int i = 0; i < 2; ++i){
        value = 0b101;
        printBin(value);
        writeNipple(dev, value, config.device1_lines); // Gerät 1
        writeNipple(dev, value, config.device2_lines); // Gerät 2
        std::this_thread::sleep_for(std::chrono::seconds(1));

        value = 0b010;
        printBin(value);
        writeNipple(dev, value, config.device1_lines);
        writeNipple(dev, value, config.device2_lines);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    std::cout << "Simulation beendet.\n";
    return 0;
}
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
        portVal &= ~(0b00001110);
        // neue Bits setzen
        portVal |= activateLines({1,2,3}, nipple);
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

int main() {
    B15F& drv = B15F::getInstance();

    // Setze Leitungen 1-3 (Gerät1) und 5-7 (Gerät2) als Ausgang
    drv.setRegister(&DDRA, 0b11101110);
    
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
        value = 0b111;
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
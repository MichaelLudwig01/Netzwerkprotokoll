#include <cstdint>
#include <vector>
#include <b15f/b15f.h>

using namespace std;

struct PinConfig {
    std::vector<int>SendePins{0,1,2,3}; // beinhaltet auch Takt Pins
    std::vector<int>EmpfangsPins{4,5,6,7}; // beinhaltet auch Takt Pins
    int SendeTaktPin = 3;
    int EmpfangsTaktPin = 4;
};

// Gibt aus einer Liste von Pins (0–7) die passende 8-Bit-Maske zurück
uint8_t makeMask(const std::vector<int>& pins) {
    uint8_t mask = 0;
    for (int pin : pins) {
        if (pin >= 0 && pin < 8) {
            mask |= (1 << pin);
        }
    }
    return mask;
}

int main() {
    B15F& drv = B15F::getInstance();
    PinConfig cfg;

    uint8_t sendeMask   = makeMask(cfg.SendePins);    // -> 0000 1111
    uint8_t empfangMask = makeMask(cfg.EmpfangsPins); // -> 1111 0000

    cout << "Sende-Maske:   "   << bitset<8>(sendeMask)   << endl;
    cout << "Empfang-Maske: "   << bitset<8>(empfangMask) << endl;

    // Sende Register setzen
    drv.setRegister(&DDRA, sendeMask);

    return 0;
}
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

uint8_t getHex(const std::vector<int>& lines, uint8_t value) {
    uint8_t result = 0x00;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (value & (1 << i)) {
            result |= (1 << lines[i]);
        }
    }
    return result;
}


int main() {
    B15F& drv = B15F::getInstance();
    PinConfig cfg;

    drv.setRegister(&DDRA, getHex(cfg.SendePins, 0b1111));
    
    return 0;
}
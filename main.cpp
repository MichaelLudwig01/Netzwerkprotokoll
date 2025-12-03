#include <cstdint>
#include <vector>
#include <b15f/b15f.h>

using namespace std;

struct PinConfig {
    std::vector<int>SendePins{0,1,2};
    std::vector<int>EmpfangsPins{5,6,7};
    int SendeTaktPin = 3;
    int EmpfangsTaktPin = 4;
};

inline uint8_t bildeMask(uint8_t value){ return (0b00000001) << value;}

int main() {
    B15F& drv = B15F::getInstance();
    PinConfig cfg;

    

    drv.setRegister(&DDRA, );
    
    return 0;
}
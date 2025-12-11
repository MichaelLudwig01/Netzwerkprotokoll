#include <iostream>
#include <iomanip>
#include <cstdint>
#include <b15f/b15f.h>

using namespace std;

int main() {
    // B15F-Instanz
    B15F& drv = B15F::getInstance();

    // PortA als Eingang konfigurieren (alle 8 Bits)
    drv.setRegister(&DDRA, 0x00);   // 0 = Eingang
    drv.setRegister(&PORTA, 0xFF);  // Pull-Up aktivieren

    cout << "Starte Empfang auf 8 Leitungen...\n";

    while (true) {
        uint8_t value = drv.getRegister(&PINA);  // lese alle 8 Leitungen

        cout << "Empfangen: 0x"
             << hex << setw(2) << setfill('0') << static_cast<int>(value)
             << " | Binär: "
             << bitset<8>(value)
             << dec << endl;

        drv.delay_ms(100); // kleine Pause, sonst wird zu schnell ausgegeben
    }

    return 0;
}

//make main OBJECTS=empfangen.o OUT=empfangen.elf

#include <iostream>
#include <b15f/b15f.h>
#include <string>
#include <fstream>
#include <sstream>
#include <stdexcept>

using namespace std;

std::string readFileToString(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Kann Datei nicht öffnen: " + path);
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}

void senden(B15F& drv) {
    // PortA komplett als Ausgang (8 Bit)
    drv.setRegister(&DDRA, 0xFF);
    uint8_t counter = 0;   // 8-Bit Zähler

    while (1) {
        cout << "PORTA sendet: " << (int)counter << endl;
        drv.setRegister(&PORTA, counter);   // 8-Bit-Wert ausgeben
        counter = counter + 1;   // Überlauf passiert automatisch (0→255→0)
        drv.delay_ms(100);
    }
}

void empfangen(B15F& drv) {
    // Alles Eingang (Port A = Input)
    drv.setRegister(&DDRA, 0x00);
    // alle 8 Pins auf Lesen stellen
    drv.setRegister(&PORTA, 0xFF);
    // sicherstellung, dass interne Pull-ups an sind ... mutmaßlich unnötig.

    while (1) {
        uint8_t raw = drv.getRegister(&PINA);
        cout << "Empfangen (raw): " << (int)raw << endl;
        drv.delay_ms(50);
    }
}

int main ()
{
    B15F& drv = B15F::getInstance();

	cout << "Eingelesene Datei:\n" << readFileToString("Dateien/test") << endl;

    senden(drv);

    return 0;
}


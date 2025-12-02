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

// Nur so zum sehen, Daten können direkt auch vom Stirng aus auf die Leitungen geschrieben werden
std::string toBinaryString(const std::string& data) {
    std::string out;
    out.reserve(data.size() * 9);

    for (size_t i = 0; i < data.size(); ++i) {
        unsigned char c = data[i];

        for (int bit = 7; bit >= 0; --bit) {
            out.push_back((c & (1 << bit)) ? '1' : '0');
        }

        if (i < data.size() - 1)
            out.push_back(' ');
    }

    return out;
}

void sendenString(B15F& drv, const std::string& input) {
    drv.setRegister(&DDRA, 0xFF);  // PortA als Ausgang

    for (unsigned char c : input) {
        cout << "Sende Byte: " << (int)c << endl;
        drv.setRegister(&PORTA, c);  // EIN Byte ausgeben
        drv.delay_ms(5);
    }
}

void senden8Bit(B15F& drv) {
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

void empfangen8Bit(B15F& drv) {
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

    std::string eingabe = readFileToString("Dateien/test");

	cout << "Eingelesene Datei:\n" << eingabe << endl;

    cout << "Kompilliert in Binär:\n" << toBinaryString(eingabe) << endl;

    senden8Bit(drv);

    return 0;
}
#include <iostream>
#include <iomanip>
#include <bitset>
#include "BusImplementations.h"

int main() {
#ifdef USE_ARDUINO
    uint8_t dataPins[3] = {2,3,4};
    uint8_t syncPin = 5;
    ArduinoBus3Data1Sync bus(dataPins, syncPin);
#else
    B15Bus3Data1Sync bus;
#endif

    bus.begin();

    uint8_t counter = 0;  // 3-Bit Zähler
    bool sync = true;

    std::cout << "Counter | Send Symbol | Send Bin | Recv Symbol | Recv Bin" << std::endl;
    std::cout << "--------+-------------+----------+-------------+---------"<< std::endl;

    while (true) {
        uint8_t sendSymbol = counter & 0x07;
        uint8_t recvSymbol = 0;
        bool recvSync = false;

        // Senden
        bus.sendSymbol(sendSymbol, sync);
        bus.waitForClock();

#ifndef USE_ARDUINO
        // Empfangen nur für PC/B15
        bus.receiveSymbol(recvSymbol, recvSync);

        // Ausgabe Tabelle mit Dezimal + Binär
        std::cout << "   " << std::setw(3) << (int)counter
                  << "   |     " << std::setw(3) << (int)sendSymbol
                  << "    |   " << std::bitset<3>(sendSymbol)
                  << "    |     " << std::setw(3) << (int)recvSymbol
                  << "    | " << std::bitset<3>(recvSymbol)
                  << std::endl;
#endif

        counter = (counter + 1) & 0x07;
        bus.waitForClock();
    }

    return 0;
}
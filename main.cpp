#include <iostream>
#include <csignal>
#include <thread>
#include <b15f/b15f.h>
#include "connection_handler.h" // Unsere eigene Header-Datei

using namespace std;

// Signal Handler bleibt global (oder statisch), da er vom System aufgerufen wird
void signalHandler(int signum) {
    B15F& drv = B15F::getInstance();
    drv.setRegister(&PORTA, 0x00);
    cout << "\n[Interrupt] Programm beendet. Pins auf LOW gesetzt." << endl;
    exit(signum);
}

int main() {
    // 1. Signal Handler registrieren
    signal(SIGINT, signalHandler);

    // 2. Setup
    B15F& drv = B15F::getInstance();
    PinConfig cfg;

    // 3. Verbindungsobjekt erstellen
    ConnectionHandler conn(cfg, drv);

    // 4. Verbinden
    conn.connect();

    // 5. Loop
    while(true) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    return 0;
}
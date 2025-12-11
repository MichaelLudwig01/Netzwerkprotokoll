#include <iostream>
#include <csignal>
#include <thread>
#include <atomic>
#include <string>       // Wichtig für Eingabe von ganzen Wörtern/Zahlen
#include <b15f/b15f.h>
#include "connection_handler.h"

using namespace std;

ConnectionHandler* globalConn = nullptr;
std::atomic<bool> keepRunning(true);

// --- Signal Handler für Strg+C ---
void signalHandler(int signum) {
    keepRunning = false;
    if (globalConn) {
        globalConn->stop();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    B15F::getInstance().setRegister(&PORTA, 0x00);
    cout << "\n[Interrupt] Programm beendet." << endl;
    exit(signum);
}

// --- TEST-LOOP (Simuliert die Datenquelle) ---
// Hier können Zahlen (0-127) eingegeben werden, die direkt an send3Bit gehen.
// --- TEST-LOOP (Binär-Modus) ---
void testLoop(ConnectionHandler* conn) {
    string input;

    while (keepRunning) {
        cin >> input;

        if (input == "q") {
            cout << "[Test]: Beenden..." << endl;
            keepRunning = false;
            exit(0);
        }
        else {
            try {
                // HIER IST DIE ÄNDERUNG: Basis 2 für Binär-Strings
                int val = stoi(input, nullptr, 2);

                if (val > 7) {
                    cout << "[Test Warning]: Wert " << val << " > 7. Wird maskiert." << endl;
                }

                conn->send3Bit((uint8_t)val);
                // Ausgabe zeigt jetzt den interpretierten Dezimalwert (z.B. Eingabe "110" -> Wert 6)
                cout << "[Test]: Sende Binär " << input << " (Wert: " << (val & 0x07) << ")" << endl;

            } catch (...) {
                cout << "[Error]: Bitte Binär (000-111) oder 'q' eingeben." << endl;
            }
        }
    }
}

int main() {
    // 1. Signal Handler
    signal(SIGINT, signalHandler);

    // 2. Setup
    B15F& drv = B15F::getInstance();
    PinConfig cfg;
    ConnectionHandler conn(cfg, drv);
    globalConn = &conn;

    // 3. Handshake
    conn.connect();

    // 4. Worker Thread starten (Kommunikation)
    conn.start();

    // 5. Test Thread starten (Tastatur)
    // HIER: testLoop statt inputLoop
    std::thread inputThread(testLoop, &conn);
    inputThread.detach();

    cout << "--- SYSTEM BEREIT ---" << endl;
    cout << "Gib eine Zahl ein (z.B. 5, 3, 7) und druecke Enter zum Senden." << endl;
    cout << "Gib 'q' ein und druecke Enter zum Beenden." << endl;

    // 6. Main Loop (Nur Anzeige)
    while(keepRunning) {
        uint8_t dataIn;
        if (conn.getReceived3Bit(dataIn)) {
            if (dataIn != 0) {
                cout << "-> EMPFANGEN: " << (int)dataIn << endl;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    conn.stop();
    return 0;
}
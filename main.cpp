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

    // 4. Worker Thread starten (Kommunikation läuft jetzt im Hintergrund!)
    conn.start();

    cout << "[Info]: SYSTEM BEREIT" << endl;
    cout << "[Info]: Sende jede Sekunde den Wert 5 (101) und empfange Daten..." << endl;

    // Zähler für die Zeitsteuerung (damit nicht zu schnell gesendet wird)
    auto lastSend = std::chrono::steady_clock::now();

    while(keepRunning) {
        // 1. SENDEN
        auto now = std::chrono::steady_clock::now();
        // Sende nur einmal pro Sekunde
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSend).count() >= 1000) {
            uint8_t valueToSend = 5; // Der Wert 5 (Binär 101)

            // HIER IST DIE KERNAUFRUF zum Senden des 3-Bit-Pakets in die Queue
            conn.send3Bit(valueToSend);

            cout << "\n[SENDEN]: Sende 3-Bit-Wert: " << (int)valueToSend << "!" << endl;
            lastSend = now;
        }

        // 2. EMPFANGEN
        uint8_t dataIn;
        // HIER IST DER KERNAUFRUF zum Abholen der Daten aus dem Puffer
        if (conn.getReceived3Bit(dataIn)) {
            // Wenn der Handler ein Paket aus dem Bus gezogen hat, wird es hier angezeigt.
            // Die 3 Bit werden anschließend im Buffer gelöscht, unbedingt selbst speichern
            cout << "[EMPFANGEN]: " << (int)dataIn;

            // Zusatz-Info (für Debugging des Escape-Protokolls)
            if (dataIn == ConnectionHandler::CMD_ESC) cout << " (Das ist das ESCAPE-Zeichen 7)";
            if (dataIn == 0) cout << " (Das ist die NULL)";

            cout << endl;
        }

        // Entlastung für die CPU - bei Bedarf runterpegeln
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    conn.stop();
    return 0;
}

/*int main() {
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

    // Thread starten
    std::thread inputThread(testLoop, &conn);
    inputThread.detach();

    cout << "--- SYSTEM BEREIT ---" << endl;
    cout << "Du kannst jetzt ALLES senden: 000 bis 111." << endl;

    while(keepRunning) {
        uint8_t dataIn;
        if (conn.getReceived3Bit(dataIn)) {
            cout << "-> EMPFANGEN: " << (int)dataIn;

            // Zusatz-Info für dich zur Kontrolle
            if (dataIn == 0) cout << " (Das ist die NULL)";
            if (dataIn == 7) cout << " (Das ist die SIEBEN)";
            cout << endl;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    conn.stop();
    return 0;
}*/
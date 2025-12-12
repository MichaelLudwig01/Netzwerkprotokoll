#include <iostream>
#include <csignal>
#include <thread>
#include <atomic>
#include <chrono>
#include <b15f/b15f.h>

#include "connection_handler.h"
#include "monitor.h"

using namespace std;

// Globale Variablen
ConnectionHandler* globalConn = nullptr;
std::atomic<bool> keepRunning(true);

// Signal Handler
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

int main() {
    // 1. Setup
    signal(SIGINT, signalHandler);
    B15F& drv = B15F::getInstance();
    PinConfig cfg;
    SystemConfig sysCfg{};

    ConnectionHandler conn(cfg, drv, sysCfg);
    globalConn = &conn;

    Monitor monitor; // Instanz der neuen Klasse

    // 2. Start
    conn.connect();
    conn.start();

    // 3. Ausgabe
    monitor.printHeader();
    auto lastSend = std::chrono::steady_clock::now();

    //TestData
    // --- TESTDATEN-DEFINITION ---
    // Array mit allen 3-Bit-Werten (0 bis 7)
    const uint8_t testData[] = {0, 1, 2, 3, 4, 5, 6, 7};
    const size_t testDataSize = sizeof(testData) / sizeof(testData[0]);
    size_t testDataIndex = 0; // Index für die aktuelle Position im Array

    // 4. Loop
    while(keepRunning) {

        // --- SENDEN (1x pro Sekunde) ---
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSend).count() >= 1000) {

            // 1. Wert aus dem Array holen
            uint8_t val = testData[testDataIndex];

            // 2. Senden
            conn.send3Bit(val);
            monitor.logSend(val);

            // 3. Index erhöhen und "wrap around" (Modulo-Funktion)
            testDataIndex = (testDataIndex + 1) % testDataSize;

            //Test Log
            monitor.logMessage("[Info] Achtung: ESC Sequenz erkannt!");

            lastSend = now;
        }

        // --- EMPFANGEN (Polling) ---
        uint8_t dataIn;
        if (conn.getReceived3Bit(dataIn)) {
            monitor.logRecv(dataIn);
        }

        // Entlastung für die CPU
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    conn.stop();
    return 0;
}
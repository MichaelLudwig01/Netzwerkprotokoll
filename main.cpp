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

    // 4. Loop
    while(keepRunning) {
        // --- SENDEN (1x pro Sekunde) ---
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSend).count() >= 1000) {
            uint8_t val = 5;
            conn.send3Bit(val);
            monitor.logSend(val);
            lastSend = now;
        }

        // --- EMPFANGEN (Polling) ---
        uint8_t dataIn;
        if (conn.getReceived3Bit(dataIn)) {
            monitor.logRecv(dataIn);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    conn.stop();
    return 0;
}
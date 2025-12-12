#include <iostream>
#include <csignal>
#include <thread>
#include <atomic>
#include <chrono>
#include <array>
#include <b15f/b15f.h>

#include "connection_handler.h"
#include "monitor.h"

using namespace std;

ConnectionHandler* globalConn = nullptr;
std::atomic<bool> keepRunning(true);

void signalHandler(int signum) {
    keepRunning = false;
    if (globalConn) globalConn->stop();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    B15F::getInstance().setRegister(&PORTA, 0x00);
    cout << "\n[Interrupt] Programm beendet." << endl;
    exit(signum);
}

int main() {
    signal(SIGINT, signalHandler);
    B15F& drv = B15F::getInstance();
    PinConfig cfg;
    SystemConfig sysCfg{};
    sysCfg.workLoopCyclePauseMs = 500;
    sysCfg.handshakeTimeoutSec = 5;

    Monitor monitor;
    ConnectionHandler conn(cfg, drv, sysCfg, monitor);
    globalConn = &conn;

    // --- PHASE 1: Handshake (Text-Modus) ---
    monitor.printHeader();
    monitor.logMessage("=== SYSTEM INITIALISIERUNG ===");

    // Hier warten wir blockierend, bis die Verbindung wirklich steht.
    // Dank der Änderung in connection_handler.cpp wartet er am Ende auch 500ms,
    // damit der Partner sicher bereit ist.
    if (conn.connect()) {

        // --- PHASE 2: Monitor Setup (Verbindung ist da!) ---
        monitor.logMessage("[Info] Handshake erfolgreich.");

        // --- PHASE 3: Worker starten ---
        // Erst JETZT, wo alles bereit ist, lassen wir den Thread loslegen.
        conn.start();
    }
    else {
        cerr << "Fehler beim Verbindungsaufbau!" << endl;
        return -1;
    }

    // --- TESTDATEN ---
    const uint8_t testData[] = {0, 1, 2, 3, 4, 5, 6, 7};
    const size_t testDataSize = sizeof(testData) / sizeof(testData[0]);
    size_t testDataIndex = 0;
    auto lastSend = std::chrono::steady_clock::now();

    // --- LOOP ---
    while(keepRunning) {
        auto now = std::chrono::steady_clock::now();

        // Senden
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSend).count() >= 1000) {
            uint8_t val = testData[testDataIndex];
            conn.send3Bit(val);
            testDataIndex = (testDataIndex + 1) % testDataSize;
            lastSend = now;
        }

        // Empfangen
        /*uint8_t dataIn;
        if (conn.getReceived3Bit(dataIn)) {
            monitor.logRecv(dataIn);
        }*/

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    conn.stop();
    return 0;
}
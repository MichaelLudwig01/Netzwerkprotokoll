#include <iostream>
#include <csignal>
#include <thread>
#include <atomic>
#include <chrono>
#include <array>
#include <string>           // NEU: Für Text-Versand
#include <b15f/b15f.h>

#include "connection_handler.h"
#include "monitor.h"
#include "transfer_layer.h" // NEU: Dein Layer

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

    // WICHTIG: Zum Testen setzen wir das schneller, sonst wartest du
    // pro Zeichen (3 Pakete) ewig (3 * 500ms = 1.5 Sekunden pro Buchstabe!)
    // Wenn es stabil läuft, setz es runter auf 10ms oder 0.
    sysCfg.workLoopCyclePauseMs = 100;
    sysCfg.handshakeTimeoutSec = 5;

    Monitor monitor;
    ConnectionHandler conn(cfg, drv, sysCfg, monitor);

    // NEU: Dein TransferLayer wird auf den ConnectionHandler gesetzt
    TransferLayer transfer(conn);

    globalConn = &conn;

    // --- PHASE 1: Handshake ---
    monitor.printHeader();
    monitor.logMessage("=== SYSTEM INITIALISIERUNG ===");

    if (conn.connect()) {
        monitor.logMessage("[Info] Handshake erfolgreich.");
        conn.start();
    }
    else {
        cerr << "Fehler beim Verbindungsaufbau!" << endl;
        return -1;
    }

    // --- TESTDATEN (Jetzt echter Text!) ---
    string testMessage = "Hello World ";
    size_t charIndex = 0;
    auto lastSend = std::chrono::steady_clock::now();

    cout << "\n[Main] Starte Full-Duplex Test. Sende: " << testMessage << endl;

    // --- LOOP ---
    while(keepRunning) {
        auto now = std::chrono::steady_clock::now();

        // --- SENDEN (Über deinen Layer) ---
        // Sende alle 500ms ein Zeichen
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSend).count() >= 500) {

            // Wir holen uns den aktuellen Buchstaben
            char charToSend = testMessage[charIndex];

            // Wir nutzen DEINEN Layer (sendet 3 Pakete im Hintergrund)
            // Cast auf uint8_t ist sauberer, aber char geht auch implizit
            transfer.sendByte((uint8_t)charToSend);

            // Debug Ausgabe
            cout << " >> Sende: " << charToSend << endl;

            // Nächstes Zeichen vorbereiten
            charIndex = (charIndex + 1) % testMessage.length();
            lastSend = now;
        }

        // --- EMPFANGEN (Über deinen Layer) ---
        uint8_t receivedByte;

        // receiveByte setzt die 3-Bit-Schnipsel wieder zusammen.
        // Es gibt erst 'true' zurück, wenn 3 Schnipsel da waren und das Byte fertig ist.
        if (transfer.receiveByte(receivedByte)) {

            // Ausgabe: Wir casten zurück zu char, damit wir Text sehen
            cout << " << Empfangen: " << (char)receivedByte << " (" << (int)receivedByte << ")" << endl;
        }

        // Kurze Pause für die CPU
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    conn.stop();
    return 0;
}
#include <iostream>
#include <csignal>
#include <thread>
#include <atomic>
#include <chrono>
#include <b15f/b15f.h>

#include "connection_handler.h"
#include "monitor.h"
#include "transfer_layer.h"
#include "message_layer.h"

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

    string myTextInput;
    std::cout << "Geben Sie die Nachricht ein, die alle 5 Sekunden gesendet werden soll: ";
    std::getline(std::cin, myTextInput);

    // 1. Setup
    signal(SIGINT, signalHandler);
    B15F& drv = B15F::getInstance();
    PinConfig cfg;
    SystemConfig sysCfg{};
    sysCfg.workLoopCyclePauseMs = 50; 

    Monitor monitor;
    monitor.printHeader();
    
    ConnectionHandler conn(cfg, drv, sysCfg, monitor);
    TransferLayer transfer(conn);
    
    // HIER kommt der neue Manager ins Spiel
    MessageLayer messenger(transfer, monitor);

    globalConn = &conn;

    monitor.logMessage("=== SYSTEM START ===");

    if (conn.connect()) {
        monitor.logMessage("[Info] Verbunden. Protokoll läuft.");
        conn.start();
    } else {
        return -1;
    }

    // Zeitmessung für automatisches Senden
    auto lastSendTime = std::chrono::steady_clock::now();

    monitor.logMessage("[Main] Loop gestartet.");

    while(keepRunning) {
        
        // 1. UPDATE (Empfangen & Fehlerkorrektur verwalten)
        string incomingMsg;
        if (messenger.update(incomingMsg)) {
            // Nur wenn wirklich eine neue Nachricht da ist, tun wir was damit
            // (Das Loggen hat der MessageLayer schon erledigt, aber wir könnten hier antworten)
             monitor.logMessage("[APP] Nachricht verarbeitet: " + incomingMsg);
        }

        // 2. SENDEN (Beispiel: Alle 5 Sekunden)
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSendTime).count() >= 5000) {
            
            // So einfach ist senden jetzt:
            messenger.sendMessage(myTextInput);
            
            lastSendTime = now;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    conn.stop();
    return 0;
}
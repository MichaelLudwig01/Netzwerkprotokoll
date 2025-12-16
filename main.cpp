#include <iostream>
#include <csignal>
#include <thread>
#include <atomic>
#include <chrono>
#include <array>
#include <string>
#include <vector>           // WICHTIG für den Buffer
#include <b15f/b15f.h>

#include "connection_handler.h"
#include "monitor.h"
#include "transfer_layer.h"
#include "protocol.h"       // Dein neues Protokoll

using namespace std;

ConnectionHandler* globalConn = nullptr;
std::atomic<bool> keepRunning(true);

// Signal Handler für sauberes Beenden bei STRG+C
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

    // Tuning für Geschwindigkeit
    sysCfg.workLoopCyclePauseMs = 100; // Hardware-Polling Rate
    sysCfg.handshakeTimeoutSec = 5;

    Monitor monitor;
    ConnectionHandler conn(cfg, drv, sysCfg, monitor);
    TransferLayer transfer(conn); // Dein Layer

    globalConn = &conn;

    // --- PHASE 1: Handshake ---
    monitor.printHeader();
    monitor.logMessage("=== SYSTEM INITIALISIERUNG ===");

    if (conn.connect()) {
        monitor.logMessage("[Info] Handshake erfolgreich. Protokoll-Modus aktiv.");
        conn.start();
    }
    else {
        cerr << "Fehler beim Verbindungsaufbau!" << endl;
        return -1;
    }

    // --- VARIABLEN FÜR DAS PROTOKOLL ---

    // Senden
    string messageText = "Hello B15F";
    // NEU: Wir merken uns, was wir zuletzt gesendet haben für den Resend
    string lastMessagePayload = "";

    auto lastSendTime = std::chrono::steady_clock::now();

    // Empfangen
    std::vector<uint8_t> rxBuffer;
    bool isReceivingFrame = false;

    monitor.logMessage("[Main] Loop gestartet.");

    while(keepRunning) {
        auto now = std::chrono::steady_clock::now();

        // ---------------------------------------------------------
        // A. REGULÄRES SENDEN (Timer)
        // ---------------------------------------------------------
        if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastSendTime).count() >= 3000) {

            // Nachricht merken!
            lastMessagePayload = messageText;

            monitor.logMessage("[TX] Sende: '" + lastMessagePayload + "'");
            std::vector<uint8_t> frame = Protocol::packMessage(lastMessagePayload);

            for (uint8_t byte : frame) {
                transfer.sendByte(byte);
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            lastSendTime = now;
        }

        // ---------------------------------------------------------
        // B. EMPFANGEN & REAGIEREN
        // ---------------------------------------------------------
        uint8_t receivedByte;

        if (transfer.receiveByte(receivedByte)) {

            // --- LOGIK 1: NAK empfangen? (Der andere beschwert sich!) ---
            if (receivedByte == CHAR_NAK) {
                monitor.logMessage(" !! [RX NAK] Partner meldet Fehler! Sende Wiederholung...");

                // Wir senden den letzten Text SOFORT nochmal
                if (!lastMessagePayload.empty()) {
                     std::vector<uint8_t> frame = Protocol::packMessage(lastMessagePayload);
                     for (uint8_t byte : frame) {
                        transfer.sendByte(byte);
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                }
            }

            // --- LOGIK 2: Frame Empfang (State Machine) ---
            else if (receivedByte == CHAR_SOH) {
                isReceivingFrame = true;
                rxBuffer.clear();
                rxBuffer.push_back(receivedByte);
            }
            else if (isReceivingFrame) {
                rxBuffer.push_back(receivedByte);

                if (receivedByte == CHAR_ETX) {
                    isReceivingFrame = false;

                    string extractedMessage;
                    if (Protocol::unpackMessage(rxBuffer, extractedMessage)) {
                        // Alles super
                        monitor.logMessage(" << [RX VALID] Nachricht: " + extractedMessage);
                    } else {
                        // FEHLER! Checksumme falsch.
                        monitor.logMessage(" !! [RX ERROR] Korruptes Paket! Sende NAK.");

                        // WICHTIG: Wir senden das Beschwerde-Signal zurück
                        transfer.sendByte(CHAR_NAK);
                    }
                }
            }
        }

        // Kurze Pause, um CPU-Last niedrig zu halten, aber schnell genug für Empfang zu bleiben
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    conn.stop();
    return 0;
}
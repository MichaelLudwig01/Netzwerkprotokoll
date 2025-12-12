#include "connection_handler.h"
#include <iostream>
#include <chrono>

using namespace std;

ConnectionHandler::ConnectionHandler(PinConfig cfg, B15F& drv_ref, SystemConfig sys_cfg)
    : config(cfg), drv(drv_ref), sysConfig(sys_cfg), running(false) { // sysConfig wird initialisiert

    drv.setRegister(&PORTA, 0x00);
    uint8_t outputMask = makeMask(config.SendePins);
    drv.setRegister(&DDRA, outputMask);
    cout << "[Info] Pins initialisiert." << endl;
}

ConnectionHandler::~ConnectionHandler() {
    stop(); // Sicherstellen, dass der Thread beendet wird
    drv.setRegister(&PORTA, 0x00);
}

uint8_t ConnectionHandler::makeMask(const std::vector<int>& pins) {
    uint8_t mask = 0;
    for (int pin : pins) {
        if (pin >= 0 && pin < 8) mask |= (1 << pin);
    }
    return mask;
}

void ConnectionHandler::setActive() {
    uint8_t val = drv.getRegister(&PORTA);
    val |= (1 << config.SendeTaktPin);
    drv.setRegister(&PORTA, val);
}

// Hilfsmethode: Rolle aushandeln
bool ConnectionHandler::determineRoleByTimeout() {
    cout << "[Sync] Warte auf Verbindungen (Max " << sysConfig.handshakeTimeoutSec << "s) ..." << endl;

    // Check auf Geister-Signal
    uint8_t check = drv.getRegister(&PINA);
    if ((check >> config.EmpfangsTaktPin) & 1) {
        cout << "\n[Sync]: ACHTUNG Empfangs-Leitung ist SOFORT High!" << endl;
        cout << "[Sync]: Bitte Partner-Board resetten und Enter druecken..." << endl;
        cin.get();
    }

    auto start = std::chrono::steady_clock::now();

    while (true) {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - start).count();

        // Hier wird der konfigurierte Timeout verwendet
        if (elapsed >= sysConfig.handshakeTimeoutSec) {
            return false; // Timeout -> Master
        }

        uint8_t input = drv.getRegister(&PINA);
        if ((input >> config.EmpfangsTaktPin) & 1) {
            return true; // Signal da -> Client
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void ConnectionHandler::connect() {
    bool isClient = determineRoleByTimeout();

    if (isClient) {
        cout << "[Sync]: Rolle - Client (Antworte dem Master)" << endl;
        setActive();
    } else {
        cout << "[Sync]: Rolle - Server (Warte auf Antwort...)" << endl;
        setActive();

        while(true) {
            uint8_t input = drv.getRegister(&PINA);
            if ((input >> config.EmpfangsTaktPin) & 1) {
                cout << "[Sync]: Partner hat geantwortet!" << endl;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    // Wichtig: Am Ende von connect() muss der lastRecvClockState
    // mit dem aktuellen Pin-Zustand synchronisiert werden!
    uint8_t input = drv.getRegister(&PINA);
    lastRecvClockState = (input >> config.EmpfangsTaktPin) & 1;

    cout << "[Sync]: HANDSHAKE COMPLETE" << endl;
}

// --- Threading Methoden ---

void ConnectionHandler::start() {
    if (running) return;
    running = true;
    // Thread starten und workLoop ausführen
    workerThread = std::thread(&ConnectionHandler::workLoop, this);
    cout << "[Thread] Worker gestartet." << endl;
}

void ConnectionHandler::stop() {
    if (!running) return;
    running = false;
    if (workerThread.joinable()) {
        workerThread.join();
    }
    cout << "[Thread] Worker gestoppt." << endl;
}

// Thread-Safe: Daten in Queue legen
void ConnectionHandler::send3Bit(uint8_t data) {
    std::lock_guard<std::mutex> lock(queueMutex);
    sendQueue.push(data & 0x07); // Nur 3 Bit speichern
}

// Thread-Safe: Daten aus Queue holen
bool ConnectionHandler::getReceived3Bit(uint8_t& data) {
    std::lock_guard<std::mutex> lock(queueMutex);
    if (recvQueue.empty()) return false;

    data = recvQueue.front();
    recvQueue.pop();
    return true;
}

void ConnectionHandler::workLoop() {
    while (running) {
        // --- SENDER LOGIK (State Machine) ---
        uint8_t dataToSend = 0;

        if (sendingEscapeSequence) {
            // Wir sind im Schritt 2 einer Sequenz (senden gerade das Byte nach der 7)
            dataToSend = secondNibbleToSend;
            sendingEscapeSequence = false; // Sequenz fertig
        }
        else {
            // Schritt 1: Schauen, was in der Queue liegt
            bool hasData = false;
            uint8_t rawVal = 0;

            {
                std::lock_guard<std::mutex> lock(queueMutex);
                if (!sendQueue.empty()) {
                    rawVal = sendQueue.front();
                    sendQueue.pop();
                    hasData = true;
                }
            }

            if (!hasData) {
                // KEINE DATEN -> Sende IDLE Sequenz (7 dann 0)
                dataToSend = CMD_ESC;         // Erst die 7 senden
                secondNibbleToSend = ESC_IDLE; // Merken: Nächstes mal 0 senden
                sendingEscapeSequence = true;
            }
            else if (rawVal == CMD_ESC) {
                // ECHTE 7 -> Sende Escape Sequenz (7 dann 1)
                dataToSend = CMD_ESC;          // Erst die 7 senden
                secondNibbleToSend = ESC_SEVEN; // Merken: Nächstes mal 1 senden
                sendingEscapeSequence = true;
            }
            else {
                // NORMALE DATEN (0-6) -> Einfach senden
                dataToSend = rawVal;
                sendingEscapeSequence = false;
            }
        }

        // --- SCHREIBEN ---
        lastSendClockState = !lastSendClockState;
        uint8_t outByte = (dataToSend & 0x07) | (lastSendClockState << config.SendeTaktPin);
        drv.setRegister(&PORTA, outByte);

        // --- WARTEN (Handshake) ---
        auto waitStart = std::chrono::steady_clock::now();
        bool timeout = false;

        while (true) {
            uint8_t input = drv.getRegister(&PINA);
            bool currentRemoteClock = (input >> config.EmpfangsTaktPin) & 1;

            if (currentRemoteClock != lastRecvClockState) {
                lastRecvClockState = currentRemoteClock;

                // --- LESEN & KORRIGIEREN ---
                uint8_t rawData = (input & 0xE0) >> 5;

                uint8_t val = 0;
                val |= (rawData & 0x01) << 2; // Bit-Fix
                val |= (rawData & 0x02);
                val |= (rawData & 0x04) >> 2;

                // --- EMPFÄNGER LOGIK (State Machine) ---
                if (receivingEscapeSequence) {
                    // Wir haben im letzten Takt eine 7 erhalten. Was bedeutet sie?
                    receivingEscapeSequence = false; // Reset

                    if (val == ESC_IDLE) {
                        // 7 -> 0 : Das war nur Leerlauf. Ignorieren.
                    }
                    else if (val == ESC_SEVEN) {
                        // 7 -> 1 : Das war eine echte 7!
                        std::lock_guard<std::mutex> lock(queueMutex);
                        recvQueue.push(CMD_ESC); // 7 speichern
                    }
                    // Falls was anderes kommt (Protokollfehler), ignorieren wir es hier.
                }
                else {
                    if (val == CMD_ESC) {
                        // Wir haben eine 7 erhalten. Das ist ein Steuerzeichen!
                        // Nichts speichern, sondern Zustand für nächsten Takt merken.
                        receivingEscapeSequence = true;
                    }
                    else {
                        // Ganz normale Daten (0-6)
                        std::lock_guard<std::mutex> lock(queueMutex);
                        recvQueue.push(val);
                    }
                }

                break;
            }

            // Timeout Check (1s)
            if (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - waitStart).count() > 1000) {
               timeout = true; break;
            }
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }

        // Bremse
        std::this_thread::sleep_for(std::chrono::milliseconds(sysConfig.workLoopCyclePauseMs));
    }
}
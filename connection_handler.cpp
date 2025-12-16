#include "connection_handler.h"
#include <iostream>
#include <chrono>

using namespace std;

ConnectionHandler::ConnectionHandler(PinConfig cfg, B15F& drv_ref, SystemConfig sys_cfg, Monitor& monitor)
    : config(cfg), drv(drv_ref), sysConfig(sys_cfg), running(false), monitor(monitor) {

    drv.setRegister(&PORTA, 0x00);
    uint8_t outputMask = makeMask(config.SendePins);
    drv.setRegister(&DDRA, outputMask);
    monitor.logMessage("[Info] Pins initialisiert.");
}

ConnectionHandler::~ConnectionHandler() {
    stop();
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

bool ConnectionHandler::determineRoleByTimeout() {
    monitor.logMessage("[Sync] Warte auf Verbindungen (Timeout: " + std::to_string(sysConfig.handshakeTimeoutSec) + "s)...");

    // Check auf Geister-Signal (optional, lassen wir drin für Diagnose)
    uint8_t check = drv.getRegister(&PINA);
    if ((check >> config.EmpfangsTaktPin) & 1) {
        // Hinweis: Im Grounding-Fall ist alles 0, dieser Check schlägt also nicht an.
        // Falls er doch anschlägt, ist das Kabel falsch gesteckt.
        monitor.logMessage("\n[Sync-Warnung]: Leitung ist SOFORT High. Enter fuer Reset...");
        // cin.get(); // <--- VORSICHT: Das blockiert im Thread! Besser auskommentieren für Auto-Recovery.
    }

    auto start = std::chrono::steady_clock::now();

    while (true) {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - start).count();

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

bool ConnectionHandler::connect() {
    while (true) {
        drv.setRegister(&PORTA, 0x00);

        // Wir nutzen hier monitor.logMessage statt cout,
        // damit es auch während einer Recovery sauber aussieht.
        // (Beim allerersten Start sieht das dann aus wie eine Tabellenzeile, das ist OK).

        bool isClient = determineRoleByTimeout();

        if (isClient) {
            monitor.logMessage("[Sync]: Erkannt als CLIENT. Sende Antwort..."); // <--- Monitor nutzen!
            setActive();
        } else {
            monitor.logMessage("[Sync]: Erkannt als SERVER. Warte auf Partner..."); // <--- Monitor nutzen!
            setActive();

            auto waitStart = std::chrono::steady_clock::now();
            bool partnerFound = false;
            while(true) {
                uint8_t input = drv.getRegister(&PINA);
                if ((input >> config.EmpfangsTaktPin) & 1) {
                    monitor.logMessage("[Sync]: Partner verbunden!"); // <--- Monitor nutzen!
                    partnerFound = true;
                    break;
                }

                auto now = std::chrono::steady_clock::now();
                if (std::chrono::duration_cast<std::chrono::seconds>(now - waitStart).count() > 10) {
                    monitor.logMessage("[Sync]: Timeout. Neustart..."); // <--- Monitor nutzen!
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            if (!partnerFound) continue;
        }

        uint8_t input = drv.getRegister(&PINA);
        lastRecvClockState = (input >> config.EmpfangsTaktPin) & 1;
        lastSendClockState = true;

        monitor.logMessage("[Sync]: HANDSHAKE COMPLETE."); // <--- Monitor nutzen!

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        return true;
    }
}

// ... start(), stop(), send3Bit(), getReceived3Bit() bleiben unverändert ...
void ConnectionHandler::start() {
    if (running) return;
    running = true;
    workerThread = std::thread(&ConnectionHandler::workLoop, this);
    monitor.logMessage("[Thread] Worker gestartet..");
}

void ConnectionHandler::stop() {
    if (!running) return;
    running = false;
    if (workerThread.joinable()) {
        workerThread.join();
    }
    monitor.logMessage("[Thread] Worker gestoppt.");
}

void ConnectionHandler::send3Bit(uint8_t data) {
    std::lock_guard<std::mutex> lock(queueMutex);
    sendQueue.push(data & 0x07);
}

bool ConnectionHandler::getReceived3Bit(uint8_t& data) {
    std::lock_guard<std::mutex> lock(queueMutex);
    if (recvQueue.empty()) return false;
    data = recvQueue.front();
    recvQueue.pop();
    return true;
}

// --- DIE NEUE WORKLOOP MIT FALLBACK ---
// --- HIER SIND DIE WICHTIGEN ÄNDERUNGEN ---
void ConnectionHandler::workLoop() {
    uint8_t currentDataPackage = 0;
    bool hasNewData = false;

    while (running) {

        // 1. DATEN VORBEREITEN
        if (!hasNewData) {
            if (sendingEscapeSequence) {
                currentDataPackage = secondNibbleToSend;
                sendingEscapeSequence = false;
            }
            else {
                // Queue prüfen
                bool queueHasData = false;
                uint8_t rawVal = 0;
                {
                    std::lock_guard<std::mutex> lock(queueMutex);
                    if (!sendQueue.empty()) {
                        rawVal = sendQueue.front();
                        sendQueue.pop();
                        queueHasData = true;

                        // --- NEU: LOGGING BEIM SENDEN ---
                        // Wir loggen nur echte Nutzerdaten, die wir aus der Queue holen.
                        // Die Escape-Sequenzen loggen wir nicht extra als "Send",
                        // sonst verwirrt das (z.B. user schickt 7 -> wir würden 7 und 1 loggen).
                        // monitor.logSend(rawVal);
                    }
                }

                if (!queueHasData) {
                    currentDataPackage = CMD_ESC; // 7
                    secondNibbleToSend = ESC_IDLE; // 0
                    sendingEscapeSequence = true;
                    // Idle loggen wir NICHT, sonst spammt der Monitor voll
                }
                else if (rawVal == CMD_ESC) {
                    currentDataPackage = CMD_ESC; // 7
                    secondNibbleToSend = ESC_SEVEN; // 1
                    sendingEscapeSequence = true;
                }
                else {
                    currentDataPackage = rawVal;
                    sendingEscapeSequence = false;
                }
            }
            hasNewData = true;
        }

        // 2. SENDEN (Physisch)
        lastSendClockState = !lastSendClockState;
        uint8_t outByte = (currentDataPackage & 0x07) | (lastSendClockState << config.SendeTaktPin);
        drv.setRegister(&PORTA, outByte);

        // 3. WARTEN AUF BESTÄTIGUNG
        auto waitStart = std::chrono::steady_clock::now();
        bool success = false;

        while (true) {
            uint8_t input = drv.getRegister(&PINA);
            bool currentRemoteClock = (input >> config.EmpfangsTaktPin) & 1;

            if (currentRemoteClock != lastRecvClockState) {
                // A) ERFOLG
                lastRecvClockState = currentRemoteClock;

                // Lesen & Verarbeiten
                uint8_t rawData = (input & 0xE0) >> 5;
                uint8_t val = 0;
                val |= (rawData & 0x01) << 2;
                val |= (rawData & 0x02);
                val |= (rawData & 0x04) >> 2;

                // --- EMPFANGEN LOGIK & LOGGING ---
                if (receivingEscapeSequence) {
                    receivingEscapeSequence = false;
                    if (val == ESC_SEVEN) {
                        // Wir haben eine echte 7 empfangen
                        {
                            std::lock_guard<std::mutex> lock(queueMutex);
                            recvQueue.push(CMD_ESC);
                        }
                        // --- NEU: LOGGING ---
                        //monitor.logRecv(CMD_ESC);
                    }
                    // ESC_IDLE (0) ignorieren wir fürs Logging (ist ja nur Pause)
                }
                else {
                    if (val == CMD_ESC) {
                        receivingEscapeSequence = true;
                    }
                    else {
                        // Normale Daten (0-6)
                        {
                            std::lock_guard<std::mutex> lock(queueMutex);
                            recvQueue.push(val);
                        }
                        // --- NEU: LOGGING ---
                        //monitor.logRecv(val);
                    }
                }

                success = true;
                break;
            }

            // B) TIMEOUT / FEHLER
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - waitStart).count() > 1000) {
               success = false;
               break;
            }
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }

        if (success) {
            hasNewData = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(sysConfig.workLoopCyclePauseMs));
        }
        else {
            // FEHLERFALL
            monitor.logMessage("\n[Error]: Verbindung verloren! Starte Recovery...");
            connect();
            // Nach Recovery senden wir das Paket NOCHMAL, aber wir loggen es nicht nochmal als "SENDEN (TX)",
            // sondern nur als Info-Nachricht. Das ist sehr übersichtlich.
            monitor.logMessage("[Recovery]: OK. Sende Paket erneut: " + std::to_string((int)currentDataPackage));
        }
    }
}
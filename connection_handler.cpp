#include "connection_handler.h"
#include <iostream>
#include <chrono>

using namespace std;

ConnectionHandler::ConnectionHandler(PinConfig cfg, B15F& drv_ref, SystemConfig sys_cfg)
    : config(cfg), drv(drv_ref), sysConfig(sys_cfg), running(false) {

    drv.setRegister(&PORTA, 0x00);
    uint8_t outputMask = makeMask(config.SendePins);
    drv.setRegister(&DDRA, outputMask);
    cout << "[Info] Pins initialisiert." << endl;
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
    cout << "[Sync] Warte auf Verbindungen (Timeout: " << sysConfig.handshakeTimeoutSec << "s)..." << endl;

    // Check auf Geister-Signal (optional, lassen wir drin für Diagnose)
    uint8_t check = drv.getRegister(&PINA);
    if ((check >> config.EmpfangsTaktPin) & 1) {
        // Hinweis: Im Grounding-Fall ist alles 0, dieser Check schlägt also nicht an.
        // Falls er doch anschlägt, ist das Kabel falsch gesteckt.
        cout << "\n[Sync-Warnung]: Leitung ist SOFORT High. Enter fuer Reset..." << endl;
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

void ConnectionHandler::connect() {
    // Endlos-Schleife für Reconnect (falls Kabel länger ab ist)
    while (running) {
        // Reset der Pins vor jedem Versuch
        drv.setRegister(&PORTA, 0x00);

        // Versuch der Rollenverteilung
        bool isClient = determineRoleByTimeout();

        if (isClient) {
            cout << "[Sync]: Erkannt als CLIENT. Sende Antwort..." << endl;
            setActive();
        } else {
            cout << "[Sync]: Erkannt als SERVER. Warte auf Partner..." << endl;
            setActive();

            // Warten bis Partner antwortet (mit kurzem Timeout für den Loop)
            auto waitStart = std::chrono::steady_clock::now();
            bool partnerFound = false;
            while(true) {
                uint8_t input = drv.getRegister(&PINA);
                if ((input >> config.EmpfangsTaktPin) & 1) {
                    cout << "[Sync]: Partner verbunden!" << endl;
                    partnerFound = true;
                    break;
                }

                auto now = std::chrono::steady_clock::now();
                // Wenn wir 10 Sekunden lang als Server warten und nichts kommt,
                // resetten wir lieber, falls wir durch Grounding in diesen Zustand kamen.
                if (std::chrono::duration_cast<std::chrono::seconds>(now - waitStart).count() > 10) {
                    cout << "[Sync]: Timeout beim Warten auf Partner-Antwort. Neustart..." << endl;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }

            if (!partnerFound) continue; // Neuer Versuch von ganz oben
        }

        // Erfolg!
        uint8_t input = drv.getRegister(&PINA);
        lastRecvClockState = (input >> config.EmpfangsTaktPin) & 1;

        // Wir müssen auch unseren eigenen Clock-State resetten, da connect() an PORTA rumgefummelt hat.
        // setActive() setzt den Takt-Pin auf 1.
        lastSendClockState = true;

        cout << "[Sync]: HANDSHAKE COMPLETE - Verbindung steht." << endl;
        return; // Raus aus connect()
    }
}

// ... start(), stop(), send3Bit(), getReceived3Bit() bleiben unverändert ...
void ConnectionHandler::start() {
    if (running) return;
    running = true;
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
void ConnectionHandler::workLoop() {
    // Lokaler Puffer für das Paket, das wir gerade bearbeiten
    uint8_t currentDataPackage = 0;
    bool hasNewData = false; // "Haben wir schon ein Paket vorbereitet?"

    while (running) {

        // 1. DATEN VORBEREITEN (Nur wenn wir das letzte erfolgreich gesendet haben)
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
                        sendQueue.pop(); // Hier entfernen wir es aus der Queue -> jetzt MÜSSEN wir es senden
                        queueHasData = true;
                    }
                }

                if (!queueHasData) {
                    currentDataPackage = CMD_ESC; // 7
                    secondNibbleToSend = ESC_IDLE; // 0
                    sendingEscapeSequence = true;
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
            hasNewData = true; // Paket ist geladen
        }

        // 2. SENDEN
        lastSendClockState = !lastSendClockState;
        uint8_t outByte = (currentDataPackage & 0x07) | (lastSendClockState << config.SendeTaktPin);
        drv.setRegister(&PORTA, outByte);

        // 3. WARTEN AUF BESTÄTIGUNG (Mit Fallback)
        auto waitStart = std::chrono::steady_clock::now();
        bool success = false;

        while (true) {
            uint8_t input = drv.getRegister(&PINA);
            bool currentRemoteClock = (input >> config.EmpfangsTaktPin) & 1;

            if (currentRemoteClock != lastRecvClockState) {
                // A) ERFOLG: Partner hat geantwortet
                lastRecvClockState = currentRemoteClock;

                // Lesen & Verarbeiten
                uint8_t rawData = (input & 0xE0) >> 5;
                uint8_t val = 0;
                val |= (rawData & 0x01) << 2;
                val |= (rawData & 0x02);
                val |= (rawData & 0x04) >> 2;

                if (receivingEscapeSequence) {
                    receivingEscapeSequence = false;
                    if (val == ESC_SEVEN) {
                        std::lock_guard<std::mutex> lock(queueMutex);
                        recvQueue.push(CMD_ESC);
                    }
                }
                else {
                    if (val == CMD_ESC) {
                        receivingEscapeSequence = true;
                    }
                    else {
                        std::lock_guard<std::mutex> lock(queueMutex);
                        recvQueue.push(val);
                    }
                }

                success = true;
                break; // Raus aus der Warteschleife
            }

            // B) TIMEOUT / FEHLER
            // Wir nehmen hier 1 Sekunde Timeout für die reguläre Übertragung.
            // Wenn das Kabel gezogen wird, schlägt das hier an.
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - waitStart).count() > 1000) {
               success = false;
               break; // Raus aus der Warteschleife -> Fehlerbehandlung
            }

            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }

        if (success) {
            // Alles gut: Wir markieren, dass wir neue Daten brauchen
            hasNewData = false;
            // Normale Pause
            std::this_thread::sleep_for(std::chrono::milliseconds(sysConfig.workLoopCyclePauseMs));
        }
        else {
            // FEHLERFALL (Kabel gezogen, Grounding, Absturz Partner)
            cout << "\n[Error]: Verbindung verloren (Timeout)! Starte Recovery..." << endl;

            // 1. Verbindung neu aushandeln (blockiert, bis es wieder geht)
            connect();

            cout << "[Recovery]: Verbindung wiederhergestellt. Sende Paket erneut: " << (int)currentDataPackage << endl;

            // 2. WICHTIG: hasNewData bleibt TRUE.
            // Das bedeutet, im nächsten Schleifendurchlauf senden wir 'currentDataPackage' einfach nochmal.
            // Da connect() den Status der Pins resettet hat, stimmt unsere Logik wieder.
        }
    }
}
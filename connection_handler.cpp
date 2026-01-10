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

        // Rolle ans Monitoring übergeben (für Log-Dateiwahl)
        monitor.setRole(isClient);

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

// --- DIE SICHERE WORKLOOP ---
void ConnectionHandler::workLoop() {
    uint8_t currentDataPackage = 0;
    bool hasNewData = false;

    while (running) {

        // 1. DATEN VORBEREITEN (Queue Logik - bleibt gleich)
        if (!hasNewData) {
            if (sendingEscapeSequence) {
                currentDataPackage = secondNibbleToSend;
                sendingEscapeSequence = false;
            }
            else {
                // Queue prüfen (mit queueMutex)
                bool queueHasData = false;
                uint8_t rawVal = 0;
                {
                    std::lock_guard<std::mutex> lock(queueMutex);
                    if (!sendQueue.empty()) {
                        rawVal = sendQueue.front();
                        sendQueue.pop();
                        queueHasData = true;
                    }
                }

                if (!queueHasData) {
                    currentDataPackage = CMD_ESC; 
                    secondNibbleToSend = ESC_IDLE; 
                    sendingEscapeSequence = true;
                }
                else if (rawVal == CMD_ESC) {
                    currentDataPackage = CMD_ESC; 
                    secondNibbleToSend = ESC_SEVEN; 
                    sendingEscapeSequence = true;
                }
                else {
                    currentDataPackage = rawVal;
                    sendingEscapeSequence = false;
                }
            }
            hasNewData = true;
        }

        // 2. SENDEN (Physisch) - MIT HARDWARE-SCHUTZ
        lastSendClockState = !lastSendClockState;
        uint8_t outByte = (currentDataPackage & 0x07) | (lastSendClockState << config.SendeTaktPin);
        
        // --- HIER DER WÄCHTER FÜR DAS SCHREIBEN ---
        {
            std::lock_guard<std::mutex> hwLock(hwMutex); // <--- NEU: Sperrt Hardware
            drv.setRegister(&PORTA, outByte);
        } // <--- Hier wird automatisch entsperrt
        // ------------------------------------------

        // 3. WARTEN AUF BESTÄTIGUNG
        auto waitStart = std::chrono::steady_clock::now();
        bool success = false;

        while (true) {
            uint8_t input = 0;

            // --- HIER DER WÄCHTER FÜR DAS LESEN ---
            {
                std::lock_guard<std::mutex> hwLock(hwMutex); // <--- NEU: Sperrt Hardware
                input = drv.getRegister(&PINA);
            } // <--- Automatisch entsperrt
            // --------------------------------------

            bool currentRemoteClock = (input >> config.EmpfangsTaktPin) & 1;

            if (currentRemoteClock != lastRecvClockState) {
                // A) ERFOLG - Daten auswerten
                lastRecvClockState = currentRemoteClock;

                uint8_t rawData = (input & 0xE0) >> 5;
                uint8_t val = 0;
                val |= (rawData & 0x01) << 2;
                val |= (rawData & 0x02);
                val |= (rawData & 0x04) >> 2;

                // Empfangs-Logik (Queue push etc.) bleibt gleich...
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
                break;
            }

            // B) TIMEOUT
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - waitStart).count() > 1000) {
               success = false;
               break;
            }
            // WICHTIG: Sleep NIEMALS im Mutex-Block machen!
            //std::this_thread::sleep_for(std::chrono::microseconds(100));
            std::this_thread::yield();
        }

        if (success) {
            hasNewData = false;
            // Speed-Einstellung nutzen
            if (sysConfig.workLoopCyclePauseMs > 0)
                std::this_thread::sleep_for(std::chrono::milliseconds(sysConfig.workLoopCyclePauseMs));
        }
        else {
            monitor.logMessage("\n[Error]: Verbindung verloren! Starte Recovery...");

            {
                std::lock_guard<std::mutex> lock(queueMutex);
                std::queue<uint8_t> emptySend;
                std::queue<uint8_t> emptyRecv;
                sendQueue.swap(emptySend);
                recvQueue.swap(emptyRecv);
            }

            // Parser-Zustände zurücksetzen, damit nach dem Handshake sauber gestartet wird
            sendingEscapeSequence = false;
            receivingEscapeSequence = false;
            hasNewData = false;

            if (linkResetCallback) {
                linkResetCallback(); // Oberes Protokoll über Link-Reset informieren (darf neue Frames enqueuen)
            }

            // Mutex wird in connect() nicht benötigt, da workLoop dann eh wartet/stoppt, 
            // aber um sicher zu gehen, könntest du connect() auch schützen, 
            // ist aber hier meist nicht nötig, da Single-Threaded Logic im Fehlerfall.
            connect(); 
            monitor.logMessage("[Recovery]: OK.");
        }
    }
}

void ConnectionHandler::safeHardwareReset() {
    std::lock_guard<std::mutex> hwLock(hwMutex); // Warten bis workLoop fertig mit Zugriff ist
    drv.setRegister(&PORTA, 0x00);
}
#include "connection_handler.h"
#include <iostream>
#include <chrono>

using namespace std;

ConnectionHandler::ConnectionHandler(PinConfig cfg, B15F& drv_ref)
    : config(cfg), drv(drv_ref), running(false) {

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
    cout << "[Sync] Warte auf Verbindungen (Max 5s) ..." << endl;

    // Check auf Geister-Signal
    uint8_t check = drv.getRegister(&PINA);
    if ((check >> config.EmpfangsTaktPin) & 1) {
        cout << "\nACHTUNG: Empfangs-Leitung ist SOFORT High!" << endl;
        cout << "Bitte Partner-Board resetten und Enter druecken..." << endl;
        cin.get();
    }

    auto start = std::chrono::steady_clock::now();

    while (true) {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - start).count();

        if (elapsed >= 5) {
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
        cout << "-> Rolle: Client (Antworte dem Master)" << endl;
        setActive();
    } else {
        cout << "-> Rolle: Server (Warte auf Antwort...)" << endl;
        setActive();

        while(true) {
            uint8_t input = drv.getRegister(&PINA);
            if ((input >> config.EmpfangsTaktPin) & 1) {
                cout << "Partner hat geantwortet!" << endl;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }

    // Wichtig: Am Ende von connect() muss der lastRecvClockState
    // mit dem aktuellen Pin-Zustand synchronisiert werden!
    uint8_t input = drv.getRegister(&PINA);
    lastRecvClockState = (input >> config.EmpfangsTaktPin) & 1;

    cout << "--- HANDSHAKE COMPLETE ---" << endl;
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

// --- Die Hauptschleife im Hintergrund ---
void ConnectionHandler::workLoop() {
    while (running) {
        // 1. Daten zum Senden holen
        uint8_t dataToSend = 0;
        bool hasData = false;

        {
            std::lock_guard<std::mutex> lock(queueMutex);
            if (!sendQueue.empty()) {
                dataToSend = sendQueue.front();
                sendQueue.pop();
                hasData = true;
            }
        }

        // Wenn keine Daten da sind, senden wir 0 (Idle).
        // Später könnte man hier "No-Op" Pakete definieren.

        // 2. SCHREIBEN & SIGNALISIEREN (Clock Toggle)
        lastSendClockState = !lastSendClockState;

        // Byte bauen: Daten (Bits 0-2) | Clock (Bit 3)
        uint8_t outByte = (dataToSend & 0x07) | (lastSendClockState << config.SendeTaktPin);
        drv.setRegister(&PORTA, outByte);

        // 3. WARTEN auf Bestätigung/Daten vom Partner (Clock Flanke)
        // Wir warten max 1 Sekunde, damit der Thread nicht ewig blockiert, falls Kabel ab
        auto waitStart = std::chrono::steady_clock::now();
        bool timeout = false;

        while (true) {
            uint8_t input = drv.getRegister(&PINA);
            bool currentRemoteClock = (input >> config.EmpfangsTaktPin) & 1;

            if (currentRemoteClock != lastRecvClockState) {
                // Flanke erkannt! Partner hat gesendet/bestätigt.
                lastRecvClockState = currentRemoteClock;

                // 4. LESEN & KORRIGIEREN
                uint8_t rawData = (input & 0xE0) >> 5; // Bits 5-7 lesen und verschieben

                // --- FIX: Bits spiegeln (0 <-> 2) ---
                // Falls deine Verkabelung gedreht ist (6 wird 3),
                // müssen wir Bit 0 und Bit 2 tauschen.
                uint8_t receivedData = 0;
                receivedData |= (rawData & 0x01) << 2; // Das unterste Bit wird das oberste
                receivedData |= (rawData & 0x02);      // Das mittlere Bit bleibt
                receivedData |= (rawData & 0x04) >> 2; // Das oberste Bit wird das unterste
                // ------------------------------------

                // In Queue speichern
                {
                    std::lock_guard<std::mutex> lock(queueMutex);
                    recvQueue.push(receivedData);
                }
                break; // Zyklus fertig
            }

            // Timeout Check (z.B. wenn Partner abgestürzt ist)
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now - waitStart).count() > 1000) {
               // Timeout - wir machen trotzdem weiter, um nicht zu hängen
               timeout = true;
               break;
            }

            // Ganz kurzes Sleep im Polling
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }

        if (timeout && running) {
             // Optional: Fehler ausgeben oder ignorieren
             // cout << "[Warning] Timeout waiting for Partner Clock" << endl;
        }

        // 5. ENTWICKLUNGS-BREMSE (Wie gewünscht)
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}
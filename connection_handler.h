#ifndef CONNECTION_HANDLER_H
#define CONNECTION_HANDLER_H

#include <vector>
#include <b15f/b15f.h>
#include <thread>
#include <mutex>
#include <queue>
#include <atomic>
#include "monitor.h"

/**
 * @struct PinConfig
 * @brief Definiert die Pin-Belegung für die B15F-Schnittstelle.
 *
 * Dank Crossover-Verkabelung ist diese Konfiguration auf beiden Boards identisch.
 */
struct PinConfig {
    std::vector<int> SendePins{0, 1, 2, 3};     // Pins 0-2 Daten, 3 Takt
    std::vector<int> EmpfangsPins{4, 5, 6, 7};  // Pin 4 Takt, 5-7 Daten
    int SendeTaktPin = 3;
    int EmpfangsTaktPin = 4;
};

/**
 * @struct SystemConfig
 * @brief Zentrale Konfiguration für die Kommunikations-Timings.
 */
struct SystemConfig {
    /**
     * @brief Die Pause zwischen zwei Sende/Empfangs-Zyklen in Millisekunden.
     * Dient nur zu Debug-Zwecken. Sollte für maximale Geschwindigkeit auf 0 gesetzt werden.
     */
    int workLoopCyclePauseMs = 50; // Standard: 500 ms // Mehr für's Testen

    /**
     * @brief Maximale Zeit in Sekunden, die auf ein Taktsignal gewartet wird,
     * um die Master/Slave-Rolle zu bestimmen.
     */
    int handshakeTimeoutSec = 5; // NEU: Standard 5 Sekunden
};

/**
 * @class ConnectionHandler
 * @brief Verwaltet die asynchrone, synchronisierte 3-Bit-Kommunikation.
 */
class ConnectionHandler {
public:
    // Protokoll-Definitionen für Escape-Sequenzen (CMD_ESC = 111)
    // Diese Konstanten werden mit 'constexpr' definiert, um Speicherfehler
    // beim Linken der Queue-Operationen zu vermeiden.
    static constexpr uint8_t CMD_ESC    = 7; // Das Steuer-Zeichen (echte 7)
    static constexpr uint8_t ESC_IDLE   = 0; // Folgt auf 7: Bedeutet Leerlauf (Keine Daten)
    static constexpr uint8_t ESC_SEVEN  = 1; // Folgt auf 7: Bedeutet die Zahl 7 (Echte Daten)

private:
    PinConfig config;
    B15F& drv;
    const SystemConfig sysConfig;

    // --- 2. HIER DEN MUTEX EINFÜGEN ---
    std::mutex hwMutex;

    // --- Threading und Queues ---
    std::thread workerThread;
    std::atomic<bool> running;    // Flag zur Steuerung der workLoop
    Monitor& monitor;

    std::queue<uint8_t> sendQueue;         // Normale Puffer für zu sendende 3-Bit-Pakete
    std::queue<uint8_t> prioritySendQueue; // HIGH-PRIORITY Queue (wird zuerst abgearbeitet!)
    std::queue<uint8_t> recvQueue;         // Puffer für empfangene 3-Bit-Pakete
    std::mutex queueMutex;                 // Mutex zum Schutz aller Queues

    // --- Synchronisations-Zustand ---
    bool lastSendClockState = false; // Letzter Zustand unseres Takt-Pins
    bool lastRecvClockState = false; // Letzter Zustand des Partner-Takt-Pins

    // --- Protokoll-Zustand (Sender) ---
    bool sendingEscapeSequence = false; // Sind wir im 2. Takt einer Escape-Sequenz?
    uint8_t secondNibbleToSend = 0;    // Was im 2. Takt gesendet werden muss

    // --- Protokoll-Zustand (Empfänger) ---
    bool receivingEscapeSequence = false; // Haben wir im letzten Takt eine 7 gesehen?

    // --- Interne Methoden ---
    uint8_t makeMask(const std::vector<int>& pins);
    void setActive(); // Setzt Clock-Pin auf HIGH (wird nur im Handshake verwendet)
    bool determineRoleByTimeout(); // Master/Slave Aushandlung
    void workLoop(); // Die Hauptschleife, die im Thread läuft

    std::atomic<bool> connected;

public:
    ConnectionHandler(PinConfig cfg, B15F& drv_ref, SystemConfig sys_cfg, Monitor& monitor);
    ~ConnectionHandler();

    bool connect();
    void start();
    void stop();

    // Thread-Safe Schnittstelle für die Anwendung (TransferLayer)
    void send3Bit(uint8_t data);
    void send3BitPriority(uint8_t data);  // HIGH-PRIORITY: Wird vor normalen Paketen gesendet!
    bool getReceived3Bit(uint8_t& data);

    void safeHardwareReset();
};

#endif
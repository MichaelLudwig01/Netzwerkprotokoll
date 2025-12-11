#ifndef CONNECTION_HANDLER_H
#define CONNECTION_HANDLER_H

#include <vector>
#include <b15f/b15f.h>
#include <thread>
#include <mutex>
#include <queue>
#include <atomic>

struct PinConfig {
    std::vector<int> SendePins{0, 1, 2, 3};     // 0-2 Daten, 3 Takt
    std::vector<int> EmpfangsPins{4, 5, 6, 7};  // 4 Takt, 5-7 Daten
    int SendeTaktPin = 3;
    int EmpfangsTaktPin = 4;
};

class ConnectionHandler {
private:
    PinConfig config;
    B15F& drv;

    // Threading Variablen
    std::thread workerThread;
    std::atomic<bool> running; // Flag zum Stoppen des Threads

    // Daten-Queues
    std::queue<uint8_t> sendQueue;
    std::queue<uint8_t> recvQueue;
    std::mutex queueMutex; // Schutz für ZUGRIFF auf die Queues

    // State
    bool lastSendClockState = false;
    bool lastRecvClockState = false;

    // Interne Methoden
    uint8_t makeMask(const std::vector<int>& pins);
    void setActive();
    bool determineRoleByTimeout();

    // Die Loop-Methode, die im Thread läuft
    void workLoop();

public:
    ConnectionHandler(PinConfig cfg, B15F& drv_ref);
    ~ConnectionHandler();

    void connect();       // Handshake (blockierend)
    void start();         // Startet den Hintergrund-Thread
    void stop();          // Stoppt den Thread

    // Thread-Safe Schnittstellen für die Main
    void send3Bit(uint8_t data);
    bool getReceived3Bit(uint8_t& data); // Gibt false zurück, wenn Queue leer
};

#endif
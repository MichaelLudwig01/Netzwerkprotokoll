#ifndef CONNECTION_HANDLER_H
#define CONNECTION_HANDLER_H

#include <vector>
#include <b15f/b15f.h> // Wichtig für den B15F Typ

// Konfigurations-Struct
struct PinConfig {
    std::vector<int> SendePins{0, 1, 2, 3};
    std::vector<int> EmpfangsPins{4, 5, 6, 7};
    int SendeTaktPin = 3;
    int EmpfangsTaktPin = 4;
};

class ConnectionHandler {
private:
    PinConfig config;
    B15F& drv;

    // Private Hilfsmethoden
    uint8_t makeMask(const std::vector<int>& pins);
    void setActive();
    bool determineRoleByTimeout();

public:
    // Konstruktor
    ConnectionHandler(PinConfig cfg, B15F& drv_ref);
    
    // Destruktor
    ~ConnectionHandler();

    // Hauptmethode
    void connect();
};

#endif // CONNECTION_HANDLER_H

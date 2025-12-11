#include "connection_handler.h"
#include <iostream>
#include <chrono>
#include <thread>

using namespace std; // Hier ist es okay, spart Tipparbeit in der Implementierung

// Konstruktor
ConnectionHandler::ConnectionHandler(PinConfig cfg, B15F& drv_ref) 
    : config(cfg), drv(drv_ref) {
    
    drv.setRegister(&PORTA, 0x00);
    uint8_t outputMask = makeMask(config.SendePins);
    drv.setRegister(&DDRA, outputMask);
    cout << "[Info] Pins initialisiert. Output-Maske: " << (int)outputMask << endl;
}

// Destruktor
ConnectionHandler::~ConnectionHandler() {
    drv.setRegister(&PORTA, 0x00);
    cout << "[Destructor] Cleanup complete." << endl;
}

// Hilfsmethode: Maske erstellen
uint8_t ConnectionHandler::makeMask(const std::vector<int>& pins) {
    uint8_t mask = 0;
    for (int pin : pins) {
        if (pin >= 0 && pin < 8) {
            mask |= (1 << pin);
        }
    }
    return mask;
}

// Hilfsmethode: Sende-Signal setzen
void ConnectionHandler::setActive() {
    uint8_t val = drv.getRegister(&PORTA);
    val |= (1 << config.SendeTaktPin);
    drv.setRegister(&PORTA, val);
    cout << "[Info] Sende-Signal aktiviert." << endl;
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

// Public: Verbindungsaufbau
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
    cout << "--- HANDSHAKE COMPLETE ---" << endl;
}
/*Okay warte also erstens die Zerlegung ist nicht mehr meine Aufgabe ich bin nur für die Verbindung und Datenübertragung zuständig ich muss ledglich eine Funktion bereitstellen, welche 3Bit entgegen nimmt und diese rüber schickt die Zerlegung kommt nicht in den ConnectionHandler, was als nächstes jetzt wichtig ist, die Syncronisation in der Entwicklung am besten erstmal mit einem Time Sleep von einer halben Sekunde später nehmen wir das raus, wir haben in jedem Fall jetzt ja die Verbindung hergestellt beide Pords kennen sich und sind ready zum*/
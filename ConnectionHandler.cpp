#include <iostream>
#include <vector>
#include <bitset>
#include <b15f/b15f.h>
#include <unistd.h> // für usleep

using namespace std;

class ConnectionHandler {
private:
    B15F& drv;
    
    // Pin-Konfiguration (konstant für beide Boards dank Crossover)
    const uint8_t SEND_MASK = 0x0F; // Pins 0-3 Ausgabe (0-2 Daten, 3 Clock)
    const uint8_t RECV_MASK = 0xF0; // Pins 4-7 Eingabe (5-7 Daten, 4 Clock)
    
    // Spezifische Pin-Indizes für Bit-Operationen
    const int PIN_CLK_OUT = 3;
    const int PIN_CLK_IN  = 4;
    
    // Status des lokalen Clocks (damit wir toggeln können)
    bool lastClockState = false;

public:
    ConnectionHandler() : drv(B15F::getInstance()) {
        // Konstruktor
    }

    // 1. Initialisierung der Ports
    void initialize() {
        // DDRA setzen: 0-3 Output, 4-7 Input [cite: 91, 115]
        drv.setRegister(&DDRA, SEND_MASK);
        
        // Initialzustand: Alles auf 0, Clock Low
        drv.setRegister(&PORTA, 0x00);
        lastClockState = false;
        
        cout << "[Info] Port A initialisiert (Out: 0-3, In: 4-7)" << endl;
    }

    // 2. Handshake: Warten bis beide Seiten bereit sind
    // Wir signalisieren "Bereitschaft", indem wir Clock auf HIGH setzen 
    // und warten, bis der Partner das auch tut.
    void handshake() {
        cout << "[Sync] Warte auf Partner..." << endl;

        // Schritt A: Wir setzen unseren Clock-Pin auf High (Signal: "Ich bin da")
        uint8_t currentOut = drv.getRegister(&PORTA);
        currentOut |= (1 << PIN_CLK_OUT); 
        drv.setRegister(&PORTA, currentOut);
        lastClockState = true;

        // Schritt B: Warten, bis Pin 4 (Partner Clock) auch High ist
        while (true) {
            uint8_t input = drv.getRegister(&PINA);
            bool partnerReady = (input >> PIN_CLK_IN) & 1;
            
            if (partnerReady) {
                break; // Partner ist da!
            }
            usleep(1000); // Kurz warten, CPU entlasten
        }

        cout << "[Sync] Verbindung etabliert! Beide Seiten bereit." << endl;
        
        // Optional: Kurze Pause und Clock wieder auf Low für Start
        usleep(50000);
        currentOut &= ~(1 << PIN_CLK_OUT);
        drv.setRegister(&PORTA, currentOut);
        lastClockState = false;
    }

    // 3. Senden von 3 Bit (Werte 0-7)
    // Ablauf: Daten anlegen -> Clock Toggeln
    void send3Bits(uint8_t data3Bit) {
        // Sicherheitsmaske: Nur die unteren 3 Bit nutzen
        data3Bit &= 0x07; 

        // Aktuellen Port-Status lesen (um Eingänge nicht zu überschreiben, falls wir PORT schreiben)
        // Aber bei B15 schreibt man auf PORT, liest von PIN.
        // Wir müssen uns merken, was wir senden wollen.
        
        // Clock toggeln
        lastClockState = !lastClockState;
        
        // Neues Byte zusammenbauen:
        // Bits 0-2: Daten
        // Bit 3:    Neuer Clock Status
        // Bits 4-7: Egal (sind Inputs), schreiben wir 0
        uint8_t outByte = data3Bit | (lastClockState << PIN_CLK_OUT);
        
        // Schreiben [cite: 102]
        drv.setRegister(&PORTA, outByte);
    }

    // 4. Empfangen von 3 Bit
    // Ablauf: Warten auf Clock-Flanke -> Daten lesen
    // Gibt -1 zurück bei Timeout (optional), hier blockierend
    uint8_t receive3BitsBlocking(bool& expectedClockState) {
        while(true) {
            uint8_t input = drv.getRegister(&PINA);
            
            // Isolieren des Clock-In Bits (Pin 4)
            bool remoteClock = (input >> PIN_CLK_IN) & 1;
            
            // Haben wir eine Flanke erkannt? (Status != erwarteter alter Status)
            if (remoteClock != expectedClockState) {
                // Flanke erkannt! Daten sind gültig.
                expectedClockState = remoteClock; // Merken für nächstes Mal
                
                // Daten liegen auf Pin 5,6,7. Wir müssen sie nach rechts auf 0,1,2 shiften.
                // Maske 0xE0 (11100000) -> Shift Right 5
                uint8_t data = (input & 0xE0) >> 5;
                return data;
            }
        }
    }
};

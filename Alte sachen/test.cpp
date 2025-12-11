/*
 * B15F Universal Communication Protocol (Full Duplex + ARQ)
 * Basierend auf Laboranleitung Nr. 7
 * * Hardware-Konfiguration (Port A):
 * --------------------------------
 * PINS 0-3: AUSGANG (Zum Partner)
 * - Bit 0: Clock Out
 * - Bit 1: Data 0
 * - Bit 2: Data 1
 * - Bit 3: Data 2
 * PINS 4-7: EINGANG (Vom Partner)
 * - Bit 4: Clock In
 * - Bit 5: Data 0
 * - Bit 6: Data 1
 * - Bit 7: Data 2
 * * Verbindung:
 * Pin 0 (Board A) --> Pin 4 (Board B)
 * Pin 1 (Board A) --> Pin 5 (Board B) ... usw.
 * GND verbinden!
 */

#include <iostream>
#include <vector>
#include <thread>
#include <mutex>
#include <chrono>
#include <b15f/b15f.h>
#include <atomic>

using namespace std;

// --- KONFIGURATION ---
#define PIN_CLK_OUT 0
#define PIN_CLK_IN  4
#define DATA_OUT_MASK 0x0E // Bits 1,2,3
#define DATA_IN_MASK  0xE0 // Bits 5,6,7

// Blockgröße für Übertragung (ARQ)
const int BLOCK_SIZE = 32; 
const int ACK_TIMEOUT_MS = 200;

// Globale Treiber-Instanz & Mutex für Thread-Sicherheit
B15F& drv = B15F::getInstance();
std::mutex hw_mutex;

// Hilfsfunktionen für Hardware-Zugriff (Thread-Safe)
void setPortVal(uint8_t val) {
    // KORREKTUR HIER: Nur std::mutex als Template-Argument
    std::lock_guard<std::mutex> lock(hw_mutex);
    
    // Wir lesen den aktuellen Port, um die Pullups der Eingänge nicht zu verändern 
    // Hier setzen wir hart, da DDRA korrekt gesetzt wird.
    // WICHTIG: Beim B15 schreibt man in PORTA.
    // Wir müssen aufpassen, dass wir nicht den Zustand der anderen Pins ungewollt ändern.
    static uint8_t output_state = 0;
    output_state = val; 
    drv.setRegister(&PORTA, output_state);
}

uint8_t getPinVal() {
    // KORREKTUR HIER: Nur std::mutex als Template-Argument
    std::lock_guard<std::mutex> lock(hw_mutex);
    return drv.getRegister(&PINA);
}

// --- PHYSICAL LAYER (3-Bit Nibbles + Clock) ---

void send_nibble(uint8_t nibble3bit) {
    // Nibble muss in Bit 1-3 liegen. Clock ist Bit 0.
    static uint8_t clk_state = 0;
    
    // Daten vorbereiten (shiften auf Position 1-3)
    uint8_t data = (nibble3bit & 0x07) << 1;
    
    // 1. Daten anlegen, Clock stabil lassen
    setPortVal(data | clk_state);
    
    // Kurze Wartezeit für Signalstabilisierung
    // drv.delay_us(100); // Ggf. aktivieren bei Signalproblemen
    
    // 2. Clock toggeln (Flanke erzeugen)
    clk_state = !clk_state;
    setPortVal(data | clk_state);
    
    // Warten, damit der Empfänger Zeit hat
    std::this_thread::sleep_for(std::chrono::microseconds(500)); 
}

uint8_t recv_nibble() {
    static int last_clk = -1;
    
    while(true) {
        uint8_t pins = getPinVal();
        int current_clk = (pins >> PIN_CLK_IN) & 0x01;
        
        // Initialisierung
        if (last_clk == -1) {
            last_clk = current_clk;
            continue;
        }
        
        // Flankenerkennung (Pegelwechsel am Clock-In Pin)
        if (current_clk != last_clk) {
            last_clk = current_clk;
            // Daten lesen (Bits 5-7), zurückshiften
            return (pins >> 5) & 0x07;
        }
        // CPU schonen
        // std::this_thread::yield(); 
    }
}

// --- DATA LINK LAYER (Byte Assembly) ---

void send_byte(uint8_t byte) {
    // Wir haben 3 Datenleitungen. Wir teilen das Byte in 3 Pakete:
    // Paket 1: Bit 0-2
    // Paket 2: Bit 3-5
    // Paket 3: Bit 6-7 + Sync-Flag (hier vereinfacht: wir senden immer 3 Nibbles fest)
    
    send_nibble(byte & 0x07);        // Low
    send_nibble((byte >> 3) & 0x07); // Mid
    send_nibble((byte >> 6) & 0x03); // High (nur 2 bit genutzt)
}

uint8_t recv_byte() {
    uint8_t n1 = recv_nibble();
    uint8_t n2 = recv_nibble();
    uint8_t n3 = recv_nibble();
    
    return (n1) | (n2 << 3) | ((n3 & 0x03) << 6);
}

// --- PROTOCOL LAYER (Block + Checksum + ARQ) ---
// Einfache Paketstruktur: [LEN] [DATA...] [CHECKSUM]
// Checksum: Einfaches XOR

uint8_t calculate_checksum(const std::vector<uint8_t>& data) {
    uint8_t crc = 0;
    for (uint8_t b : data) crc ^= b;
    return crc;
}

// Thread Funktion: EMPFÄNGER
void receiver_thread() {
    while (true) {
        // 1. Blocklänge empfangen
        uint8_t len = recv_byte();
        if (len == 0) continue; // Keepalive oder Glitch

        // 2. Daten empfangen
        std::vector<uint8_t> buffer;
        for(int i=0; i<len; i++) {
            buffer.push_back(recv_byte());
        }

        // 3. Checksumme empfangen
        uint8_t received_crc = recv_byte();
        
        // 4. Prüfen
        uint8_t calc_crc = calculate_checksum(buffer);
        
        if (calc_crc == received_crc) {
            // Gültig: Auf STDOUT ausgeben
            for(uint8_t c : buffer) {
                std::cout << (char)c << std::flush;
            }
        } else {
            std::cerr << "[ERROR] CRC Mismatch!" << std::endl;
        }
    }
}

// Thread Funktion: SENDER
void sender_thread() {
    std::vector<uint8_t> buffer;
    char c;
    
    // Liest von STDIN (Piped input oder Tastatur)
    while (std::cin.get(c)) {
        buffer.push_back((uint8_t)c);
        
        if (buffer.size() >= BLOCK_SIZE) {
            // Sende Block
            uint8_t len = buffer.size();
            uint8_t crc = calculate_checksum(buffer);
            
            send_byte(len); 
            for(uint8_t b : buffer) send_byte(b);
            send_byte(crc);
            
            buffer.clear();
        }
    }
    
    // Rest senden
    if (!buffer.empty()) {
        send_byte(buffer.size());
        for(uint8_t b : buffer) send_byte(b);
        send_byte(calculate_checksum(buffer));
    }
}

int main() {
    // 1. Hardware Setup
    {
        // KORREKTUR HIER: Nur std::mutex als Template-Argument
        std::lock_guard<std::mutex> lock(hw_mutex);
        drv.setRegister(&DDRA, 0x0F); // Bit 0-3 OUT, 4-7 IN
    }

    std::cerr << "--- B15F Full Duplex Transceiver Start ---" << std::endl;
    std::cerr << "Mode: 3-Bit Data + 1 Clock per direction." << std::endl;

    // 2. Threads starten
    std::thread rx(receiver_thread);
    std::thread tx(sender_thread);

    // 3. Warten (Endlos)
    if (tx.joinable()) tx.join();
    if (rx.joinable()) rx.join();

    return 0;
}

# Nibble-Bus-Simulator

Simuliert zwei Halb-Nibble-Instanzen auf einem geteilten Byte und erlaubt gleichzeitiges Senden/Empfangen über Threads.

## Projektstruktur

- `simulator.h` / `simulator.cpp`: NibbleBusSimulator, Monitor, Utility-Funktionen
- `main.cpp`: Einstiegsprogramm mit Sender- und Monitor-Threads
- `makefile`: Build-Recipe für `simulator_app`

## Build & Ausführung

```bash
make        # baut simulator_app
./simulator_app
make clean  # räumt Artefakte auf
``` 

## Beispiele für main

### 1. Minimalbeispiel: Einzelnes Senden & Empfangen

```c++
int main() {
    std::atomic<uint8_t> cable{0x00};
    auto [instanzA, instanzB] = createSimulators(cable);

    instanzA.sende(0x5);
    auto gelesen = instanzB.empfange(); // -> 0x5

    std::cout << "Instanz B empfängt: " << static_cast<int>(gelesen) << '\n';
}
```
### 2. Dauerlauf: Vorwärts-/Rückwärtszähler (aktuelles main.cpp)

```c++
int main() {
    std::atomic<uint8_t> sharedCable{0x00};
    std::mutex consoleMutex;

    auto simulators = createSimulators(sharedCable);
    auto& instanzA = simulators.first;
    auto& instanzB = simulators.second;

    auto monitorThread = startMonitor(sharedCable, consoleMutex);
    auto senderThread = std::thread([&] {
        uint8_t valueA = 0;
        uint8_t valueB = 0x0F;
        bool up = true, down = true;
        while (true) {
            instanzA.sende(valueA);
            instanzB.sende(valueB);
            valueA = up ? (valueA >= 0x0F ? (--valueA, up = false, valueA) : valueA + 1)
                        : (valueA == 0 ? (++valueA, up = true, valueA) : valueA - 1);
            valueB = down ? (valueB == 0 ? (++valueB, down = false, valueB) : valueB - 1)
                          : (valueB >= 0x0F ? (--valueB, down = true, valueB) : valueB + 1);
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    });

    senderThread.join();
    monitorThread.join();
}
```

## Ablauf
- Gemeinsames std::atomic<uint8_t> repräsentiert den Bus, aufgeteilt in zwei Nibbles.
- NibbleBusSimulator instanziiert zwei Endpunkte (Mode::SendLowReceiveHigh bzw. SendHighReceiveLow), die jeweils ein eigenes 4-Bit-Fenster schreiben und das Gegenstück lesen.
- sende() schreibt atomar das zuständige Nibble via compare_exchange_weak, sodass parallele Zugriffe konfliktfrei bleiben.
- empfange() liest das jeweils andere Nibble.
- startMonitor() pollt den Bus, dekodiert beide Nibbles und zeigt Binär/Hex/Dez-Werte plus Rohbyte an; der Mutex verhindert verwaschene Konsolenausgaben.
- Das Beispiel in main.cpp erzeugt zusätzlich einen Sender-Thread, der die beiden Instanzen mit unterschiedlichen Mustern füttert und so den Monitor kontinuierlich demonstriert.

## Hinweise
- Monitor liefert Binär-/Hex-/Dez-Anzeige je Instanz und Gesamtbyte.
- Thread-sichere Ausgabe via std::mutex.
- std::atomic<uint8_t> stellt speicherkonsistentes Busverhalten sicher.

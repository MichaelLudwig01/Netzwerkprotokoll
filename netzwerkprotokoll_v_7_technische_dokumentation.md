# Netzwerkprotokoll V7 – Technische Spezifikation

**Version:** 1.0 (B15F Implementation)
**Status:** Active Development
**Layer:** Layer 2 (Data Link) bis Layer 4 (Transport) Hybrid

---

## High-Level Übersicht

Das **Netzwerkprotokoll V7** ist ein proprietäres, verbindungsorientiertes Kommunikationsprotokoll, das speziell für die **B15F-Hardware-Plattform** entwickelt wurde. Es ermöglicht eine **Full-Duplex-Übertragung** von Textnachrichten und Binärdateien über eine parallele 8‑Bit‑Schnittstelle (Twisted Pair).

### Hauptmerkmale

* **Full-Duplex Emulation:** Gleichzeitiges Senden und Empfangen durch Multithreading (`std::thread` für Rx/Tx).
* **Physische Abstraktion:** Übertragung von 8‑Bit‑Bytes über eine getaktete 3‑Bit‑Nibble‑Schnittstelle (Layer 1/2).
* **Reliability:** Integrierte Prüfsummen (Checksum) und ARQ‑Mechanismen (Automatic Repeat Request) zur Anforderung fehlerhafter Pakete.
* **Thread‑Safety:** Hardware‑Zugriffe sind durch Mutex geschützt (`hwMutex`), um Race Conditions auf dem B15F‑Board zu verhindern.

### Abgrenzung zu TCP/UDP

Im Gegensatz zu TCP, das für IP‑Netzwerke konzipiert ist, arbeitet dieses Protokoll **direkt auf der Hardware‑Schicht (GPIOs)** ohne darunterliegenden IP‑Stack.

* **Warum kein TCP?** Der Overhead von TCP/IP wäre für die direkte GPIO‑Ansteuerung zu hoch. Zudem benötigt die B15F‑Plattform eine spezielle Synchronisation (Clock‑Lines), die Standard‑TCP nicht bietet.
* **Vergleich:** Es verhält sich wie eine vereinfachte TCP‑Variante (Stop‑and‑Wait oder Selective Repeat ARQ) über eine serielle Punkt‑zu‑Punkt‑Verbindung.

---

## 1. Paket‑Struktur (Layer 4 Framing)

Die logische Datenübertragung erfolgt in Frames. Das Framing wird in `Protocol::packMessage` definiert.

### Header Spezifikation

Das Protokoll verwendet einen statischen Overhead von **6 Bytes** pro Paket (plus Payload).

**Byte‑Order:** Little Endian (Host‑Native, da Sender/Empfänger identische Architekturen nutzen).

| Byte Offset | Feldname | Länge | Beschreibung |
| --- | --- | --- | --- |
| 0 | **SOH** | 1 Byte | Start of Header (Konstante `0x01`). Markiert den Rahmenbeginn. |
| 1 | **LEN** | 1 Byte | Länge der Payload (`0` bis `255`). |
| 2 | **TYPE** | 1 Byte | Typ des Pakets (siehe Tabelle unten). |
| 3 | **CSUM** | 1 Byte | XOR‑Prüfsumme über `TYPE` und `PAYLOAD`. |
| 4 | **STX** | 1 Byte | Start of Text (Konstante `0x02`). Trennt Header von Daten. |
| 5 ... N | **PAYLOAD** | Var | Die eigentlichen Nutzdaten (Max. 255 Bytes). |
| N + 1 | **ETX** | 1 Byte | End of Text (Konstante `0x03`). Markiert das Rahmenende. |

### Paket‑Typen (`TYPE`)

Definiert in `protocol.h`.

| Hex | Name | Funktion |
| --- | --- | --- |
| `0x10` | `TYPE_TEXT` | Einfache Chat‑Nachricht. |
| `0x20` | `TYPE_FILE_START` | Initiiert Dateitransfer (Payload enthält Metadaten/Name). |
| `0x21` | `TYPE_FILE_CHUNK` | Enthält ein Fragment einer Datei. |
| `0x22` | `TYPE_FILE_END` | Signalisiert Abschluss des Transfers. |
| `0x30` | `TYPE_RESEND_REQ` | Fordert Neuübertragung an (Fehlerbehandlung). |
| `0x31` | `TYPE_RESEND_END` | Spezieller Resend‑Request für das End‑Paket. |

---

## 2. Verbindungs‑Management (Layer 2 Link Setup)

Das System nutzt eine dynamische **Master/Slave‑Aushandlung** auf physischer Ebene, um die Taktung (Clock) zu synchronisieren. Dies geschieht in `ConnectionHandler::connect()`.

### Verbindungsaufbau (Handshake)

Es gibt keinen klassischen 3‑Way‑Handshake (SYN/ACK) wie bei TCP, sondern eine **hardware‑nahe Synchronisation**.

1. Beide Boards starten und lauschen ("Listening").
2. Ein Timeout‑Mechanismus (`handshakeTimeoutSec`) bestimmt die Rolle.
3. Der Knoten, dessen Timeout zuerst abläuft, wird **Master** und treibt den Takt.
4. Der andere Knoten erkennt den Takt und wird **Slave**.

```mermaid
sequenceDiagram
    participant BoardA as Board A (Sender)
    participant BoardB as Board B (Empfänger)
    
    Note over BoardA, BoardB: Beide starten im LISTEN Mode
    
    BoardA->>BoardA: Timeout Counter läuft...
    BoardB->>BoardB: Timeout Counter läuft...
    
    Note over BoardA: Timeout erreicht (5s)
    BoardA->>BoardB: Setzt Clock HIGH (Wird Master)
    
    BoardB->>BoardB: Erkennt Clock HIGH
    Note over BoardB: Wird Slave
    
    BoardA->>BoardB: Handshake Complete Signal
    BoardB-->>BoardA: Bestätigung (implizit durch Sync)
    
    Note over BoardA, BoardB: STATE: ESTABLISHED

```

### Physische Übertragung (Nibble‑Verfahren)

Da nur wenige Pins zur Verfügung stehen, werden Bytes in **Nibbles** (Halb‑Bytes) zerlegt (siehe `ConnectionHandler::send3Bit` und `TransferLayer`).

* **Daten‑Pins:** 3 Bits parallel.
* **Clock‑Pin:** 1 Bit zur Synchronisation.
* **Escape‑Sequenzen:** Das Protokoll nutzt Escape‑Codes (`CMD_ESC = 7`), um den Wert `7` von Steuerbefehlen zu unterscheiden.

---

## 3. Zuverlässigkeits‑Mechanismen (Reliability)

Die Zuverlässigkeit wird auf zwei Ebenen gewährleistet:

### 1. Datenintegrität (Checksum)

Jedes Paket enthält im Header das Feld `CSUM`.

* **Algorithmus:** XOR‑Verknüpfung aller Payload‑Bytes sowie des `TYPE`‑Feldes.
* **Prüfung:** `Protocol::unpackMessage` berechnet die Checksumme neu. Stimmt sie nicht mit dem empfangenen `CSUM`‑Byte überein, wird das Paket verworfen.

### 2. Error Recovery (ARQ)

Das System implementiert ein **Automatic Repeat Request (ARQ)** Schema.

* Wenn der Empfänger (`MessageLayer`) eine Lücke in den Daten oder eine fehlerhafte Checksumme feststellt (bzw. ein Paket fehlt), sendet er ein Paket vom Typ `TYPE_RESEND_REQ`.
* Der Sender reagiert daraufhin mit der erneuten Übertragung der angeforderten Daten.

**TODO / Anmerkung zur Sequenznummer:**
*Im bereitgestellten Code `protocol.h` ist kein explizites Sequenznummern‑Feld im Header sichtbar. Es wird angenommen, dass bei Dateitransfers (`TYPE_FILE_CHUNK`) die Sequenzinformation entweder im Payload eingebettet ist oder das Protokoll streng sequenziell (Stop‑and‑Wait) arbeitet.*

---

## 4. Zustandsautomat (State Machine)

Das System kann als Zustandsautomat betrachtet werden, der hauptsächlich durch den `ConnectionHandler` und den `MessageLayer` gesteuert wird.

### Zustände

1. **INIT:** Hardware‑Initialisierung, Ordner erstellen.
2. **HANDSHAKE_WAIT:** Warten auf Takt oder Timeout.
3. **CONNECTED:** Link ist stabil, Worker‑Threads laufen.
4. **TRANSFER_IDLE:** Bereit für Nachrichten.
5. **TRANSFER_BUSY:** Dateiübertragung läuft.
6. **ERROR/RESET:** Verbindungsverlust oder SIGINT.

```mermaid
stateDiagram-v2
    [*] --> INIT
    INIT --> HANDSHAKE_WAIT
    
    HANDSHAKE_WAIT --> CONNECTED : Timeout (Master) oder Clock Detect (Slave)
    HANDSHAKE_WAIT --> ERROR_RESET : Hardware Fail
    
    CONNECTED --> TRANSFER_IDLE : Threads gestartet
    
    TRANSFER_IDLE --> TRANSFER_BUSY : sendByte() / receiveByte()
    TRANSFER_BUSY --> TRANSFER_IDLE : EOT (End of Transmission)
    
    TRANSFER_BUSY --> ERROR_RESET : Link Loss / Sync Lost
    TRANSFER_IDLE --> ERROR_RESET : SIGINT / CTRL+C
    
    ERROR_RESET --> [*] : Cleanup & Exit

```

---

## 5. Fehlerbehandlung

### Korrupte Pakete

* **Erkennung:** Durch `Protocol::calculateChecksum`.
* **Aktion:** Das Paket wird vom Empfänger verworfen. Der Empfänger sendet `NAK` (`CHAR_NAK`) oder einen `TYPE_RESEND_REQ` (abhängig von der Implementierung im `MessageLayer`).

### Timeout & Verbindungsverlust

* Das System sendet periodisch "Keep‑Alive" oder prüft den Takt.
* Wird die Verbindung unterbrochen, ruft `ConnectionHandler` den `linkResetCallback` auf, um den Rx‑State (`TransferLayer::resetRxState`) zurückzusetzen und Datenmüll zu verwerfen.

### Signal Handling

* Das Programm fängt `SIGINT` (CTRL+C) ab.
* Der `SignalHandler` sorgt dafür, dass alle Ports auf `0` gesetzt werden (`globalConn->safeHardwareReset()`), um den Hardware‑Zustand des Boards definiert zu hinterlassen.

---

## 6. Code‑Beispiele (API Nutzung)

### Nachricht senden (Application Layer)

```cpp
// Beispiel: Senden einer Textnachricht im Code
// Zugriff meist über InputHandler oder MessageLayer

std::string myText = "Hallo Welt";
// Verpacken
std::vector<uint8_t> frame = Protocol::packMessage(myText, TYPE_TEXT);

// Über TransferLayer senden (Byte für Byte)
for (uint8_t byte : frame) {
    transferLayer.sendByte(byte);
}
```

### Server Loop (Main)

```cpp
// Setup
B15F& drv = B15F::getInstance();
ConnectionHandler conn(cfg, drv, sysCfg, monitor);

// Verbindung aufbauen
if (conn.connect()) {
    conn.start(); // Startet Background Threads
}

// Hauptschleife
while(keepRunning) {
    std::string msg;
    // Prüfen ob Nachricht vollständig empfangen wurde
    if (messenger.update(msg)) {
        std::cout << "Neue Nachricht: " << msg << std::endl;
    }
}
```

Hier ist die erweiterte, tiefergehende technische Dokumentation. Sie konzentriert sich auf die internen Mechanismen (insbesondere das Threading und Queuing im `ConnectionHandler`) und bietet eine vollständige Referenz aller Methoden.

---

# Architektur‑Referenz & Code‑Dokumentation: Netzwerkprotokoll V7

Diese Dokumentation beschreibt detailliert den internen Aufbau, den Datenfluss durch die Schichten und die Aufgaben jeder einzelnen Methode im Projekt.

---

## 1. Kern‑Architektur: Wie die Übertragung funktioniert

Das System basiert auf einem **Layer‑Modell**, wobei die kritischste Komponente die Entkopplung von Anwendungslogik und Hardware‑Steuerung durch **Queues** (Warteschlangen) ist.

### 1.1 Das Queue‑Prinzip im `ConnectionHandler`

Der `ConnectionHandler` agiert als Schnittstelle zur physischen Hardware (Layer 1). Da das "Wackeln" an den Pins (Bit‑Banging) Zeit kostet und synchron zum Takt des Partners laufen muss, darf dies nicht den Haupt‑Thread (der Eingaben und Logik verarbeitet) blockieren.

**Mechanismus:**

1. **Producer (TransferLayer/Main Thread):** Ruft `send3Bit()` auf. Diese Methode berechnet das Nibble und schiebt es in die `sendQueue`. Dieser Vorgang dauert nur Mikrosekunden.
2. **Consumer (Worker Thread / `workLoop`):** Ein separater Thread läuft in einer Endlosschleife. Er prüft, ob Daten in der `sendQueue` liegen.
* Falls **JA**: Er holt das Nibble, legt es auf die Pins, toggelt den Clock‑Pin und wartet aktiv (Busy Wait) auf die Antwort des Empfängers.
* Falls **NEIN**: Er sendet `CMD_ESC` + `ESC_IDLE` (Leerlauf‑Pakete), um die Verbindung ("Keep‑Alive") und den Takt aufrechtzuerhalten.


**Warum Mutex?**
Da der Main‑Thread (`push`) und der Worker‑Thread (`pop`) gleichzeitig auf dieselbe `std::queue` zugreifen könnten, schützt `queueMutex` diese Operationen vor Speicherfehlern (Race Conditions).

### 1.2 Der Weg eines Datenpakets (Happy Path)

Szenario: Der Benutzer tippt "Hallo".

1. **InputHandler (`processLine`):** Erkennt Text, ruft `MessageLayer::sendMessage("Hallo")` auf.
2. **MessageLayer (`sendMessage` -> `packMessage`):**
* Baut den Frame: `SOH | LEN=5 | TYPE_TEXT | CSUM | STX | H | a | l | l | o | ETX`.
* Speichert Frame in `m_pendingTx` (für Retransmission im Fehlerfall).
* Ruft für jedes Byte `TransferLayer::sendByte` auf.


3. **TransferLayer (`sendByte`):**
* Zerlegt 1 Byte (8 Bit) in 3 Nibbles (3+3+2 Bits).
* Ruft 3x `ConnectionHandler::send3Bit` auf.


4. **ConnectionHandler (`send3Bit`):** Pushed die 3 Nibbles in die `sendQueue`.
5. **ConnectionHandler (`workLoop` - Thread):**
* Holt Nibble aus Queue.
* Setzt Pins auf HIGH/LOW.
* Invertiert eigenen Clock‑Pin.
* Wartet, bis Partner Clock‑Pin invertiert (Handshake pro Nibble).


6. **Empfänger (Spiegelbildlich):**
* `workLoop` erkennt Clock‑Change -> liest Pins -> `recvQueue`.
* `TransferLayer` zieht aus `recvQueue` -> baut Byte zusammen.
* `MessageLayer` sammelt Bytes -> erkennt `ETX` -> prüft Checksumme -> `ACK`.


### 1.3 Verhalten bei Fehlern (Error Flows)

**A. Bit‑Fehler (Leitungstörung)**

* Der Empfänger stellt nach dem Zusammensetzen fest: `calculateChecksum()` stimmt nicht mit Header‑CSUM überein.
* **Aktion:** Paket wird verworfen. Empfänger sendet `NAK`.
* **Sender:** Empfängt `NAK`, holt das Paket aus `m_pendingTx` und sendet es sofort erneut.

**B. Verbindungsabbruch (Kabel gezogen)**

* In der `workLoop` wartet der Sender auf das Clock‑Signal des Partners.
* Dauert dies länger als 1 Sekunde (`Timeout`), bricht die Loop ab.
* **Recovery:**
* Queues werden geleert (`swap`).
* `linkResetCallback` wird gefeuert (informiert `MessageLayer` zum Resetten der State‑Machine).
* `connect()` wird aufgerufen (Warten auf neuen Handshake).


---

## 2. Detaillierte Code‑Dokumentation (Datei für Datei)

### 2.1 `connection_handler.cpp` & `.h` (Physical Layer)

Verwaltet die direkte Hardware‑Interaktion und das Threading.

* **`ConnectionHandler(...)` (Konstruktor):** Initialisiert die B15F‑Register (DDR auf Output für Sendepins).
* **`connect()`:**
* Implementiert die Master/Slave‑Aushandlung.
* Setzt alle Pins auf 0.
* Nutzt `determineRoleByTimeout()`: Wer zuerst ein Timeout hat, wird Master (Clock‑Treiber).
* Synchronisiert sich mit dem Partner, bis beide bereit sind.


* **`start()` / `stop()`:** Startet bzw. stoppt den `workerThread`, der die `workLoop` ausführt.
* **`send3Bit(uint8_t data)`:**
* *Thread‑Safe:* Nutzt `queueMutex`.
* Maskiert die unteren 3 Bits (`0x07`) und schiebt sie in die `sendQueue`.


* **`getReceived3Bit(uint8_t& data)`:**
* *Thread‑Safe:* Nutzt `queueMutex`.
* Holt empfangene Nibbles aus der `recvQueue` für den `TransferLayer`.


* **`workLoop()` (Kernstück):**
* Läuft endlos im Hintergrund‑Thread.
* **Priorität 1:** Escape‑Sequenzen senden (wenn Queue leer ist).
* **Priorität 2:** Daten aus `sendQueue` senden.
* **Physisches Protokoll:** Setzt Daten‑Pins + Clock‑Pin -> Wartet auf Clock‑Flanke des Partners (Ack auf Bitebene).
* **Recovery:** Erkennt Timeouts und startet `connect()` neu.


* **`safeHardwareReset()`:** Setzt Pins auf 0. Wichtig beim Beenden (STRG+C), damit die Hardware nicht in einem "High"‑Zustand verbleibt (Kurzschlussgefahr beim Umstecken).

### 2.2 `transfer_layer.cpp` & `.h` (Data Link Layer)

Übersetzt zwischen logischen Bytes und physischen 3‑Bit‑Paketen.

* **`sendByte(uint8_t inByte)`:**
* Nimmt ein 8‑Bit Byte.
* Zerlegt es mittels Bit‑Shifting (`>>`) in drei Teile:
1. Bits 7,6,5
2. Bits 4,3,2
3. Bits 1,0 (Bit 2 ist 0)


* Ruft 3x `m_connection.send3Bit` auf.


* **`receiveByte(uint8_t& outByte)`:**
* Arbeitet als State‑Machine mit `m_nibbleCounter` (0, 1, 2).
* Sammelt 3 Nibbles aus der Connection‑Queue.
* Setzt diese mittels Bit‑Oder (`|=`) wieder zu einem Byte zusammen.
* Gibt `true` zurück, sobald ein volles Byte fertig ist.


* **`resetRxState()`:** Setzt den `m_nibbleCounter` auf 0 zurück. Wichtig nach einem Verbindungsabbruch, damit wir nicht mitten im Byte anfangen zu lesen.

### 2.3 `protocol.h` (Helper)

Reine Hilfsklasse für Framing (Stateless).

* **`packMessage(...)`:**
* Erstellt einen `std::vector<uint8_t>`.
* Fügt Header hinzu: `SOH`, `LEN`, `TYPE`.
* Berechnet Checksumme via `calculateChecksum`.
* Fügt Payload und `ETX` hinzu.


* **`unpackMessage(...)`:**
* Prüft die Struktur (`SOH` am Anfang, `ETX` am Ende).
* Prüft Länge (`LEN` Byte vs. tatsächliche String‑Länge).
* Verifiziert `CSUM`.
* Füllt das `DecodedMessage` Struct.


* **`calculateChecksum(...)`:** Führt ein XOR (`^=`) über alle Bytes der Nachricht und den Typ durch. Simpel, aber effektiv gegen einzelne Bitkipper.

### 2.4 `message_layer.cpp` & `.h` (Transport Layer)

Hier liegt die komplexe Logik für Zuverlässigkeit (Reliability) und Dateitransfer.

* **`sendMessage(string)`:** Verpackt Text und startet den Sendevorgang (`startPendingTx`).
* **`sendFile(path)`:**
* Liest Datei in 200‑Byte‑Chunks (`CHUNK_SIZE`).
* Speichert alle Chunks in `m_sentChunks` (für eventuelle Resends).
* Sendet zuerst `TYPE_FILE_START` (Metadaten).


* **`update(outMessage)`:**
* Wird periodisch von `main` aufgerufen (Polling).
* Liest Bytes vom `TransferLayer` in `m_rxBuffer`.
* Erkennt Frame‑Grenzen (`SOH` ... `ETX`).
* Bei vollständigem Frame: Ruft `Protocol::unpackMessage` auf.
* **Switch‑Case über Nachrichtentyp:**
* `TYPE_TEXT`: Gibt Text an Main zurück, sendet `ACK`.
* `TYPE_FILE_CHUNK`: Speichert Teil in `m_receivedChunks`, sendet `ACK` (Stop‑and‑Wait).
* `TYPE_RESEND_REQ`: Sucht angefordertes Paket im Speicher und sendet es erneut.
* `CHAR_ACK`: Markiert aktuelles Paket als erledigt (`m_waitingForAck = false`), triggert Senden des nächsten Pakets (`maybeSendNextTx`).


* **Timeout‑Logik:** Zählt Zyklen (`m_ackWaitCycles`). Wenn zu lange kein ACK kommt -> `resendPendingTx()`.


* **`requestMissingPackets()`:** Prüft bei Dateiempfang, ob IDs in der Map `m_receivedChunks` fehlen (Lücken) und sendet `TYPE_RESEND_REQ` für jede Lücke.

### 2.5 `input_handler.cpp` & `.h` (Application Interface)

Abstrahiert die Benutzereingabe.

* **`start()`:** Startet einen Thread für `inputLoop`.
* **`inputLoop()`:**
* Erkennt mittels `isatty`, ob Daten interaktiv (Tastatur) oder via Pipe (`echo "..." | ./main`) kommen.
* Liest Zeilen via `std::getline`.
* Ruft `processLine` auf.


* **`processLine(line)`:**
* Prüft auf Kommando `upload <dateiname>`.
* Falls Upload: Validiert Dateipfad -> `msgLayer.sendFile()`.
* Sonst: Prüft Länge (<255) -> `msgLayer.sendMessage()`.


### 2.6 `monitor.cpp` & `.h` (Logging)

Zentrales Logging‑System.

* **`setRole()`:** Entscheidet anhand des Handshake‑Ergebnisses, ob in `Client_...log` oder `Server_...log` geschrieben wird.
* **`logMessage/logSend/logRecv`:**
* Thread‑Safe durch `logMutex`.
* Gibt Daten sowohl auf `std::cout` (Konsole) als auch in den `std::ofstream` (Datei) aus.
* Formatiert die Ausgabe in Spalten (TX | RX | INFO).


---

## 3. Zustandsdiagramm: Senden einer Datei (Sequenz)

Um die Interaktion der Methoden zu verdeutlichen, hier der Ablauf beim Senden einer Datei:

1. **Init:** `InputHandler` ruft `MessageLayer::sendFile("bild.jpg")` auf.
2. **Setup:** `MessageLayer` liest Datei, füllt `m_sentChunks`.
3. **Start:** Sendet `TYPE_FILE_START` (Name + Größe).
* *Status:* `m_waitingForAck = true`.


4. **Wait:** `MessageLayer::update()` wird zyklisch aufgerufen, tut aber nichts (da wartend).
5. **ACK:** Empfänger bestätigt `FILE_START` mit `ACK`.
* `handleAck()` setzt `m_waitingForAck = false`.


6. **Loop (Chunk 1):** `maybeSendNextTx()` wird aktiv.
* Holt Chunk 1 aus Map.
* Packt Frame `TYPE_FILE_CHUNK`.
* Sendet Frame via `TransferLayer`.
* Setzt `m_waitingForAck = true`.


7. **Repeat:** Schritt 5 & 6 wiederholen sich bis zum letzten Chunk.
8. **End:** Sendet `TYPE_FILE_END`. Empfänger prüft Vollständigkeit und sendet finales `ACK`.

## 4. Wichtige Konstanten & Konfiguration (`protocol.h`, `message_layer.cpp`)

* `CHUNK_SIZE = 200`: Nutzlast pro Paket. Kleiner als 255 (Maximalwert Byte), um Platz für Header zu lassen.
* `ACK_TIMEOUT_CYCLES`: Anzahl der `update()` Aufrufe, bevor ein Paket ohne Antwort als verloren gilt (Retransmission).
* `CHAR_SOH (0x01)` / `CHAR_ETX (0x03)`: Rahmenbegrenzer, dürfen im Byte‑Strom der `ConnectionLayer` vorkommen, werden aber durch das Framing auf Layer 4 isoliert.

---

# Anhang A: Glossar und Begriffsdefinitionen

Dieses Glossar definiert zentrale Begriffe, die im Quellcode und in der Architektur des **Netzwerkprotokoll V7** verwendet werden.

## 1. Datenstrukturen & Einheiten

### **Frame (Datenrahmen)**

Die kleinste logische Dateneinheit auf Layer 4 (Transport‑Ebene). Ein Frame besteht aus einem **Header** (Metadaten wie Typ und Länge) und der **Payload** (Nutzdaten).

* *Struktur im Projekt:* `[SOH] [LEN] [TYPE] [CSUM] [STX] [PAYLOAD...] [ETX]`

### **Payload (Nutzdaten)**

Die eigentlichen Daten, die übertragen werden sollen (z. B. der Text einer Chat‑Nachricht oder ein Teil einer Datei). Im Gegensatz zum Header enthält die Payload keine Steuerinformationen für das Protokoll selbst.

* *Limit:* Maximal 255 Byte pro Frame.

### **Nibble (im Kontext B15F)**

In der Standard‑Informatik ein "Halb‑Byte" (4 Bits). In diesem Projekt bezeichnet es die **3‑Bit‑Fragmente**, in die ein 8‑Bit‑Byte zerlegt wird, um über die begrenzten Leitungen (Pins 0‑2) gesendet zu werden.

* *Prozess:* Ein Byte wird in drei Teile zerlegt (3 Bits + 3 Bits + 2 Bits) und sequenziell übertragen.

### **Chunk (Dateisegment)**

Ein Fragment einer größeren Datei. Da Frames maximal 255 Byte fassen, werden große Dateien (z. B. Bilder) in Blöcke (Chunks) von je 200 Byte zerteilt (`CHUNK_SIZE`), einzeln nummeriert und versendet.

---

## 2. Hardware & Threading (System‑Ebene)

### **Mutex (Mutual Exclusion)**

Ein Synchronisationsobjekt, das verhindert, dass mehrere Threads gleichzeitig auf dieselbe Ressource zugreifen und Daten korrumpieren (Race Conditions).

* **`hwMutex`:** Schützt den Zugriff auf die physischen Hardware‑Register (`PORTA`, `PINA`), damit Sender und Empfänger sich nicht gegenseitig die Signale überschreiben.
* **`queueMutex`:** Schützt die Warteschlangen (`std::queue`) beim Datenaustausch zwischen Hauptprogramm und Netzwerk‑Thread.

### **Thread (Worker Thread)**

Ein separater Ausführungsstrang (`std::thread`), der parallel zum Hauptprogramm läuft.

* *Im Projekt:* Der `ConnectionHandler` nutzt einen Worker‑Thread für die `workLoop`, um die Hardware permanent zu überwachen (Empfang) und Daten zu senden, ohne dass die Benutzereingabe blockiert.

### **Queue (Warteschlange)**

Ein Puffer‑Speicher nach dem FIFO‑Prinzip (First‑In‑First‑Out).

* *Funktion:* Der `MessageLayer` legt Daten in die Queue. Der Hardware‑Thread holt sie ab, wenn die Leitung frei ist. Dies entkoppelt die schnelle Software‑Logik von der langsamen Hardware‑Übertragung.

---

## 3. Protokoll‑Steuerung (Control Logic)

### **Escape‑Sequenz / Escape Character**

Ein Mechanismus, um Steuerzeichen von Datendaten zu unterscheiden.

* *Problem:* Da wir nur 3 Bit (Werte 0‑7) haben, ist der Wert `7` (`CMD_ESC`) reserviert.
* *Lösung:* Will man eine "echte" 7 senden, schickt man `CMD_ESC` gefolgt von `ESC_SEVEN`. Will man "Nichts" (Idle) senden, schickt man `CMD_ESC` gefolgt von `ESC_IDLE`.

### **Handshake (Master/Slave)**

Der Prozess der Verbindungsaufnahme. Da es keine zentrale Clock gibt, handeln die Boards aus, wer den Takt vorgibt.

* **Master:** Gewinnt die Aushandlung (via Timeout) und steuert die Clock‑Leitung aktiv.
* **Slave:** Erkennt den Takt des Masters und reagiert darauf.

### **ARQ (Automatic Repeat Request)**

Ein Fehlerkorrekturverfahren. Wenn der Empfänger ein kaputtes Paket erkennt (Checksumme falsch) oder ein Paket fehlt (Lücke in Chunk‑IDs), fordert er den Sender aktiv auf, dieses Paket erneut zu senden (`TYPE_RESEND_REQ`).

### **Checksum (Prüfsumme)**

Ein Wert, der aus den Daten berechnet wird, um Übertragungsfehler zu erkennen.

* *Algorithmus:* XOR‑Verknüpfung aller Bytes. Wenn die berechnete Summe beim Empfänger nicht mit dem Wert im `CSUM`‑Headerfeld übereinstimmt, ist das Paket "korrupt".

### Clock (Takt) / Handshake-Strobe

Bezeichnet im Kontext dieses Projekts kein zeitbasiertes Signal (feste Frequenz), sondern ein *ereignisbasiertes Steuersignal* für den asynchronen Datenaustausch (Lock-Step-Verfahren).

* Funktion: Ein Flankenwechsel (Low → High oder High → Low) signalisiert dem Partner: "Gültige Daten liegen an den Pins 0-2 an."

* Besonderheit (Wait-State): Der Sender toggelt die Clock und pausiert dann sofort (Busy Wait). Er läuft erst weiter, wenn der Empfänger durch Togglen seiner eigenen Clock-Leitung den Erhalt der Daten bestätigt hat. Dies macht einen Datenüberlauf (Buffer Overflow) auf Hardware-Ebene unmöglich.

* asynchrone Lock-Step-Prinzip:

```mermaid
sequenceDiagram
    participant Sender
    participant Empfaenger
    
    Note over Sender: 1. Legt Daten an (Pins 0-2)
    Sender->>Empfaenger: 2. Toggelt Clock (Signalisiert: "Hier, nimm!")
    
    rect rgb(240, 240, 240)
        Note over Sender: WARTEZUSTAND (Busy Wait)<br/>Sender blockiert, bis Antwort kommt
    end
    
    Note over Empfaenger: Erkennt Clock-Flanke<br/>Liest Daten ein
    Empfaenger->>Sender: 3. Toggelt eigene Clock (Signalisiert: "Habe gelesen!")
    
    Note over Sender: Erkennt Bestätigung<br/>Macht weiter mit nächstem Nibble
```
---

## 4. Steuerzeichen (ASCII Control Chars)

Diese Standard‑ASCII‑Zeichen werden im Header zur Rahmenerkennung (Framing) genutzt:

| Zeichen | Hex | Name | Bedeutung im Projekt |
| --- | --- | --- | --- |
| **SOH** | `0x01` | Start of Header | "Achtung, hier beginnt ein neues Paket." |
| **STX** | `0x02` | Start of Text | "Header zu Ende, jetzt kommen die Nutzdaten." |
| **ETX** | `0x03` | End of Text | "Paket ist hier zu Ende." |
| **ACK** | `0x06` | Acknowledge | "Paket erfolgreich empfangen." |
| **NAK** | `0x15` | Negative Ack | "Paket war fehlerhaft/korrupt." |

---

*Ende der Dokumentation.*


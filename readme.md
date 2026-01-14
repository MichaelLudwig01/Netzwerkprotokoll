# B15F Full-Duplex File Transfer System

Ein multithreading-fähiges Netzwerkprotokoll für das **B15F-Board**, das Textnachrichten und große Dateien über eine **8-Bit-Leitung (Twisted Pair)** überträgt.

---

## Features

- **Full-Duplex**  
  Gleichzeitiges Senden und Empfangen durch separate Threads.

- **Thread-Safe**  
  Hardware-Zugriffe sind durch Mutex geschützt (verhindert Abstürze).

- **Dateitransfer**  
  Zerlegt Dateien > 255 Byte automatisch in Chunks und setzt sie beim Empfänger zusammen.

- **Pipe-Support**  
  Unterstützt Automatisierung via Linux Pipes  
  (`echo "..." | ./main`).

---

## Installation & Kompilieren

Das Projekt benötigt **C++17** und die **B15F-Bibliothek**.

```bash
g++ -std=c++17 -o main \
main.cpp \
connection_handler.cpp \
input_handler.cpp \
message_layer.cpp \
monitor.cpp \
transfer_layer.cpp \
-lb15f -pthread
````

---

## Ordnerstruktur

Beim ersten Start erstellt das Programm automatisch zwei Ordner:

* **InputOrdner/**
  Hier müssen Dateien liegen, die gesendet werden sollen.

* **AusgabeOrdner/**
  Hier landen empfangene Dateien.

---

## Bedienung

Starte das Programm auf beiden Boards:

```bash
./main
```

Nach dem Handshake
`[Sync]: HANDSHAKE COMPLETE`
ist das System bereit.

---

## 1. Chatten

Einfach Text tippen und **Enter** drücken.

* **Limit:** Max. 255 Zeichen pro Nachricht

---

## 2. Dateien senden

Lege die Datei (z. B. `bild.jpg`) in den Ordner `InputOrdner/`.

Befehl im Programm:

```plaintext
upload bild.jpg
```

> **Hinweis:**
> Nur den Dateinamen angeben, keinen Pfad!

---

## 3. Automatisierung (Pipes)

stdin wird automatisch erkannt. Der Input-Thread verarbeitet entweder Textzeilen oder Binärdaten:

- **Text-Pipe** (Zeilen werden wie Tastatureingaben behandelt):

  ```bash
  echo "upload testdatei.bin" | ./main
  ```

- **Binär-Pipe** (Inhalt wird gespeichert und versendet):

  ```bash
  cat InputOrdner/test.bin | ./main --stdin-file test.bin
  ```

  Ohne `--stdin-file` wird als Dateiname `stdin.bin` verwendet.

Hinweis: Nach dem Ende der Pipe beendet sich nur der Input-Thread; das Programm läuft weiter und empfängt noch.

---

## Testen der Übertragung (Abnahme)

### Datei erstellen (Sender)

```bash
dd if=/dev/urandom of=InputOrdner/test.bin bs=1M count=10
```

### Senden

```plaintext
upload test.bin
```

### Verifizieren (Empfänger)

```bash
md5sum InputOrdner/test.bin      # Auf Board A
md5sum AusgabeOrdner/test.bin    # Auf Board B
```

✅ Die Hashes müssen identisch sein.

---

## Troubleshooting

* **Keine Verbindung?**
  Prüfen, ob Kabel gekreuzt sind (Crossover).

* **Programm beendet sich nicht?**
  `CTRL+C` drücken (Signal-Handler setzt Ports sicher auf `0` zurück).

* **Fehlerhafte Pakete?**
  Das Protokoll nutzt **ARQ (Automatic Repeat Request)** und sendet fehlerhafte Pakete automatisch erneut.
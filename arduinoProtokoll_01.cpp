//
// Created by Florian Fischer on 03.12.25.
//
#include <cstdint>    // uint8_t, int16_t, ...
#include <vector>     // std::vector
#include <string>     // std::string
#include <iostream>   // std::cout, std::cerr, ...
#include <iomanip>    // std::setw, std::setfill, std::hex, ...
#include <bitset>     // std::bitset
#include <stdexcept>  // std::invalid_argument
#include <thread>     // std::this_thread::sleep_for   (falls man sleep braucht)
#include <chrono>     // std::chrono::seconds etc.
#include "arduinoProtokoll_01.h"

// Pin-Definitionen
const uint8_t DATA_OUT_PINS[3] = {11, 10, 9}; // Ausgangsdaten-Bits, Senden
const uint8_t CLOCK_OUT_PIN    = 8;           // Ausgangstrigger, Senden

const uint8_t DATA_IN_PINS[3]  = {7, 6, 5};   // Eingangsdaten-Bits, Empfangen
const uint8_t CLOCK_IN_PIN     = 4;           // Eingangstrigger, Empfangen

const uint16_t SYMBOL_DELAY_MS = 500;         // Zeit zwischen Takten (Symbol-Übertragung)

// Bitmuster aus Byte extrahieren (siehe vorherige Theorie)
inline uint8_t bit765(uint8_t value)  { return (value >> 5) & 0x07; }
inline uint8_t bit432(uint8_t value)  { return (value >> 2) & 0x07; }
inline uint8_t bit10 (uint8_t value)  { return (value & 0x03) << 1; }

// --- Low-level IO-Funktionen ---

void setDataOutPins(uint8_t bits) {
  for (uint8_t i = 0; i < 3; i++)
    digitalWrite(DATA_OUT_PINS[i], (bits >> i) & 0x01);
}
uint8_t readDataInPins() {
  uint8_t value = 0;
  for (uint8_t i = 0; i < 3; i++)
    value |= (digitalRead(DATA_IN_PINS[i]) << i);
  return value;
}

// --- Symbol-Transaktion: 3 Bits senden & 3 Bits empfangen ---

uint8_t sendeUndEmpfange(uint8_t sendeBits, uint8_t symbolIdx) {
  // 1. Datenbits anlegen, Clock LOW
  setDataOutPins(sendeBits & 0x07);
  digitalWrite(CLOCK_OUT_PIN, LOW);

  Serial.print("Symbol "); Serial.print(symbolIdx+1);
  Serial.print(" sendet Bits: "); Serial.print(sendeBits, BIN);
  Serial.print(" (");
  for(int i=2; i>=0; i--) Serial.print((sendeBits >> i)&1);
  Serial.print("), ");

  delay(SYMBOL_DELAY_MS);

  // 2. Clock HIGH → Gegenstelle wertet jetzt aus
  digitalWrite(CLOCK_OUT_PIN, HIGH);

  delay(SYMBOL_DELAY_MS);

  // 3. Empfangswert aufnehmen
  uint8_t empfangeneBits = readDataInPins();

  Serial.print("empfängt Bits: ");
  Serial.print(empfangeneBits, BIN);
  Serial.print(" (");
  for(int i=2; i>=0; i--) Serial.print((empfangeneBits>>i)&1);
  Serial.println(")");

  // 4. Clock wieder auf LOW für Pause/Nächstes Symbol
  digitalWrite(CLOCK_OUT_PIN, LOW);
  delay(SYMBOL_DELAY_MS);

  return empfangeneBits;
}

// --- Kompletten Textblock übertragen ---

void transferTextAsSymbols(const uint8_t* sendBuffer, uint8_t* recvBuffer, size_t count) {
  Serial.println(F("=== Übertragung startet ==="));
  for (size_t i = 0; i < count; ++i) {
    uint8_t outByte = sendBuffer[i];
    Serial.print("Übertrage Byte "); Serial.print(i);
    Serial.print(": ASCII '"); Serial.print((char)outByte); Serial.print("' / 0x");
    Serial.println(outByte, HEX);

    // 3 Symbole pro Byte übertragen
    uint8_t in1 = sendeUndEmpfange(bit765(outByte), 0);
    uint8_t in2 = sendeUndEmpfange(bit432(outByte), 1);
    uint8_t in3 = sendeUndEmpfange(bit10(outByte), 2);

    // Zusammensetzen
    uint8_t inByte = 0;
    inByte |= (in1 & 0x07) << 5;
    inByte |= (in2 & 0x07) << 2;
    inByte |= (in3 & 0x06) >> 1;

    Serial.print("Empfangenes Byte: ");
    Serial.print(inByte, BIN); Serial.print(" / ASCII '");
    if (inByte >= 32 && inByte <= 126) Serial.print((char)inByte); else Serial.print('?');
    Serial.print("' / 0x"); Serial.println(inByte, HEX);

    recvBuffer[i] = inByte;
    Serial.println();
  }
  Serial.println(F("=== Übertragung fertig ==="));
}

// --- Setup und Loop ---

void setup() {
  Serial.begin(115200);
  for (uint8_t i = 0; i < 3; i++) {
    pinMode(DATA_OUT_PINS[i], OUTPUT);
    pinMode(DATA_IN_PINS[i], INPUT);
  }
  pinMode(CLOCK_OUT_PIN, OUTPUT);
  pinMode(CLOCK_IN_PIN, INPUT);

  // Setze alle Ausgangssignale initial LOW
  setDataOutPins(0); digitalWrite(CLOCK_OUT_PIN, LOW);

  Serial.println(F("Arduino Transceiver-System gestartet."));
}

void loop() {
  // Sendepuffer definieren (Beispieltext)
  const char text[] = "HTWK Leipzig";
  uint8_t rcv[sizeof(text)] = {0};

  transferTextAsSymbols((const uint8_t*)text, rcv, sizeof(text) - 1);

  // Zeige abschließend alles gesammelt
  Serial.println("\n--- Zusammenfassung ---");
  Serial.print("Gesendet:  ");
  Serial.println(text);
  Serial.print("Empfangen: ");
  for (size_t i = 0; i < sizeof(text) - 1; i++)
    Serial.print((char)rcv[i]);
  Serial.println();
  Serial.println("-----------------------");
  Serial.println();

  delay(4000); // Pause vor nächster Übertragung
}
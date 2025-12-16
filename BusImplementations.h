// BusImplementations.h
#pragma once
#include "IDataBus3Data1Sync.h"

#ifdef USE_ARDUINO
#include </Users/florianfischer/Library/Arduino15/packages/arduino/hardware/avr/1.8.6/cores/arduino/Arduino.h>

class ArduinoBus3Data1Sync : public IDataBus3Data1Sync {
    uint8_t dataPins[3];
    uint8_t syncPin;
public:
    ArduinoBus3Data1Sync(uint8_t d[3], uint8_t s) : syncPin(s) {
        for(int i=0;i<3;i++) dataPins[i]=d[i];
    }

    void begin() override {
        for(int i=0;i<3;i++) pinMode(dataPins[i], OUTPUT);
        pinMode(syncPin, OUTPUT);
    }

    void sendSymbol(uint8_t data3bit, bool sync) override {
        for(int i=0;i<3;i++)
            digitalWrite(dataPins[i], (data3bit >> i) & 1);
        digitalWrite(syncPin, sync ? HIGH : LOW);
    }

    void receiveSymbol(uint8_t &data3bit, bool &sync) override {
        data3bit = 0;
        for(int i=0;i<3;i++){
            pinMode(dataPins[i], INPUT);
            data3bit |= digitalRead(dataPins[i]) << i;
            pinMode(dataPins[i], OUTPUT);
        }
        pinMode(syncPin, INPUT);
        sync = digitalRead(syncPin);
        pinMode(syncPin, OUTPUT);
    }

    bool available() override { return true; }
    void waitForClock() override { delayMicroseconds(100); }
};

#else // B15

#include <b15f/b15f.h>

class B15Bus3Data1Sync : public IDataBus3Data1Sync {
    B15F &drv;
public:
    B15Bus3Data1Sync() : drv(B15F::getInstance()) {}

    void begin() override {
        drv.setRegister(&DDRA, 0x0F); // Bits 0-3 als Ausgang
    }

    void sendSymbol(uint8_t data3bit, bool sync) override {
        uint8_t value = (data3bit & 0x07) | ((sync?1:0)<<3);
        drv.setRegister(&PORTA, value);
    }

    void receiveSymbol(uint8_t &data3bit, bool &sync) override {
        uint8_t value = drv.getRegister(&PINA) & 0x0F;
        data3bit = value & 0x07;
        sync = (value >> 3) & 1;
    }

    bool available() override { return true; }
    void waitForClock() override { drv.delay_ms(1); }
};

#endif
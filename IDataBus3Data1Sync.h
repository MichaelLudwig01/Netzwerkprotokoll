// IDataBus3Data1Sync.h
#pragma once
#include <cstdint>

class IDataBus3Data1Sync {
public:
    virtual ~IDataBus3Data1Sync() = default;

    virtual void begin() = 0;

    // 3 Datenbits + 1 Synchronisationsbit
    virtual void sendSymbol(uint8_t data3bit, bool sync) = 0;
    virtual void receiveSymbol(uint8_t &data3bit, bool &sync) = 0;

    virtual bool available() = 0;
    virtual void waitForClock() = 0;
};
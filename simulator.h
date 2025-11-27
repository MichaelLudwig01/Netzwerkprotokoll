//
// Created by Michael Ludwig on 27.11.25.
//

#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>

class NibbleBusSimulator {
public:
    enum class Mode { SendLowReceiveHigh, SendHighReceiveLow };

    NibbleBusSimulator(std::atomic<uint8_t>& cable, Mode mode);

    void sende(uint8_t nibble);
    uint8_t empfange() const;

private:
    std::atomic<uint8_t>& cable_;
    Mode mode_;
};

std::pair<NibbleBusSimulator, NibbleBusSimulator> createSimulators(std::atomic<uint8_t>& cable);
std::thread startMonitor(std::atomic<uint8_t>& cable, std::mutex& consoleMutex);

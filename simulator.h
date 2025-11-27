#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>
#include <utility>
#include <queue>
#include <string>
#include <vector>

class MonitorAppender {
public:
    void push(std::string message);
    std::vector<std::string> drain();

private:
    std::mutex mutex_;
    std::queue<std::string> queue_;
};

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

std::thread startMonitor(std::atomic<uint8_t>& cable,
                         std::mutex& consoleMutex,
                         MonitorAppender& appender);

std::pair<NibbleBusSimulator, NibbleBusSimulator> createSimulators(std::atomic<uint8_t>& cable);
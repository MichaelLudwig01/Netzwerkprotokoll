// C++
#include "simulator.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <thread>

int main() {
    std::atomic<uint8_t> sharedCable{0x00};
    std::mutex consoleMutex;
    MonitorAppender monitorAppender;

    auto simulators = createSimulators(sharedCable);
    auto& instanzA = simulators.first;
    auto& instanzB = simulators.second;

    auto monitorThread = startMonitor(sharedCable, consoleMutex, monitorAppender);

    auto senderThread = std::thread([&] {
        uint8_t valueA = 0;
        uint8_t valueB = 0x0F;
        bool upDirection = true;
        bool downDirection = true;

        while (true) {
            instanzA.sende(valueA);
            instanzB.sende(valueB);
            monitorAppender.push("A=" + std::to_string(valueA) +
                                 ", B=" + std::to_string(valueB));

            if (instanzA.empfange() == 0x00) {
                monitorAppender.push("Instanz A received 0x00, terminating.");
            }

            if (instanzB.empfange() == 0x00) {
                monitorAppender.push("Instanz B received 0x00, terminating.");
            }

            if (upDirection) {
                if (valueA >= 0x0F) { valueA--; upDirection = false; }
                else { valueA++; }
            } else {
                if (valueA == 0) { valueA++; upDirection = true; }
                else { valueA--; }
            }

            if (downDirection) {
                if (valueB == 0) { valueB++; downDirection = false; }
                else { valueB--; }
            } else {
                if (valueB >= 0x0F) { valueB--; downDirection = true; }
                else { valueB++; }
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    });

    senderThread.join();
    monitorThread.join();
    return 0;
}

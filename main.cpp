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

    auto simulators = createSimulators(sharedCable);
    auto& instanzA = simulators.first;
    auto& instanzB = simulators.second;

    auto monitorThread = startMonitor(sharedCable, consoleMutex);

    auto senderThread = std::thread([&instanzA, &instanzB] {
        uint8_t valueA = 0;
        uint8_t valueB = 0x0F;
        bool upDirection = true;
        bool downDirection = true;

        while (true) {
            instanzA.sende(valueA);
            instanzB.sende(valueB);

            if (upDirection) {
                if (valueA >= 0x0F) {
                    valueA--;
                    upDirection = false;
                } else {
                    valueA++;
                }
            } else {
                if (valueA == 0) {
                    valueA++;
                    upDirection = true;
                } else {
                    valueA--;
                }
            }

            if (downDirection) {
                if (valueB == 0) {
                    valueB++;
                    downDirection = false;
                } else {
                    valueB--;
                }
            } else {
                if (valueB >= 0x0F) {
                    valueB--;
                    downDirection = true;
                } else {
                    valueB++;
                }
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    });

    senderThread.join();
    monitorThread.join();
    return 0;
}

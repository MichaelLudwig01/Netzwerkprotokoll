// C++
#include "simulator.h"
#include <iostream>
#include <iomanip>
#include <chrono>

NibbleBusSimulator::NibbleBusSimulator(std::atomic<uint8_t>& cable, Mode mode)
    : cable_(cable), mode_(mode) {}

void NibbleBusSimulator::sende(uint8_t nibble) {
    nibble &= 0x0F;
    uint8_t expected = cable_.load(std::memory_order_relaxed);
    uint8_t desired;
    do {
        expected = cable_.load(std::memory_order_relaxed);
        if (mode_ == Mode::SendLowReceiveHigh) {
            desired = static_cast<uint8_t>((expected & 0xF0) | nibble);
        } else {
            desired = static_cast<uint8_t>((expected & 0x0F) | (nibble << 4));
        }
    } while (!cable_.compare_exchange_weak(
        expected, desired,
        std::memory_order_release,
        std::memory_order_relaxed));
}

uint8_t NibbleBusSimulator::empfange() const {
    uint8_t snapshot = cable_.load(std::memory_order_acquire);
    if (mode_ == Mode::SendLowReceiveHigh) {
        return static_cast<uint8_t>((snapshot >> 4) & 0x0F);
    }
    return static_cast<uint8_t>(snapshot & 0x0F);
}

std::pair<NibbleBusSimulator, NibbleBusSimulator> createSimulators(std::atomic<uint8_t>& cable) {
    return {
        NibbleBusSimulator(cable, NibbleBusSimulator::Mode::SendLowReceiveHigh),
        NibbleBusSimulator(cable, NibbleBusSimulator::Mode::SendHighReceiveLow)
    };
}

std::thread startMonitor(std::atomic<uint8_t>& cable, std::mutex& consoleMutex) {
    return std::thread([&cable, &consoleMutex] {
        while (true) {
            const uint8_t snapshot = cable.load(std::memory_order_acquire);
            const int instanzAValue = snapshot & 0x0F;
            const int instanzBValue = (snapshot >> 4) & 0x0F;

            auto fmtNibble = [](int value) {
                std::ostringstream oss;
                oss << "bin: " << std::bitset<4>(value)
                    << " | hex: 0x" << std::hex << value
                    << " | dez: " << std::dec << value;
                return oss.str();
            };

            {
                std::lock_guard<std::mutex> lock(consoleMutex);
                std::cout << std::left << std::setw(35) << ("Instanz A (" + fmtNibble(instanzAValue) + ")")
                          << "    |" << std::left << std::setw(35) << ("|    Instanz B (" + fmtNibble(instanzBValue) + ")")
                          << "    ||    Roh bin: " << std::bitset<8>(snapshot)
                          << " | hex: 0x" << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(snapshot)
                          << " | dez: " << std::dec << std::setfill(' ') << std::setw(3) << static_cast<int>(snapshot)
                          << '\n';
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
}

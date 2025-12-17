// input_handler.h
#ifndef INPUT_HANDLER_H
#define INPUT_HANDLER_H

#include <thread>
#include <atomic>
#include <string>
#include <iostream>
#include "message_layer.h"

class InputHandler {
public:
    InputHandler(MessageLayer& msgLayer);
    ~InputHandler();

    void start();
    void stop();

private:
    MessageLayer& m_msgLayer;
    std::thread m_inputThread;
    std::atomic<bool> m_running;

    void inputLoop();
};

#endif
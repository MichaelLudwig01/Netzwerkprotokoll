// input_handler.h
#ifndef INPUT_HANDLER_H
#define INPUT_HANDLER_H

#include <thread>
#include <atomic>
#include <string>
#include <iostream>
#include <optional>
#include "message_layer.h"

class InputHandler {
public:
    InputHandler(MessageLayer& msgLayer, Monitor& monitor, std::optional<std::string> pipeUploadFilename = std::nullopt);
    ~InputHandler();

    void start();
    void stop();

private:
    MessageLayer& m_msgLayer;
    Monitor& m_monitor; 
    std::thread m_inputThread;
    std::atomic<bool> m_running;
    std::optional<std::string> m_pipeUploadFilename;

    void inputLoop();
    void processLine(const std::string& line);  // Verarbeitet eine einzelne Eingabezeile
    void handlePipedBinaryUpload(const std::vector<char>& data, const std::string& targetName);
    bool isBinaryData(const std::vector<char>& data) const;
};

#endif
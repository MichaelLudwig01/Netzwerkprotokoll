#include <iostream>
#include <csignal>
#include <thread>
#include <atomic>
#include <b15f/b15f.h>
#include <optional>

#include "connection_handler.h"
#include "monitor.h"
#include "transfer_layer.h"
#include "message_layer.h"
#include "input_handler.h"

using namespace std;
namespace fs = std::filesystem;

ConnectionHandler* globalConn = nullptr;
InputHandler* globalInput = nullptr;
std::atomic<bool> keepRunning(true);

#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;

void deleteAusgabeOrdnerFiles() {
    const fs::path dir = "./AusgabeOrdner";

    try {
        if (fs::exists(dir) && fs::is_directory(dir)) {
            for (const auto& entry : fs::directory_iterator(dir)) {
                fs::remove_all(entry.path()); // löscht Dateien & Unterordner
            }
        }
    } catch (const fs::filesystem_error& e) {
        std::cerr << "Fehler beim Löschen von AusgabeOrdner: "
                  << e.what() << std::endl;
    }
}


void signalHandler(int signum) {
    keepRunning = false;
    if (globalConn) {
        globalConn->stop();
        globalConn->safeHardwareReset();
    }
    deleteAusgabeOrdnerFiles();
    exit(signum);
}

int main(int argc, char* argv[]) {
    
    system("clear");

    signal(SIGINT, signalHandler);

    std::optional<std::string> stdinUploadName;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if ((arg == "--stdin-file" || arg == "--pipe-file") && i + 1 < argc) {
            stdinUploadName = argv[++i];
        } else {
            std::cerr << "Unbekannter Parameter: " << arg << "\n";
            std::cerr << "Verwendung: --stdin-file <dateiname>" << std::endl;
            return 1;
        }
    }

    if (!fs::exists("InputOrdner")) {
        fs::create_directory("InputOrdner");
        cout << "[System] 'InputOrdner' erstellt. Bitte Dateien hier ablegen." << endl;
    }
    if (!fs::exists("AusgabeOrdner")) {
        fs::create_directory("AusgabeOrdner");
        cout << "[System] 'AusgabeOrdner' erstellt." << endl;
    }
    
    // Hardware Setup
    B15F& drv = B15F::getInstance();
    PinConfig cfg;
    SystemConfig sysCfg;
    sysCfg.workLoopCyclePauseMs = 0;

    Monitor monitor;
    monitor.printHeader();
    if (stdinUploadName) {
        monitor.logMessage("[Config] Pipe-Upload mit Dateiname: " + *stdinUploadName);
    }
    
    ConnectionHandler conn(cfg, drv, sysCfg, monitor);
    TransferLayer transfer(conn);
    MessageLayer messenger(transfer, monitor);
    conn.setLinkResetCallback([&transfer, &messenger](){
        transfer.resetRxState();
        messenger.onLinkReset();
    });
    InputHandler inputHandler(messenger, monitor, stdinUploadName);

    globalConn = &conn;
    globalInput = &inputHandler;

    monitor.logMessage("=== FULL DUPLEX SYSTEM START ===");

    if (conn.connect()) {
        monitor.logMessage("[Info] Verbunden.");
        
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        
        conn.start();
        inputHandler.start();
        
    } else {
        return -1;
    }

    // Main Loop
    while(keepRunning) {
        string incomingMsg;
        if (messenger.update(incomingMsg)) {
        }
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }

    return 0;
}
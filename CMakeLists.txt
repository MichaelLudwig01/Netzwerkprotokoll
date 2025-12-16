cmake_minimum_required(VERSION 3.10)
project(B15F_Projekt)

set(CMAKE_CXX_STANDARD 17)

# Hier suchen wir die B15F Bibliothek, falls sie im System installiert ist
find_library(B15F_LIB b15f)

# Deine Quelldateien (inklusive der neuen TransferLayer)
set(SOURCE_FILES
        main.cpp
        connection_handler.cpp
        connection_handler.h
        monitor.cpp
        monitor.h
        transfer_layer.cpp
        transfer_layer.h
)

add_executable(B15F_Projekt ${SOURCE_FILES})

# Verlinken der B15F Bibliothek
if(B15F_LIB)
    target_link_libraries(B15F_Projekt ${B15F_LIB})
    target_link_libraries(B15F_Projekt pthread) # Oft nötig für Threads
else()
    message(WARNING "B15F Library nicht gefunden! Code-Completion für b15f/b15f.h wird fehlen.")
endif()
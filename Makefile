# Name: Makefile
# Project: B15F (board15 Famulus Edition)

# Environment
COMPILER_PATH = g++

# Options
CFLAGS   = -std=c++17 -O3 -Wall -Wextra
LDFLAGS  = -lb15fdrv

# --- NEU: Verzeichnis für Output ---
OUT_DIR = OUT

# Liste der Objekt-Dateien (ohne Pfad)
_OBJECTS = main.o connection_handler.o monitor.o transfer_layer.o message_layer.o input_handler.o

# Hier fügen wir den Pfad "OUT/" vor jede .o Datei
OBJECTS = $(patsubst %,$(OUT_DIR)/%,$(_OBJECTS))

# Der Name der fertigen Datei (jetzt auch im OUT Ordner)
TARGET = $(OUT_DIR)/main.elf

COMPILE = $(COMPILER_PATH) $(CFLAGS)

# Standard-Ziel
main: $(OUT_DIR) $(TARGET)
	@echo "Erfolgreich kompiliert: $(TARGET)"

# Regel: Erstelle den Ordner, falls er nicht existiert
$(OUT_DIR):
	mkdir -p $(OUT_DIR)

# Regel: Linken der .o Dateien zur .elf Datei
$(TARGET): $(OBJECTS)
	$(COMPILE) $(OBJECTS) -o $(TARGET) $(LDFLAGS)

# Regel: Kompilieren von .cpp zu .o (im OUT Ordner)
# $@ ist das Ziel (OUT/main.o), $< ist die Quelle (main.cpp)
$(OUT_DIR)/%.o: %.cpp
	$(COMPILE) -c $< -o $@

help:
	@echo "make main .... kompiliert alles in den Ordner $(OUT_DIR)"
	@echo "make clean ... löscht den Ordner $(OUT_DIR)"

clean:
	@echo "Lösche Output-Verzeichnis..."
	rm -rf $(OUT_DIR) *.bin gnuplotscript.gp
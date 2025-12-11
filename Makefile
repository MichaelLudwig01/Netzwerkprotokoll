# Name: Makefile
# Project: B15F (board15 Famulus Edition)
# Author: Tristan Krause
# Creation Date: 2019-05-15

# Environment
COMPILER_PATH = g++

# Options
CFLAGS   = -std=c++17 -O3 -Wall -Wextra
LDFLAGS  = -lb15fdrv
OBJECTS  = main.o connection_handler.o
OUT      ?= main.elf   # Standardwert, falls kein OUT beim Aufruf gesetzt wird

COMPILE = $(COMPILER_PATH) $(CFLAGS)

main: $(OBJECTS)
	$(COMPILE) $(OBJECTS) -o $(OUT) $(LDFLAGS)
	@echo "Compiled executable: $(OUT)"

help:
	@echo "This Makefile has the following targets:"
	@echo "make main .... to compile (optionally specify OUT=filename)"
	@echo "make clean ... to delete objects and executables"

clean:
	@echo "Cleaning..."
	rm -f $(OBJECTS) $(OUT) *.bin gnuplotscript.gp

.cpp.o:
	$(COMPILE) -c $< -o $@
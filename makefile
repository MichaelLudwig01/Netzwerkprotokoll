# Makefile
CXX = g++
CXXFLAGS = -std=c++17 -O3 -Wall -pthread
TARGET = simulator_app

SRCS := $(wildcard *.cpp)
OBJS := $(SRCS:.cpp=.o)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS)
	@echo "🔗 Linke $^ zu $@..."
	$(CXX) $(CXXFLAGS) $(OBJS) -o $(TARGET)

%.o: %.cpp
	@echo "⚙️ Kompiliere $<..."
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	@echo "🗑️ Entferne Objekt- und Zieldateien..."
	rm -f $(TARGET) $(OBJS)

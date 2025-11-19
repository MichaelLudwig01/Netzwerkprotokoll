CXX = g++
CXXFLAGS = -std=c++17 -O3 -I.

SRCS = main.cpp

TARGET_ARDUINO = main_arduino
TARGET_B15 = main_b15

LIB_B15 = -lb15fdrv

all: $(TARGET_ARDUINO) $(TARGET_B15)

# Arduino-Version
$(TARGET_ARDUINO): $(SRCS)
	$(CXX) $(CXXFLAGS) -DUSE_ARDUINO -o $(TARGET_ARDUINO) $(SRCS)

# B15-Version
$(TARGET_B15): $(SRCS)
	$(CXX) $(CXXFLAGS) -o $(TARGET_B15) $(SRCS) $(LIB_B15)

clean:
	rm -f $(TARGET_ARDUINO) $(TARGET_B15)
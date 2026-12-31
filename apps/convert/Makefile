# Tidal songs -> Tracker Cycles projects (README.md).
#   make            build/tidal2tracker
#   make test       made-up songs and samples, converted and read back
#   make clean
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -Wno-format-truncation
TIDAL    := ../../tidal
BUILD    := build
OBJ      := $(BUILD)/main.o $(BUILD)/song.o $(BUILD)/audio.o $(BUILD)/pti.o
LIB      := $(TIDAL)/build/libtidal.a

.PHONY: all test clean tidal-lib
all: $(BUILD)/tidal2tracker

tidal-lib:
	$(MAKE) -s -C $(TIDAL) build/libtidal.a
$(LIB): tidal-lib

$(BUILD)/tidal2tracker: $(OBJ) $(LIB)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJ) $(LIB)

$(BUILD)/pti.o: ../desktop/pti.cpp
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(TIDAL)/core -MMD -MP -c -o $@ $<

$(BUILD)/%.o: %.cpp
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(TIDAL)/core -MMD -MP -c -o $@ $<

$(BUILD)/ptidump: tests/ptidump.cpp ../desktop/pti.cpp ../desktop/pti.h $(LIB)
	$(CXX) $(CXXFLAGS) -I$(TIDAL)/core -o $@ tests/ptidump.cpp ../desktop/pti.cpp $(LIB)

test: $(BUILD)/tidal2tracker $(BUILD)/ptidump
	python3 -I tests/convert.py $(BUILD)/tidal2tracker $(BUILD)/ptidump

clean:
	rm -rf $(BUILD)

-include $(wildcard $(BUILD)/*.d)

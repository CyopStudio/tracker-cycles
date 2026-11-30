# tracker-polix engine: host build.
#   make test   layering check, then build and run the unit tests (host g++)
#   make arm    cross-compile the engine for the MK66 at -Os and print its size (flash budget)
#   make clean
# The firmware build (core/makefile) compiles engine/, io/ and host/; tests/ is host-only.

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra -Werror
BUILD    := build

ENGINE_SRC := $(wildcard engine/*.cpp) $(wildcard io/*.cpp) $(wildcard edit/*.cpp) $(wildcard store/*.cpp)
TEST_SRC   := $(wildcard tests/*.cpp)

TOOLCHAIN ?= /home/cyop/toolchains/gcc-arm-none-eabi-10.3-2021.10/bin/arm-none-eabi-
ARM_FLAGS := -std=gnu++17 -Os -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 \
             -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -Wall -Wextra -Werror

.PHONY: test arm clean check

$(BUILD)/test_engine: $(ENGINE_SRC) $(TEST_SRC) $(wildcard engine/*.h) $(wildcard io/*.h) $(wildcard edit/*.h) $(wildcard store/*.h) $(wildcard tests/*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(ENGINE_SRC) $(TEST_SRC) -o $@

test: $(BUILD)/test_engine check
	./$(BUILD)/test_engine

# Removability rule (plan §5.3.1): only host/SequencerTransport.cpp may include mtSequencer.h,
# and engine/ and io/ include no tracker headers at all.
check:
	@./tests/check_layering.sh

arm:
	@mkdir -p $(BUILD)/arm
	@for f in $(ENGINE_SRC); do \
		$(TOOLCHAIN)g++ $(ARM_FLAGS) -c $$f -o $(BUILD)/arm/$$(basename $$f .cpp).o || exit 1; \
	done
	@$(TOOLCHAIN)size -t $(BUILD)/arm/*.o

clean:
	rm -rf $(BUILD)

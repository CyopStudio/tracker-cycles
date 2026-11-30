# tracker-polix engine: host build.
#   make test   build and run the unit tests (host g++)
#   make arm    cross-compile the engine for the MK66 at -Os and print its size (flash budget)
#   make clean
# The firmware build (core/makefile) does not compile this folder yet.

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra -Werror
BUILD    := build

ENGINE_SRC := $(wildcard engine/*.cpp)
TEST_SRC   := $(wildcard tests/*.cpp)

TOOLCHAIN ?= /home/cyop/toolchains/gcc-arm-none-eabi-10.3-2021.10/bin/arm-none-eabi-
ARM_FLAGS := -std=gnu++17 -Os -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 \
             -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -Wall -Wextra -Werror

.PHONY: test arm clean

$(BUILD)/test_engine: $(ENGINE_SRC) $(TEST_SRC) $(wildcard engine/*.h)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(ENGINE_SRC) $(TEST_SRC) -o $@

test: $(BUILD)/test_engine
	./$(BUILD)/test_engine

arm:
	@mkdir -p $(BUILD)/arm
	@for f in $(ENGINE_SRC); do \
		$(TOOLCHAIN)g++ $(ARM_FLAGS) -c $$f -o $(BUILD)/arm/$$(basename $$f .cpp).o || exit 1; \
	done
	@$(TOOLCHAIN)size -t $(BUILD)/arm/*.o

clean:
	rm -rf $(BUILD)

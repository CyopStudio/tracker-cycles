# Variables to provide (example values):
# TOOLCHAIN=/usr/local/bin/arm-none-eabi-
# PLATFORM=MK66 (MK66 and IMX are valid values)
# DEBUG=1 (any value turns on)

# Target configuration
TARGET		:= libTracker.a

# Build environment setup
.DEFAULT_GOAL := build

BUILD_DIR   := build-$(PLATFORM)-$(PRODUCT)
OBJ_DIR 	:= $(BUILD_DIR)/obj/
RM 			:= rm -rf

CPP_SRCS 	+= $(shell find ./source/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./libs/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./interface/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./effector/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./FileManager/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./Exporter/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./AudioEngine/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./synth/ -name *.cpp)
CPP_SRCS 	+= $(shell find ./tidal/ -name *.cpp)
C_SRCS 	 	+= $(shell find ./libs/ -name *.c)

_CPP_OBJS	= $(patsubst ./%.cpp, %.o, $(CPP_SRCS))
_C_OBJS		= $(patsubst ./%.c, %.o, $(C_SRCS))

OBJS		+= $(addprefix $(OBJ_DIR)/, $(_CPP_OBJS))
OBJS		+= $(addprefix $(OBJ_DIR)/, $(_C_OBJS))

OBJS_SORTED := $(sort $(OBJS))
OBJ_DIRS	:= $(dir $(OBJS_SORTED))
DEPS		:= $(OBJS_SORTED:.o=.d)

INCLUDES=-I./include -I./config -I./source -I./synth -I./libs -I./libs/Audio -I./libs/ElapsedMillis -I./libs/SerialFlash -I./libs/SPI -I./libs/Audio/utility -I./libs/FT812 -I./libs/fonts -I./libs/NewDisplay -I./interface -I./effector -I./FileManager -I./Exporter -I./AudioEngine -I./libs/Audio/Polyverb -I./AudioEngine/ConstantValues -I./AudioEngine/MasterEnhancer -I${POLYUTIL_DIR}/include -I${POLYUTIL_DIR}/3rdparty -I${POLYSYNTH_DIR}/include  
COMPILER_OPTIONS=-MMD -MP -fno-common -g -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -fstack-usage -specs=nano.specs -Wall -Wextra -c -ffunction-sections -fdata-sections -ffreestanding -fno-builtin 
ifdef DEBUG
COMPILER_OPTIONS+=-Og -DDEBUG
else
COMPILER_OPTIONS+=-O2 -DNDEBUG
endif

CPP_OPTIONS=-std=gnu++20 -felide-constructors -includecstdint -fno-rtti -fno-exceptions 
CC_OPTIONS=

DEFINES+=-DAUDIO_PERFORMANCE_INFO_ENABLED -DMEMORY_USAGE_INFO_ENABLED -DAUDIO_NULL_IS_SILENCE=1 -D__NEWLIB__ -DKINETISK -D__MK66FX1M0__ -DF_CPU=180000000 -DUSB_MIDI -DTEENSYDUINO=142 -DARDUINO=10805 -DLAYOUT_US_ENGLISH -DCPU_MK66FX1M0VMD18
POLYUTIL_DIR ?= ../util
POLYSYNTH_DIR ?= ../synth
-include ../version.mk
DEFINES += $(FW_VERSION_DEFINES) $(CUSTOM_DEFINES)

ifeq ($(PLATFORM), MK66)
COMPILER_OPTIONS+=-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 
# Tracker Cycles: the device Tidal editor is the normal firmware (plan 4d);
# the tick / bench test images own the Tidal runtime themselves
ifeq ($(filter -DTIDAL_TICK -DTIDAL_BENCH -DTIDAL_EDITOR_BENCH,$(CUSTOM_DEFINES)),)
# TC_EVENT_SRC: events carry their source steps (the editor's highlighting).
# It changes tc::Event's size, so it is set here for every file, never in a header.
DEFINES += -DTIDAL_EDITOR -DTC_EVENT_SRC=1
endif
else ifeq ($(PLATFORM), IMX)
COMPILER_OPTIONS+=-mcpu=cortex-m7 -mfpu=fpv5-sp-d16 -mfp16-format=ieee
DEFINES+=-DPLATFORM_IMX -DFEATURE_SYNTH
else 
$(error Invalid PLATFORM value $(PLATFORM))
endif

ifeq ($(PRODUCT), MINI)
DEFINES+=-DTRACKER_MINI
# Tracker Cycles on the Tracker Mini (feature/mini): the same editor firmware
ifeq ($(filter -DTIDAL_TICK -DTIDAL_BENCH -DTIDAL_EDITOR_BENCH,$(CUSTOM_DEFINES)),)
DEFINES += -DTIDAL_EDITOR -DTC_EVENT_SRC=1
endif
else ifeq ($(PRODUCT), ORIGINAL)
else ifeq ($(PRODUCT), PLUS)
else 
$(error Invalid PRODUCT value $(PRODUCT))
endif




# Build rules

# Tracker Cycles, Original Tracker: flash is the tightest budget, so the stock
# screens that only do work on a key press are built for size (the code view
# and everything on the audio path stay at -O2; so does what draws the waveforms,
# interface/core/graphicProcessing.cpp).
SIZE_OPT_DIRS = interface/fileBrowser interface/fileManager interface/infoViewer interface/projectEditor \
	interface/configEditor interface/masterParams interface/instrumentEditor \
	interface/sampleImporter
# Single files of the same kind: popups, the factory test, SD card housekeeping
# (they wait for the card, not the CPU), and Tidal's glue around the engine.
SIZE_OPT_OBJS = $(addprefix $(OBJ_DIR)/,interface/core/interfacePopups.o interface/core/interfaceMisc.o interface/core/interface.o AudioEngine/AudioVoice.o \
	source/mtTest.o source/SdPaths.o source/FileBrowser.o source/mtConfig.o source/Themes.o source/SdTextFile.o source/mtKeyboardManager.o \
	FileManager/fileManager.o FileManager/fileManagerProject.o FileManager/fileManagerInstrument.o FileManager/ProjectOpen.o \
	FileManager/ProjectSave.o FileManager/WorkspaceProjectLoad.o FileManager/WorkspaceProjectSave.o FileManager/SampleExport.o FileManager/InstrumentDelete.o FileManager/instrumentFileValidation.o FileManager/fileManagerWorkspace.o \
	FileManager/mtFileManagerOldVersionRecovery.o FileManager/PatternsMetadata.o FileManager/fileManagerSamples.o FileManager/fileManagerBrowse.o FileManager/fileTransfer.o FileManager/SampleImport.o FileManager/BeatSliceImport.o FileManager/InstrumentCopy.o \
	interface/samplePlayback/gSamplePlay.o interface/sampleEditor/gSampleEdit.o \
	interface/samplePlayback/fSamplePlay.o interface/sampleEditor/fSampleEdit.o tidal/tc_parse.o \
	tidal/tidal_player.o tidal/tidal_editor.o tidal/tidal_midi.o tidal/tc_clock_follow.o source/mtMidi.o \
	tidal/tidal_banks.o tidal/tc_midi_ident.o tidal/tc_split.o tidal/tc_sample_pool.o tidal/tc_encoders.o FileManager/FileOpsWorker.o \
	$(addprefix libs/NewDisplay/,bar.o battery.o bgLabel.o boxMenu.o edit.o frame.o horizontalBar.o img.o imgGrid.o keyboard.o label.o list.o multiLabel.o newList.o notePopout.o notesKeyboard.o paramValueList.o points.o simpleBox.o simpleTextControl.o startScreen.o textBox.o textPopup.o))
ifneq ($(PLATFORM),IMX)
ifndef DEBUG
$(foreach d,$(SIZE_OPT_DIRS),$(OBJ_DIR)/$(d)/%.o) $(OBJ_DIR)/source/ThemeManager.o \
	$(SIZE_OPT_OBJS): COMPILER_OPTIONS += -Os
endif
endif

$(OBJ_DIR)/%.o: %.cpp
	$(TOOLCHAIN)c++ $(DEFINES) $(INCLUDES) $(CPP_OPTIONS) $(COMPILER_OPTIONS) -o "$@" "$<"

$(OBJ_DIR)/%.o: %.c
	$(TOOLCHAIN)gcc $(DEFINES) $(INCLUDES) $(CC_OPTIONS) $(COMPILER_OPTIONS) -o "$@" "$<"

$(TARGET): $(OBJS)
	@rm -f "$(BUILD_DIR)/$(TARGET)"
	$(TOOLCHAIN)ar -r "$(BUILD_DIR)/$(TARGET)" $(OBJS_SORTED)
	$(MAKE) --no-print-directory post-build
	
# Main rules

build:
	$(MAKE) --no-print-directory pre-build
	$(MAKE) --no-print-directory main-build

main-build: $(TARGET)

pre-build:
	$(foreach dir,$(sort $(OBJ_DIRS)),mkdir -p $(dir);)
post-build: 

clean:
	-$(RM) $(BUILD_DIR)
	
-include $(DEPS)

.PHONY: build

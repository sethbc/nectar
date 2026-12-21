# Nectar: 8-voice MPE polysynth for the Daisy Seed3 Desktop DevKit
TARGET = nectar

# DEBUG = 1 / OPT = -Og for debugging, DEBUG = 0 / OPT = -O3 for performance
DEBUG = 0
OPT = -O3

# Run from SRAM via the Daisy bootloader
APP_TYPE = BOOT_SRAM

CPP_SOURCES = src/main.cpp

LIBDAISY_DIR = lib/libDaisy
DAISYSP_DIR = lib/DaisySP

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core

# Bootloader variant that takes DFU over the DevKit's external USB-C port,
# which is also the port that powers the kit.
BOOT_BIN = $(SYSTEM_FILES_DIR)/dsy_bootloader_v6_4-extdfu-2000ms.bin

include $(SYSTEM_FILES_DIR)/Makefile

# Build the two libraries if they have not been built yet
.PHONY: libs
libs:
	$(MAKE) -C $(LIBDAISY_DIR)
	$(MAKE) -C $(DAISYSP_DIR)

# Host unit tests for the hardware-independent code
HOST_CXX ?= g++
.PHONY: test
HOST_TESTS = note_engine_test dsp_test
test:
	mkdir -p build/test
	set -e; for t in $(HOST_TESTS); do \
		$(HOST_CXX) -std=c++17 -Wall -Wextra -Werror -o build/test/$$t tests/$$t.cpp; \
		./build/test/$$t; \
	done

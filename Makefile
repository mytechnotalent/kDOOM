# =============================================================
# FILE: Makefile
#
# DESCRIPTION:
# Build kDOOM, a minimal Doom-format WAD engine, with GCC and raylib.
#
# BRIEF:
# Compiles every source file in src/ into one executable that plays
# Doom-format WADs, with the game icon from res/ embedded on Windows.
#
# AUTHOR: Kevin Thomas
# CREATION DATE: December 16, 2026
# UPDATE DATE: December 16, 2026
# =============================================================

# Compiler and flags
CC := gcc
CFLAGS := -std=c11 -O2 -Wall -Wextra -Wpedantic -D_USE_MATH_DEFINES

# raylib location (Windows uses the MinGW release in vendor/)
RAYLIB ?= vendor/raylib-5.5_win64_mingw-w64

# Sources and header dependencies
SRC := $(wildcard src/*.c)
HEADERS := $(wildcard src/*.h)

# Default WAD and map for the run target
IWAD ?= wad/doom1.wad
MAP ?= 1 1

# Executable, link flags and shell commands per platform
# (Windows recipes run in cmd.exe so make works from PowerShell, cmd and Git Bash)
ifeq ($(OS),Windows_NT)
  SHELL := cmd.exe
  # Make the MSYS2/MinGW toolchain discoverable when it is installed but not
  # on the user's PATH (common on Windows). Harmless if the dirs do not exist.
  export PATH := C:/msys64/mingw64/bin;C:/msys64/ucrt64/bin;$(PATH)
  BIN := kdoom.exe
  INCLUDES := -I$(RAYLIB)/include
  LDFLAGS := -L$(RAYLIB)/lib -lraylib -lopengl32 -lgdi32 -lwinmm
  RES := kdoom.res
  RUN := $(BIN)
  CLEAN := (if exist $(BIN) del /Q $(BIN)) & (if exist $(RES) del /Q $(RES))
else
  BIN := kdoom
  INCLUDES := $(shell pkg-config --cflags raylib 2>/dev/null) -pthread
  LDFLAGS := $(shell pkg-config --libs raylib 2>/dev/null || echo -lraylib) -pthread -lm
  RES :=
  RUN := ./$(BIN)
  CLEAN := rm -f $(BIN)
endif

# Phony targets
.PHONY: all clean run

# Default target
all: $(BIN)

# Executable rule
$(BIN): $(SRC) $(HEADERS) $(RES)
	$(CC) $(CFLAGS) $(INCLUDES) $(SRC) $(RES) -o $(BIN) $(LDFLAGS)

# Icon resource rule (Windows)
kdoom.res: res/kdoom.rc res/kdoom.ico
	windres res/kdoom.rc -O coff -o kdoom.res

# Run target
run: $(BIN)
	$(RUN) -iwad $(IWAD) -warp $(MAP)

# Clean target
clean:
	$(CLEAN)

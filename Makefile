
# ============================================================
# Mini Electronic Trading Exchange
# Build system
# ============================================================

# Compiler
CXX := g++

# Project directories
SRC_DIR := src
INCLUDE_DIR := include
BUILD_ROOT := build
TEST_DIR := tests/unit

# Application
APP_NAME := exchange

# Build configuration: debug (default) or release
BUILD ?= debug

BUILD_DIR := $(BUILD_ROOT)/$(BUILD)
TARGET := $(BUILD_DIR)/$(APP_NAME)

# ============================================================
# Source and Object Files
# ============================================================

# Production source files
SOURCES := $(wildcard $(SRC_DIR)/*.cpp)

# Application object files
OBJECTS := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD_DIR)/%.o,$(SOURCES))
DEPENDS := $(OBJECTS:.o=.d)

# ============================================================
# Compiler and Linker Flags
# ============================================================

CPPFLAGS := -I$(INCLUDE_DIR) -MMD -MP
COMMON_FLAGS := -std=c++20 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -pthread

# Configuration-specific flags
ifeq ($(BUILD),debug)
    CXXFLAGS := $(COMMON_FLAGS) -O0 -g3
else ifeq ($(BUILD),release)
    CXXFLAGS := $(COMMON_FLAGS) -O3 -DNDEBUG
else
    $(error Invalid BUILD configuration: $(BUILD). Use debug or release.)
endif

LDFLAGS := -pthread

# ============================================================
# Unit Test Configuration
# ============================================================

# Automatically discover unit test source files
TEST_SOURCES := $(wildcard $(TEST_DIR)/test_*.cpp)

# Derive test executable names
TEST_NAMES := $(patsubst test_%.cpp,%,$(notdir $(TEST_SOURCES)))
TEST_TARGETS := $(addprefix $(BUILD_DIR)/test_,$(TEST_NAMES))

# Production sources excluding application entry point
LIB_SOURCES := $(filter-out $(SRC_DIR)/main.cpp,$(SOURCES))

# ============================================================
# Targets
# ============================================================

.PHONY: all debug release run test clean help

# Default build
all: $(TARGET)

# Debug build
debug:
	$(MAKE) BUILD=debug all

# Release build
release:
	$(MAKE) BUILD=release all

# ============================================================
# Application Build
# ============================================================

# Link executable
$(TARGET): $(OBJECTS)
	@if [ -z "$(SOURCES)" ]; then \
		echo "Error: No C++ source files found in $(SRC_DIR)/"; \
		exit 1; \
	fi
	$(CXX) $(OBJECTS) $(LDFLAGS) -o $@
	@echo "Build successful: $@"

# Compile source files
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.cpp
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

# Include generated header dependencies
-include $(DEPENDS)

# Run application
run: $(TARGET)
	./$(TARGET)

# ============================================================
# Unit Tests
# ============================================================

# Build and execute all discovered unit tests
test: $(TEST_TARGETS)
	@set -e; \
	if [ -z "$(TEST_TARGETS)" ]; then \
		echo "No unit tests found in $(TEST_DIR)/"; \
		exit 1; \
	fi; \
	for test in $(TEST_TARGETS); do \
		echo ""; \
		echo "Running $$(basename $$test)..."; \
		./$$test; \
	done

# Build individual test executables
$(BUILD_DIR)/test_%: $(TEST_DIR)/test_%.cpp $(LIB_SOURCES)
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< \
		$(LIB_SOURCES) $(LDFLAGS) -o $@

# ============================================================
# Cleanup
# ============================================================

# Remove generated build artifacts
clean:
	rm -rf $(BUILD_ROOT)/debug $(BUILD_ROOT)/release

# ============================================================
# Help
# ============================================================

help:
	@echo "Mini Electronic Trading Exchange - Build System"
	@echo ""
	@echo "Targets:"
	@echo "  all           Build using selected configuration (default: debug)"
	@echo "  debug         Build debug executable"
	@echo "  release       Build optimized release executable"
	@echo "  run           Build and run the exchange"
	@echo "  test          Discover, build and run unit tests"
	@echo "  clean         Remove generated build artifacts"
	@echo "  help          Display this help message"
	@echo ""
	@echo "Examples:"
	@echo "  make"
	@echo "  make debug"
	@echo "  make release"
	@echo "  make BUILD=release"
	@echo "  make test"
	@echo "  make clean"
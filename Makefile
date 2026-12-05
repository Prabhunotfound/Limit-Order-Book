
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
TEST_DIRS := tests/unit tests/integration

# Application
APP_NAME := exchange

# Build configuration: debug (default) or release
BUILD ?= debug

BUILD_DIR := $(BUILD_ROOT)/$(BUILD)
TARGET := $(BUILD_DIR)/$(APP_NAME)

# ============================================================
# Source and Object Files
# ============================================================

# Recursively discover production source files
SOURCES := $(sort $(shell find $(SRC_DIR) -type f -name '*.cpp' 2>/dev/null))

# Application object files (preserve directory structure)
OBJECTS := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD_DIR)/%.o,$(SOURCES))
DEPENDS := $(OBJECTS:.o=.d)

# Production sources excluding application entry point
LIB_SOURCES := $(filter-out $(SRC_DIR)/main.cpp,$(SOURCES))

# ============================================================
# Compiler and Linker Flags
# ============================================================

CPPFLAGS := -I$(INCLUDE_DIR) \
            -I$(INCLUDE_DIR)/order-book \
            -I$(INCLUDE_DIR)/network \
            -I$(INCLUDE_DIR)/infrastructure \
            -MMD -MP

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
# Unit and Integration Test Configuration
# ============================================================

# Recursively discover test source files
TEST_SOURCES := $(sort $(shell find $(TEST_DIRS) -type f -name 'test_*.cpp' 2>/dev/null))

# Generate test executable paths while preserving directory structure
TEST_TARGETS := $(patsubst tests/%.cpp,$(BUILD_DIR)/test_%.out,$(TEST_SOURCES))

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
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

# Include generated header dependencies
-include $(DEPENDS)

# Run application
run: $(TARGET)
	./$(TARGET)

# ============================================================
# Unit and Integration Tests
# ============================================================

# Build and execute all discovered tests
test: $(TEST_TARGETS)
	@set -e; \
	if [ -z "$(TEST_TARGETS)" ]; then \
		echo "No test files found."; \
		exit 1; \
	fi; \
	for test in $(TEST_TARGETS); do \
		echo ""; \
		echo "Running $$(basename $$test)..."; \
		./$$test; \
	done

# Build individual test executables
$(BUILD_DIR)/test_%.out: tests/%.cpp $(LIB_SOURCES)
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< \
		$(LIB_SOURCES) $(LDFLAGS) -o $@

# ============================================================
# Cleanup
# ============================================================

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
	@echo "  test          Discover, build and run all tests"
	@echo "  clean         Remove generated build artifacts"
	@echo "  help          Display available targets"
	@echo ""
	@echo "Examples:"
	@echo "  make"
	@echo "  make debug"
	@echo "  make release"
	@echo "  make BUILD=release"
	@echo "  make test"
	@echo "  make clean"

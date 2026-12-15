# Compiler
CXX := g++

# Project directories
SRC_DIR := src
INCLUDE_DIR := include
BUILD_ROOT := build

# Applications
APP_NAME := exchange
CLIENT_NAME := trading_client

# Build configuration: debug (default) or release
BUILD ?= debug
BUILD_DIR := $(BUILD_ROOT)/$(BUILD)
TARGET := $(BUILD_DIR)/$(APP_NAME)
CLIENT_TARGET := $(BUILD_DIR)/$(CLIENT_NAME)
WORKLOAD_TARGET := $(BUILD_DIR)/workload_generator
WORKLOAD_SOURCE := benchmarks/workload_generator.cpp

# Source and Object Files

# Discover all production source files
SOURCES := $(sort $(shell find $(SRC_DIR) -type f -name '*.cpp' 2>/dev/null))

# Server sources: everything except client-specific sources
SERVER_SOURCES := $(filter-out $(SRC_DIR)/client/%,$(SOURCES))
SERVER_OBJECTS := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD_DIR)/%.o,$(SERVER_SOURCES))

# Client sources: client implementation and shared configuration
CLIENT_SOURCES := $(sort $(shell find $(SRC_DIR)/client -type f -name '*.cpp' 2>/dev/null) \
                   $(SRC_DIR)/infrastructure/config.cpp)
CLIENT_OBJECTS := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD_DIR)/%.o,$(CLIENT_SOURCES))

# Shared library sources: exclude both application entry points
LIB_SOURCES := $(filter-out $(SRC_DIR)/main.cpp $(SRC_DIR)/client/%,$(SOURCES))

# Generated header dependencies
DEPENDS := $(sort $(SERVER_OBJECTS:.o=.d) $(CLIENT_OBJECTS:.o=.d))

# Compiler and Linker Flags
CPPFLAGS := -I$(INCLUDE_DIR) \
            -I$(INCLUDE_DIR)/order-book \
            -I$(INCLUDE_DIR)/network \
            -I$(INCLUDE_DIR)/infrastructure \
            -MMD -MP

COMMON_FLAGS := -std=c++20 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -pthread

ifeq ($(BUILD),debug)
    CXXFLAGS := $(COMMON_FLAGS) -O0 -g3
else ifeq ($(BUILD),release)
    CXXFLAGS := $(COMMON_FLAGS) -O3 -DNDEBUG
else
    $(error Invalid BUILD configuration: $(BUILD). Use debug or release.)
endif

LDFLAGS := -pthread

# FTXUI libraries: used only by the trading client
CLIENT_LDFLAGS := -lftxui-component -lftxui-dom -lftxui-screen

# Unit and Integration Test Configuration
UNIT_TEST_SOURCES := $(sort $(shell find tests/unit -type f -name 'test_*.cpp' 2>/dev/null))
INTEGRATION_TEST_SOURCES := $(sort $(shell find tests/integration -type f -name 'test_*.cpp' 2>/dev/null))

UNIT_TEST_TARGETS := $(patsubst tests/%.cpp,$(BUILD_DIR)/test_%.out,$(UNIT_TEST_SOURCES))
INTEGRATION_TEST_TARGETS := $(patsubst tests/%.cpp,$(BUILD_DIR)/test_%.out,$(INTEGRATION_TEST_SOURCES))

ALL_TEST_TARGETS := $(UNIT_TEST_TARGETS) $(INTEGRATION_TEST_TARGETS)

# Targets
.PHONY: all debug release client workload run run-client test clean help

# Default: build exchange server
all: $(TARGET)

debug:
	$(MAKE) BUILD=debug all

release:
	$(MAKE) BUILD=release all

# Server Build
$(TARGET): $(SERVER_OBJECTS)
	@if [ -z "$(SERVER_SOURCES)" ]; then \
		echo "Error: No server source files found."; \
		exit 1; \
	fi
	$(CXX) $(SERVER_OBJECTS) $(LDFLAGS) -o $@
	@echo "Exchange server build successful: $@"

# Client Build
client: $(CLIENT_TARGET)
$(CLIENT_TARGET): $(CLIENT_OBJECTS)
	@if [ -z "$(CLIENT_SOURCES)" ]; then \
		echo "Error: No client source files found."; \
		exit 1; \
	fi
	$(CXX) $(CLIENT_OBJECTS) $(LDFLAGS) $(CLIENT_LDFLAGS) -o $@
	@echo "Trading client build successful: $@"

# Workload Generator Build
workload: $(WORKLOAD_TARGET)

$(WORKLOAD_TARGET): $(WORKLOAD_SOURCE)
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< $(LDFLAGS) -o $@
	@echo "Workload generator build successful: $@"

# Compilation
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

-include $(DEPENDS)

# Run Applications
run: $(TARGET)
	./$(TARGET)

run-client: $(CLIENT_TARGET)
	./$(CLIENT_TARGET)

# Tests
# Build all tests, execute only unit tests
test: $(ALL_TEST_TARGETS)
	@set -e; \
	if [ -z "$(UNIT_TEST_TARGETS)" ]; then \
		echo "No unit tests found."; \
		exit 1; \
	fi; \
	for test in $(UNIT_TEST_TARGETS); do \
		echo ""; \
		echo "Running $$(basename $$test)..."; \
		./$$test; \
	done

$(BUILD_DIR)/test_%.out: tests/%.cpp $(LIB_SOURCES)
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< \
		$(LIB_SOURCES) $(LDFLAGS) $(CLIENT_LDFLAGS) -o $@

# Cleanup
clean:
	rm -rf $(BUILD_ROOT)/debug $(BUILD_ROOT)/release

# Help
help:	
	@echo "Electronic Trading Exchange - Build System"
	@echo ""
	@echo "Targets:"
	@echo "  all           Build exchange server"
	@echo "  debug         Build debug server"
	@echo "  release       Build release server"
	@echo "  client        Build trading client"
	@echo "  run           Build and run exchange server"
	@echo "  run-client    Build and run trading client"
	@echo "  workload      Build TCP workload generator"
	@echo "  test          Build all tests and run unit tests only"
	@echo "  clean         Remove generated build artifacts"
	@echo "  help          Display available targets"
	@echo ""
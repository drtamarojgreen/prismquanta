CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -I.

ifeq ($(OS),Windows_NT)
    EXE := .exe
    MKDIR_P = @if not exist "$(subst /,\,$(1))" mkdir "$(subst /,\,$(1))"
    RM_RF = @if exist "$(subst /,\,$(1))" rmdir /S /Q "$(subst /,\,$(1))"
else
    EXE :=
    MKDIR_P = @mkdir -p "$(1)"
    RM_RF = @rm -rf "$(1)"
endif

BUILD_DIR := build
OBJ_DIR := $(BUILD_DIR)/obj

CORE_SRCS := Config.cpp pq_daemon_core.cpp
CORE_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(CORE_SRCS))

INTERFACE_BIN := $(BUILD_DIR)/prismquanta_interface$(EXE)
DAEMON_BIN := $(BUILD_DIR)/pq_daemon$(EXE)
TEST_BIN := $(BUILD_DIR)/interface_unit_tests$(EXE)

.PHONY: all test clean clean-artifacts

all: $(INTERFACE_BIN) $(DAEMON_BIN)

$(OBJ_DIR)/%.o: %.cpp
	$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(INTERFACE_BIN): $(OBJ_DIR)/prismquanta_interface.o $(CORE_OBJS)
	$(call MKDIR_P,$(BUILD_DIR))
	$(CXX) $(CXXFLAGS) $^ -o $@

$(DAEMON_BIN): $(OBJ_DIR)/pq_daemon.o $(CORE_OBJS)
	$(call MKDIR_P,$(BUILD_DIR))
	$(CXX) $(CXXFLAGS) $^ -o $@

$(TEST_BIN): $(OBJ_DIR)/test_interface.o $(CORE_OBJS)
	$(call MKDIR_P,$(BUILD_DIR))
	$(CXX) $(CXXFLAGS) $^ -o $@

test: $(TEST_BIN)
	$(TEST_BIN) ..

clean:
	$(call RM_RF,$(BUILD_DIR))

clean-artifacts: clean

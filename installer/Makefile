CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Isrc

ifeq ($(OS),Windows_NT)
    EXE := .exe
    PLATFORM_SRC := src/platform/PlatformWindows.cpp
    LDLIBS := -ladvapi32 -luser32 -static-libgcc -static-libstdc++
    MKDIR_P = @if not exist "$(subst /,\,$(1))" mkdir "$(subst /,\,$(1))"
    RM_RF = @if exist "$(subst /,\,$(1))" rmdir /S /Q "$(subst /,\,$(1))"
else
    EXE :=
    PLATFORM_SRC := src/platform/PlatformPosix.cpp
    LDLIBS := -lpthread
    MKDIR_P = @mkdir -p "$(1)"
    RM_RF = @rm -rf "$(1)"
endif

BUILD_DIR := build
OBJ_DIR := $(BUILD_DIR)/obj

CORE_SRCS := \
    src/platform/PlatformPathUtils.cpp \
    $(PLATFORM_SRC) \
    src/catalog/ProjectCatalog.cpp \
    src/probe/SystemProbe.cpp \
    src/builder/Manifest.cpp \
    src/builder/BuildEngine.cpp \
    src/tui/TerminalScreen.cpp \
    src/tui/InstallerTui.cpp

CORE_OBJS := $(patsubst src/%.cpp,$(OBJ_DIR)/%.o,$(CORE_SRCS))
MAIN_OBJ := $(OBJ_DIR)/main.o

TARGET := $(BUILD_DIR)/prismquanta_installer$(EXE)

TEST_SRCS := \
    tests/test_main.cpp \
    tests/test_catalog.cpp \
    tests/test_manifest.cpp \
    tests/test_path_utils.cpp \
    tests/test_build_plan.cpp

TEST_BIN := $(BUILD_DIR)/installer_unit_tests$(EXE)

SDD_SRCS := \
    tests/sdd/sdd_runner.cpp \
    tests/sdd/fact_utils.cpp \
    tests/sdd/cards/SelftestCards.cpp \
    tests/sdd/cards/CatalogCards.cpp \
    tests/sdd/cards/PlatformPlanCards.cpp \
    tests/sdd/cards/ManifestAndResourceCards.cpp \
    tests/sdd/cards/StructureCards.cpp

SDD_BIN := $(BUILD_DIR)/installer_sdd_tests$(EXE)

SDD_FACTS := \
    tests/sdd/facts/catalog_and_sorrel.facts \
    tests/sdd/facts/windows_installer.facts \
    tests/sdd/facts/linux_installer.facts \
    tests/sdd/facts/resources_and_manifest.facts \
    tests/sdd/facts/installer_structure.facts

.PHONY: all test sdd clean clean-artifacts

all: $(TARGET)

$(OBJ_DIR)/%.o: src/%.cpp
	$(call MKDIR_P,$(dir $@))
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET): $(MAIN_OBJ) $(CORE_OBJS)
	$(call MKDIR_P,$(BUILD_DIR))
	$(CXX) $(CXXFLAGS) $(MAIN_OBJ) $(CORE_OBJS) -o $@ $(LDLIBS)

$(TEST_BIN): $(TEST_SRCS) $(CORE_OBJS)
	$(call MKDIR_P,$(BUILD_DIR))
	$(CXX) $(CXXFLAGS) $(TEST_SRCS) $(CORE_OBJS) -o $@ $(LDLIBS)

$(SDD_BIN): $(SDD_SRCS) $(CORE_OBJS)
	$(call MKDIR_P,$(BUILD_DIR))
	$(CXX) $(CXXFLAGS) -Itests/sdd $(SDD_SRCS) $(CORE_OBJS) -o $@ $(LDLIBS)

test: $(TEST_BIN)
	$(TEST_BIN)

sdd: $(SDD_BIN)
ifeq ($(OS),Windows_NT)
	powershell -NoProfile -ExecutionPolicy Bypass -File tests/sdd/selftest/run_selftest.ps1 $(SDD_BIN)
else
	tests/sdd/selftest/run_selftest.sh $(SDD_BIN)
endif
	$(SDD_BIN) --repo .. $(SDD_FACTS)

clean:
	$(call RM_RF,$(BUILD_DIR))

clean-artifacts: clean

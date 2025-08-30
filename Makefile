# Z80 CTC Timer Library Makefile
# macOS version with high-precision timing support

CC = clang
CFLAGS = -Wall -Wextra -O2 -std=c99 -Iinclude -Isrc
FRAMEWORKS = -framework CoreAudio -framework AudioToolbox
LIBS = -lpthread

# Directories
BUILD_DIR = build
BIN_DIR = bin
SRC_DIR = src
EXAMPLES_DIR = examples
INCLUDE_DIR = include

# Source files
CORE_SOURCES = $(SRC_DIR)/ctc_timer.c $(SRC_DIR)/z80_ctc.c $(SRC_DIR)/os_timer.m $(SRC_DIR)/timing_analysis.m
CORE_OBJECTS = $(CORE_SOURCES:$(SRC_DIR)/%.c=$(BUILD_DIR)/%.c.o)
CORE_OBJECTS := $(CORE_OBJECTS:$(SRC_DIR)/%.m=$(BUILD_DIR)/%.m.o)

# Examples
EXAMPLES = ctc_test_bench comprehensive_ctc_test

# Default target
all: directories $(EXAMPLES)

# Create build directories
directories:
	@mkdir -p $(BUILD_DIR)
	@mkdir -p $(BIN_DIR)

# Core library objects
$(BUILD_DIR)/%.c.o: $(SRC_DIR)/%.c
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.m.o: $(SRC_DIR)/%.m
	$(CC) $(CFLAGS) -c $< -o $@

# Examples
ctc_test_bench: $(CORE_OBJECTS)
	$(CC) $(CFLAGS) $(CORE_OBJECTS) $(EXAMPLES_DIR)/ctc_test_bench.c $(FRAMEWORKS) $(LIBS) -o $(BIN_DIR)/ctc_test_bench

comprehensive_ctc_test: $(CORE_OBJECTS)
	$(CC) $(CFLAGS) $(CORE_OBJECTS) $(EXAMPLES_DIR)/comprehensive_ctc_test.c $(FRAMEWORKS) $(LIBS) -o $(BIN_DIR)/comprehensive_ctc_test

# Clean build artifacts
clean:
	rm -rf $(BUILD_DIR) $(BIN_DIR)

# Install headers (for integration into larger projects)
install-headers:
	@echo "Copy include/*.h files to your project's include directory"
	@echo "Copy src/*.c and src/*.m files to your project's source directory"

# Help
help:
	@echo "Z80 CTC Timer Library Build System"
	@echo ""
	@echo "Targets:"
	@echo "  all                   - Build all examples (default)"
	@echo "  ctc_test_bench        - Build basic CTC test bench"
	@echo "  comprehensive_ctc_test- Build comprehensive timing test suite"
	@echo "  clean                 - Remove build artifacts"
	@echo "  install-headers       - Show installation instructions"
	@echo "  help                  - Show this help message"
	@echo ""
	@echo "Requirements:"
	@echo "  - macOS with Xcode command line tools"
	@echo "  - clang compiler"
	@echo "  - CoreAudio and AudioToolbox frameworks"

.PHONY: all clean directories install-headers help
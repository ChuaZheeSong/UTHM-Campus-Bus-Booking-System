.PHONY: all run test clean

BUILD_DIR ?= build
CMAKE ?= cmake

all:
	$(CMAKE) -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_DIR) --config Release

run: all
	$(BUILD_DIR)/bus_booking_system

test: all
	ctest --test-dir $(BUILD_DIR) --output-on-failure

clean:
	$(CMAKE) -E rm -rf $(BUILD_DIR)

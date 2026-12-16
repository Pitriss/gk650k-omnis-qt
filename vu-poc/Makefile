BUILD_DIR ?= build
.PHONY: all clean run
all:
	cmake -S . -B $(BUILD_DIR) -DCMAKE_BUILD_TYPE=Release
	cmake --build $(BUILD_DIR) --parallel
run: all
	./$(BUILD_DIR)/gk650k-vu-poc
clean:
	rm -rf $(BUILD_DIR)

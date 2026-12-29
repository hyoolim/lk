PRESET ?= debug

.PHONY: all build test fuzz install stdlib clean

all: build

build:
	cmake --preset $(PRESET)
	cmake --build --preset $(PRESET)

test:
	ctest --preset $(PRESET)

# Tries to crash it. SEED=2 does something else
fuzz:
	python3 tests/fuzz/fuzz.py build/$(PRESET)/lk stdlib $(SEED)

stdlib:
	cmake --build --preset $(PRESET) -t stdlib

install:
	cmake --install build/debug

clean:
	rm -rf build
	rm -rf stdlib/*/*.dll stdlib/*/*.dylib stdlib/*/*.so stdlib/*/*.o

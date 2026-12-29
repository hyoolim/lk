PRESET ?= debug

.PHONY: all build test fuzz gc install stdlib clean

all: build

build:
	cmake --preset $(PRESET)
	cmake --build --preset $(PRESET)

test:
	ctest --preset $(PRESET)

# Tries to crash it. SEED=2 does something else
fuzz:
	python3 tests/fuzz/fuzz.py build/$(PRESET)/lk stdlib $(SEED)

# Runs the tests of the language while the garbage collector works at bad moments. Needs PRESET=asan
gc:
	sh tests/gc/run.sh $(CURDIR)/build/$(PRESET)/lk $(CURDIR)/stdlib

stdlib:
	cmake --build --preset $(PRESET) -t stdlib

install:
	cmake --install build/debug

clean:
	rm -rf build
	rm -rf stdlib/*/*.dll stdlib/*/*.dylib stdlib/*/*.so stdlib/*/*.o

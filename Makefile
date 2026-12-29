PRESET ?= debug
JOBS ?= $(shell getconf _NPROCESSORS_ONLN)

.PHONY: all build test model replay fuzz gc speed standard install stdlib clean

all: build

build:
	cmake --preset $(PRESET)
	cmake --build --preset $(PRESET)

test:
	ctest --preset $(PRESET) -j $(JOBS)

# Compares random programs with a model of Link, which also runs in the tests. SEED=2 COUNT=5000 tries more of them
model:
	python3 tests/model/model.py build/$(PRESET)/lk stdlib $(or $(SEED),1) $(or $(COUNT),400)

# Compares replays and other pasts of random programs with what should happen, which also runs in the tests
replay:
	python3 tests/replay/replay.py build/$(PRESET)/lk stdlib $(or $(SEED),1) $(or $(COUNT),400)

# Tries to crash it. SEED=2 does something else
fuzz:
	python3 tests/fuzz/fuzz.py build/$(PRESET)/lk stdlib $(SEED)

# Runs the tests of the language while the garbage collector works at bad moments. Needs PRESET=asan
gc:
	sh tests/gc/run.sh $(CURDIR)/build/$(PRESET)/lk $(CURDIR)/stdlib

# Checks that nothing got slower, by counting instructions. Needs valgrind. UPDATE=1 expects the new counts from now on
speed:
	$(MAKE) build PRESET=release
	python3 tests/speed/speed.py build/release/lk stdlib playground $(if $(UPDATE),--update)

# Compares the rules of HTML with the standard, which it downloads. It isn't a test, since the standard can change on any day
standard:
	python3 tests/standard/compare.py build/$(PRESET)/lk stdlib $(SOURCE)

stdlib:
	cmake --build --preset $(PRESET) -t stdlib

install:
	cmake --install build/debug

clean:
	rm -rf build
	rm -rf stdlib/*/*.dll stdlib/*/*.dylib stdlib/*/*.so stdlib/*/*.o

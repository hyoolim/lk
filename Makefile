PRESET ?= debug
JOBS ?= $(shell getconf _NPROCESSORS_ONLN)

.PHONY: all build test model replay tries fuzz gc speed compare-python standard validators copy-css format install stdlib clean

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

# Checks that what lk try finds in random programs replays the same, which also runs in the tests
tries:
	python3 tests/replay/tries.py build/$(PRESET)/lk stdlib $(or $(SEED),1) $(or $(COUNT),40)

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

# Times the same programs in Link and in Python
compare-python:
	$(MAKE) build PRESET=release
	python3 tests/speed/python/compare.py build/release/lk stdlib

# Compares the rules of HTML and CSS with their standards, which it downloads. It isn't a test, since those can change on any day
standard:
	python3 tests/standard/compare.py build/$(PRESET)/lk stdlib $(SOURCE)
	python3 tests/standard/compare_css.py build/$(PRESET)/lk stdlib $(if $(MORE),--more)

# Copies the rules of CSS from MDN again, from its newest version or the one in VERSION
copy-css:
	python3 tests/standard/copy_css.py stdlib $(VERSION)

# Compares Link with two validators of HTML on random pages. Needs Node, and the first time it downloads the validators
validators:
	cd tests/standard/validators && npm ci --silent
	node tests/standard/validators/compare.mjs build/$(PRESET)/lk stdlib $(or $(SEED),1) $(or $(COUNT),5000)

# Writes all Link code in one style. CHECK=1 only lists the files that aren't in it, and fails if there are any
format:
	git ls-files -co --exclude-standard '*.lk' | grep -v css-from-mdn.lk | \
		xargs -P $(JOBS) -n 12 build/$(PRESET)/lk -l stdlib format $(if $(CHECK),--check)

stdlib:
	cmake --build --preset $(PRESET) -t stdlib

install:
	cmake --install build/debug

clean:
	rm -rf build
	rm -rf stdlib/*/*.dll stdlib/*/*.dylib stdlib/*/*.so stdlib/*/*.o

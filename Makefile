PRESET ?= debug
JOBS ?= $(shell getconf _NPROCESSORS_ONLN)

.PHONY: docs pack services all build test model steps replay tries shorten database fuzz gc coverage coverage-report coverage-c speed compare standard validators copy-css copy-time-zones format editors install stdlib clean

all: build

build:
	cmake --preset $(PRESET)
	cmake --build --preset $(PRESET)

test:
	ctest --preset $(PRESET) -j $(JOBS)

# Says how much of the code in Madi runs in the tests. LEAST=90 fails if it's less than that, and MISSING=1 lists what
# never ran. FILES=stdlib/check only looks at a part of it, after the tests
CODE = stdlib playground/languages playground/*.madi ui website
COVERED = $(CURDIR)/build/covered

coverage:
	$(MAKE) build PRESET=release
	rm -f $(COVERED)
	MADI_COVERAGE=$(COVERED) $(MAKE) test PRESET=release
	MADI_COVERAGE=$(COVERED) $(MAKE) services PRESET=release
	$(MAKE) coverage-report

coverage-report:
	build/release/madi -l stdlib coverage $(if $(MISSING),,--short) $(if $(LEAST),--least $(LEAST)) $(COVERED) $(or $(FILES),$(CODE))

# The same for the C code, with gcc. The tests take longer
coverage-c:
	$(MAKE) build PRESET=gcov
	find build/gcov -name '*.gcda' -delete
	$(MAKE) test PRESET=gcov
	python3 tests/coverage/c.py build/gcov . $(if $(MISSING),--missing)

# Tests with real services such as databases, which run in Docker. Without it, they're skipped. ALL=1 fails then, and
# FILES=tests/services/container_test.madi only runs that one
services:
	build/$(PRESET)/madi -l stdlib test $(if $(ALL),--no-skips) $(or $(FILES),tests/services)

# Compares random programs with a model of Madi, which also runs in the tests. SEED=2 COUNT=5000 tries more of them
model:
	python3 tests/model/model.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),400)

# Runs random programs with compact steps, without them, changing halfway, and watched, which also runs in the tests
steps:
	python3 tests/steps/steps.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),400)

# Makes the website with the documentation in OUT, after running its examples. QUICK=1 doesn't run them
docs:
	build/$(PRESET)/madi -l stdlib website/ $(or $(OUT),$(error Usage: make docs OUT=path/to/new/folder)) $(if $(QUICK),--skip-examples)

# Compares gzip and zip with Python on random data, which also runs in the tests
pack:
	python3 tests/pack/pack.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),400)

# Compares replays and other pasts of random programs with what should happen, which also runs in the tests
replay:
	python3 tests/replay/replay.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),400)

# Checks that what madi try finds in random programs replays the same, which also runs in the tests
tries:
	python3 tests/replay/tries.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),40)

# Shortens random recordings, and checks that the same still goes wrong
shorten:
	python3 tests/replay/shorten.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),40)

# Runs random programs that keep the same in a database and in variables, which also runs in the tests
database:
	python3 tests/database/database.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),60)

# Tries to crash it. SEED=2 does something else
fuzz:
	python3 tests/fuzz/fuzz.py build/$(PRESET)/madi stdlib $(SEED)

# Runs the tests of the language while the garbage collector works at bad moments. Needs PRESET=asan
gc:
	sh tests/gc/run.sh $(CURDIR)/build/$(PRESET)/madi $(CURDIR)/stdlib

# Checks that nothing got slower, by counting instructions. Needs valgrind. UPDATE=1 expects the new counts from now on
speed:
	$(MAKE) build PRESET=release
	build/release/madi -l stdlib tests/speed/speed.madi build/release/madi stdlib playground $(if $(UPDATE),--update)

# Times the same programs in Madi, Python, Ruby, PHP, Lua and JavaScript, or in those of them that are installed
compare:
	$(MAKE) build PRESET=release
	build/release/madi -l stdlib tests/speed/compare/compare.madi build/release/madi stdlib

# Compares the rules of HTML and CSS with their standards, which it downloads. It isn't a test, since those can change on any day
standard:
	python3 tests/standard/compare.py build/$(PRESET)/madi stdlib $(SOURCE)
	python3 tests/standard/compare_css.py build/$(PRESET)/madi stdlib $(if $(MORE),--more)
	python3 tests/standard/compare_toml.py build/$(PRESET)/madi stdlib
	python3 tests/standard/compare_markdown.py build/$(PRESET)/madi stdlib

# Copies the rules of CSS from MDN again, from its newest version or the one in VERSION. Needs libcurl
copy-css:
	build/$(PRESET)/madi -l stdlib tests/standard/copy_css.madi stdlib $(VERSION)

# Copies the time zones again, from the newest version of the tz database or the one in VERSION, and compares random moments with Python
copy-time-zones:
	build/$(PRESET)/madi -l stdlib tests/standard/copy_time_zones.madi stdlib $(VERSION)
	python3 tests/standard/compare_time_zones.py build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),40)

# Compares Madi with two validators of HTML on random pages. Needs Node, and the first time it downloads the validators
validators:
	cd tests/standard/validators && npm ci --silent
	node tests/standard/validators/compare.mjs build/$(PRESET)/madi stdlib $(or $(SEED),1) $(or $(COUNT),5000)

# Writes all Madi code in one style. CHECK=1 only lists the files that aren't in it, and fails if there are any
format:
	git ls-files -co --exclude-standard '*.madi' | grep -v -e css_from_mdn.madi -e stdlib/_time_zones.madi | \
		xargs -P $(JOBS) -n 12 build/$(PRESET)/madi -l stdlib format $(if $(CHECK),--check)

# Builds the extension for VS Code, and compares its colors with how Madi reads all code here. Needs Node
editors:
	cd editors/vscode && npm ci --silent
	cd editors/vscode && npm run --silent make
	cd editors/vscode && node test/colors.mjs $(CURDIR)/build/$(PRESET)/madi $(CURDIR)/stdlib
	cd editors/vscode && npm run --silent package
	cd editors/vscode && node test/loads.cjs

stdlib:
	cmake --build --preset $(PRESET) -t stdlib

install:
	cmake --install build/debug

clean:
	rm -rf build
	rm -rf stdlib/*/*.dll stdlib/*/*.dylib stdlib/*/*.so stdlib/*/*.o

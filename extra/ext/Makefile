## main config.
CC     ?= cc
SED    := sed
RM     := rm -f
RMDIR  := rmdir

## source files.
root     := ../..
iflags   := -I$(root)/include -I$(root)/src
cflags   := -std=c11 -Wall -Wextra -pedantic -g -fPIC $(iflags)
dflags   := -std=c11 -M $(iflags)
sources	 := $(wildcard *.c)
objects	 := $(addprefix +build/,$(patsubst %.c,%.o,$(sources)))
depends  := $(patsubst %.o,%.d,$(objects))
libname	 := +build/libmadi-extex.so

## what it uses from madi is only found when it's loaded.
ifeq ($(shell uname),Darwin)
ldflags  := -dynamiclib -undefined dynamic_lookup
else
ldflags  := -shared
endif

## main targets.
.PHONY: lib dep clean
lib: dep $(libname)
dep: $(depends)
clean:
	$(RM) +build/*
	$(RMDIR) +build

## calc'd dep.
$(shell mkdir -p +build)
-include $(depends)

## how to compile various obj/exe files.
$(libname): $(objects)
	$(CC) $(ldflags) -o $@ $(objects)
+build/%.o: %.c
	$(CC) $(cflags) -c $< -o $@
+build/%.d: %.c
	@set -e; $(RM) $@; \
	$(CC) $(dflags) $< | \
	$(SED) 's,$*\.o[ :]*,+build/$*.o : ,g' > $@

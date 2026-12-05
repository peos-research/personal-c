# pecc, the Personal C compiler: the build on Linux (x86_64 or arm64).
#
#   make                 build/bin/pecc and its files in build/lib/pecc
#   make test            the tests (run-tests.sh)
#   make install         into $(PREFIX)/bin and $(PREFIX)/lib/pecc
#   make clean
#   make CC=clang CFLAGS="-O2 -g"   stage 0 by another C compiler, with its flags
#
# Needs a C23 compiler as CC (gcc 13 or later, clang 18 or later), make,
# and binutils for the tests. pecc is built in two stages: stage 0 by CC,
# then pecc by stage 0 at -O2, the compiler you get. pecc finds its
# headers and libraries in ../lib/pecc beside the directory it runs from;
# -B DIR names another.

CC ?= cc
CFLAGS ?= -O2 -g
PREFIX ?= /usr/local
B := build

FLAGS := -Wall -Wno-unused-result -Ihost -I$(B)/gen
FRONT := peccpc.c pc/check.c pc/diag.c pc/emit.c pc/flow.c pc/lex.c pc/parse.c pc/types.c
SOURCES := $(wildcard *.c *.h pc/*.c pc/*.h) host/config.h $(B)/gen/peccdefs_.h
HEADERS := $(patsubst include/%,$(B)/lib/pecc/include/%,$(wildcard include/*.h include/sys/*.h)) \
    $(patsubst ph/%,$(B)/lib/pecc/include/%,$(wildcard ph/*.ph))
# libpecc1.a's objects: pecc builds for the machine it runs on
ARCH ?= $(shell uname -m)
ifeq ($(ARCH),aarch64)
LIBOBJS := lib-arm64.o stdatomic.o atomic.o builtin.o alloca.o armflush.o dsohandle.o
else ifeq ($(ARCH),x86_64)
LIBOBJS := libpecc1.o cpu.o stdatomic.o atomic.o builtin.o alloca.o va_list.o dsohandle.o
else
$(error pecc builds on x86_64 and aarch64 Linux, not $(ARCH))
endif
STAGE0 := $(B)/stage0/pecc
PECC := $(B)/bin/pecc
SELF := -B$(B)/lib/pecc -O2 -g $(FLAGS)

.PHONY: all test install clean
all: $(PECC) $(B)/lib/pecc/libpecc1.a $(B)/lib/pecc/pcrt.a $(HEADERS) $(B)/tests/outerr

# the predefined macros (include/peccdefs.h) as C strings, compiled in
$(B)/gen/c2str: c2str.c
	@mkdir -p $(@D)
	$(CC) -O1 -o $@ $<
$(B)/gen/peccdefs_.h: include/peccdefs.h $(B)/gen/c2str
	$(B)/gen/c2str $< $@

# stage 0: pecc built by CC; the Personal C front is one relocatable object
$(B)/stage0/front.o: $(SOURCES)
	@mkdir -p $(@D)
	$(CC) -std=c23 $(FLAGS) $(CFLAGS) -r -nostdlib -o $@ $(FRONT)
$(STAGE0): $(SOURCES) $(B)/stage0/front.o
	$(CC) -std=c23 $(FLAGS) $(CFLAGS) -o $@ pecc.c $(B)/stage0/front.o $(LDFLAGS) -lm

# libpecc1.a, the support library of what pecc builds: compiled by stage 0
$(B)/obj/lib/%.o: lib/%.c $(STAGE0)
	@mkdir -p $(@D)
	$(STAGE0) -B. -Ihost -c -o $@ $<
$(B)/obj/lib/%.o: lib/%.S $(STAGE0)
	@mkdir -p $(@D)
	$(STAGE0) -B. -Ihost -c -o $@ $<
$(B)/lib/pecc/libpecc1.a: $(addprefix $(B)/obj/lib/,$(LIBOBJS)) $(STAGE0)
	$(STAGE0) -ar rcs $@ $(addprefix $(B)/obj/lib/,$(LIBOBJS))

$(B)/lib/pecc/include/%.h: include/%.h
	@mkdir -p $(@D)
	cp $< $@
$(B)/lib/pecc/include/%.ph: ph/%.ph
	@mkdir -p $(@D)
	cp $< $@

# stage 1: pecc built by stage 0, the compiler you get
$(B)/obj/front.o: $(SOURCES) $(STAGE0) $(HEADERS) $(B)/lib/pecc/libpecc1.a
	@mkdir -p $(@D)
	$(STAGE0) $(SELF) -std=c23 -r -o $@ $(FRONT)
$(PECC): $(SOURCES) $(B)/obj/front.o $(STAGE0) $(B)/lib/pecc/libpecc1.a $(HEADERS)
	@mkdir -p $(@D)
	$(STAGE0) $(SELF) -std=c23 -o $@ pecc.c $(B)/obj/front.o -lm

# Personal C's run time
$(B)/obj/rt/%.o: rt/%.c rt/pcrt.h $(PECC)
	@mkdir -p $(@D)
	$(PECC) -std=gnu11 -O1 -c -o $@ $<
$(B)/lib/pecc/pcrt.a: $(B)/obj/rt/pcrt.o $(B)/obj/rt/pcrt_threads.o
	$(PECC) -ar rcs $@ $^

# the test suite's helpers
$(B)/tests/outerr: tests/outerr.c
	@mkdir -p $(@D)
	$(CC) -O1 -Wall -o $@ $<

test: all
	sh run-tests.sh $(B)

install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib/pecc
	cp $(PECC) $(DESTDIR)$(PREFIX)/bin/pecc
	cp -R $(B)/lib/pecc/. $(DESTDIR)$(PREFIX)/lib/pecc/

clean:
	rm -rf $(B)

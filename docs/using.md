# Using pecc

pecc takes the command line of a Unix C compiler: `-c`, `-o`, `-I`, `-D`,
`-L`, `-l`, `-g`, `-O2`, `-E`, `-M*`, `-shared`, and the rest. `pecc -h`
lists the options and `pecc -hh` the rarer ones. It preprocesses,
compiles, assembles and links in one program, with no other program
started. It uses the system's C library, crt files and headers, after
its own headers.

## C

    pecc -O2 -c prog.c -o prog.o
    pecc prog.o other.o -o prog -lm

C23 is the default language. pecc also takes most of GNU C: statement
expressions, inline assembly, `__attribute__`s, vector types, `__int128`
on x86-64, and the x86 and Arm SIMD intrinsics headers (`<immintrin.h>`,
`<arm_neon.h>`). `-g` writes DWARF 5. `-march=x86-64-v2` and `v3`, and
`-mavx2` and the like, choose the instructions the code may use.

`-fcheck-bounds` checks every index into an array whose size pecc knows,
in plain C too:

    $ pecc -fcheck-bounds cb.c -o cb && ./cb
    cb.c:2: index out of range (4, length 4)

`-fcheck-undefined` stops at a shift count that is negative or not less
than the width of the left operand, `-fcheck-overflow` at signed overflow
in `+`, `-`, `*`, `++` and `--`. Without the second, signed overflow wraps.

## Personal C with pecc

    pecc -c prog.pc -o prog.o
    pecc prog.o -o prog -l:pcrt.a

or in one command:

    pecc prog.pc util.c -o prog -l:pcrt.a

A `.pc` is preprocessed, checked, lowered to C and compiled in one
process, with no temporary file. `.pc` and `.c` files mix freely on a
command line.

### Linking

**A program with any Personal C in it is linked with `-l:pcrt.a`**,
whoever compiled it and whichever file has `main`. pecc does not add it
by itself. `pcrt.a` is Personal C's run time: allocation, failed checks,
threads and shared objects, a few hundred lines. It is installed in
pecc's own directory (`lib/pecc`, beside its headers), which pecc always
searches, so `-l:pcrt.a` finds it there. Leave it out and the link
fails on the run time's functions:

    pecc: error: unresolved reference to 'pc_oob'
    pecc: error: unresolved reference to 'pc_alloc'

* It is an archive, so a program takes only the parts it uses: the
  thread code only if the program uses threads.
* Put it after the objects that need it, as with any archive.
* Threads are POSIX threads. With glibc 2.34 or later they are in the C
  library itself. With an older C library, or another one that keeps
  them apart, add `-lpthread` after `-l:pcrt.a`.
* Linking with gcc or clang: name the archive by its path,
  `PECC/lib/pecc/pcrt.a` (next section).

A program with no Personal C in it does not need it.

`-MD`, `-MF` and `-MT` write the dependencies of a `.pc`, its `.ph`
headers included, for make.

When pecc refuses a file it prints every problem it found, writes
nothing, and ends with status 1.

## Personal C with gcc or clang

pecc can write a `.pc` as plain C23, which any C23 compiler builds. For
gcc or clang, give pecc that compiler's own preprocessed output, so the
C it writes uses that compiler's headers:

    gcc -E -idirafter PECC/lib/pecc/include -x c prog.pc -o prog.i
    pecc --to-c prog.i -o prog.c
    gcc -O2 -fwrapv -c prog.c -o prog.o
    gcc prog.o PECC/lib/pecc/pcrt.a -o prog

`PECC` is where pecc is installed (`build` in a source tree).
`-idirafter` finds Personal C's headers of the C library (`<stdio.ph>`
and the rest). `-fwrapv` is needed, because Personal C defines signed
overflow as wrapping. The run time builds with gcc or clang too
(`rt/pcrt.c`, `rt/pcrt_threads.c`), if you would rather have it from
your compiler:

    gcc -O2 -c rt/pcrt.c rt/pcrt_threads.c && ar rcs pcrt.a pcrt.o pcrt_threads.o

The borrow checker's knowledge goes into that C as `restrict`. A
`borrow mut` parameter is the only way to what it reaches while the call
lasts, and nothing writes what a `borrow` reaches, so pecc marks a
function's borrowed parameters `restrict` (`int *restrict p`, a slice's
`const uint8_t *restrict buf`). gcc and clang then keep values in
registers and vectorize loops over slices without testing whether they
overlap. pecc leaves the mark off where it would not hold: in a function
with `unsafe { }`, and for data that can change behind a read-only
borrow (a `Mutex`, an `Atomic`, a `shared` count) or that pecc does not
follow (raw pointers, a struct it never sees defined).

`pecc --to-c prog.pc -o prog.c`, without gcc's `-E`, writes C for
pecc's own headers. That C is for pecc to compile.

## C calling Personal C

The interface of a `.pc` is a `.ph`. `pecc --to-c x.ph -o x.h` writes the
plain C header for C callers: the ownership words are left out, and a
slice parameter becomes a pointer and a length (`borrow
Slice<const uint8_t> buf` becomes `const uint8_t *buf, size_t
buf_len`). A `.ph` that includes another `.ph` gets an `#include` of the
other's `.h`. Make the `.h` a build step, as you would a generated
parser. C calling Personal C keeps its rules: memory given to a
`borrow mut` parameter is not also given to another parameter of the
same call. The definition is compiled with `restrict` on it, so C that
passes overlapping memory there gets undefined behaviour, not just a
broken promise.

## Personal C calling C

From safe code, a C function is called through a `safe` declaration of
it in a `.ph` (see [tour.md](tour.md) section 6). Anything else is
called inside `unsafe { }`. The C library's common functions come
declared already: `<stdio.ph>` (`printf`, `snprintf` into a slice,
`puts`, ...), `<string.ph>`, `<stdlib.ph>`, `<math.ph>`.

## When a check fails

A failed run-time check (an index out of range, a division by zero, a
call through a NULL function pointer) prints where it failed and calls
`abort()`:

    prog.pc:20:21: index out of range (3, length 3)

Standard output is flushed first. Nothing catches the failure, as with a
Rust panic set to abort.

## Optimization

`-O1` and `-O2` turn on pecc's optimizer: register allocation, inlining,
an intermediate representation, loop and vector work, and the
removal of Personal C's checks that it can prove never fail.
`-fopt-NAME` and `-fno-opt-NAME` turn one optimization on or off at any
level. `-fopt-check` makes pecc verify its own work while it optimizes,
without changing the code it writes.

## Targets

pecc compiles for the machine it runs on, x86-64 or arm64 Linux, and
writes ELF. The source also builds a pecc for the other CPU
(`-DPECC_TARGET_ARM64=1` and the target's triplet and C library paths);
the test suite does not cover that yet.

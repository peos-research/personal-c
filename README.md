# pecc and Personal C

[![CI](../../actions/workflows/ci.yml/badge.svg)](../../actions/workflows/ci.yml)

**Personal C is a fusion of Rust and C.** It brings Rust's safety model
into C23: ownership and moves, borrowing with non-lexical lifetimes,
slices that know their length, `Option` instead of NULL, `unsafe` blocks,
`Arc`, `Mutex` and atomics, and Send/Sync rules that make data races
compile errors. It keeps full compatibility with C23: every C program is
still valid, and C and Personal C call each other directly.

| Rust | Personal C |
|---|---|
| `Box<T>`, moves | `owned T *`, `move(x)` |
| `&T`, `&mut T`, non-lexical lifetimes | `borrow T *`, `borrow mut T *`; a borrow lasts until its last use |
| `&[T]`, `&mut [T]`, `Box<[T]>` | `borrow Slice<T>`, `borrow mut Slice<T>`, `owned Slice<T>`; `len(s)`, checked `s[i]` |
| `Option<&T>`, no null | `Option<T *>`: compared with NULL before use; plain pointers are never NULL |
| `Drop` | owned values and owned fields freed where their owner's scope ends |
| `Arc<T>` | `shared T *`, `share(x)` |
| `Mutex<T>`, `MutexGuard`, `Condvar` | `Mutex<T>`, `LockGuard<T>`, `Condvar` |
| `AtomicU32`, ... | `Atomic<T>`: `load`, `store`, `fetch_add`, `compare_swap`, ... |
| `Send`, `Sync` | Sendable and Shareable, worked out from the types |
| `thread::spawn`, `JoinHandle` | `spawn(f, move(x))`, `owned Thread *`, `join(t)` |
| `unsafe { }` | `unsafe { }` |
| an `unsafe` FFI call behind a safe wrapper | a `safe` declaration of a C function |
| `static mut` only in `unsafe` | a mutable global only in `unsafe` |
| wrapping arithmetic, no UB | signed overflow wraps, division by zero stops the program |

Safety goes by file: `.pc` and `.ph` files are checked, `.c` and `.h`
files are plain C as always. A C code base can move to it one file at a
time, and nothing else in the build changes.

**pecc** is its compiler: a C23 compiler (most of GNU C too, x86-64 and
arm64, ELF) with Personal C's checker built in. It compiles a `.pc` in
one step, or writes it out as plain C23 that gcc or clang can build.

```c
#include <stdio.ph>

int sum(borrow Slice<int> v)            // a borrowed view: pointer and length
{
    int s = 0;
    for (size_t i = 0; i < len(v); i++)
        s += v[i];                      // checked against len(v)
    return s;
}

int main(void)
{
    owned Option<Slice<int>> b = alloc_slice(int, 3);   // may be NULL
    if (b == NULL)
        return 1;
    b[0] = 5;
    printf("%d %zu\n", sum(b), len(b));
    return 0;                           // b is freed here
}
```

Use a moved value, keep a borrow while writing to what it borrows, forget
a NULL check, or write to shared data without a lock, and pecc refuses
the file. It names the rule, points at the lines, and says what would fix
it:

```
error: 'v' is lent as borrow mut while 'view' borrows it
  --> borrowed.pc:15:10
   |
14 |     borrow Slice<int> view = v;
   |     ------ 'view' borrows 'v' here
15 |     fill(v, 3);
   |          ^ lent as borrow mut here
16 |     printf("%d\n", view[0]);
   |                    ---- 'view' is used later here, so the borrow lasts until then
   |
   = help: change 'v' after the last use of 'view'
```

## Status

Personal C is a language concept with a working compiler, not yet a
toolchain to use out of the box. pecc builds itself and passes its
tests, and Personal C has been used for real code (parsers, a DNS
resolver, a service). The language is still growing: the Rust features
not yet on par are listed in [docs/why.md](docs/why.md), and it will
change.
pecc's code is somewhat slower than gcc's or clang's at `-O2`; speed is
not the point of this project. pecc runs on **Linux** only,
on x86-64 and arm64. It writes ELF objects and links against the
system's C library. macOS and Windows would need a Mach-O or PE writer
and their calling conventions; there is no plan for them yet. On any
platform, though, the C that `pecc --to-c` writes builds with that
platform's own compiler.

## Build

You need a C23 compiler (gcc or clang; tested with gcc 15 and clang 21),
make, and binutils for the tests.

    make                    # build/bin/pecc, about half a minute
    make test               # the test suite (run-tests.sh)
    make install PREFIX=$HOME/.local

`make` builds pecc twice. First your compiler builds stage 0, then stage
0 builds pecc itself at `-O2`. The test suite checks that pecc builds
itself into the same bytes. pecc keeps its headers and libraries in
`../lib/pecc` beside the directory it runs from, so `build/bin/pecc`
works where it is.

### With gcc or clang

`make` uses `cc`. To name the compiler, give `CC`, and `CFLAGS`
(`-O2 -g` unless given) or `LDFLAGS` for it:

    make CC=gcc
    make CC=clang
    make CC=clang CFLAGS='-O1 -g -fsanitize=address,undefined' \
                  LDFLAGS=-fsanitize=address,undefined

Both build it without warnings. They build stage 0 only: the pecc you
get is built by stage 0, so its code is the same whichever compiler
built that. `make clean` before building with another one.
`build/stage0/pecc` is the compiler gcc or clang built, if that is the
one you want to run (with `-B build/lib/pecc`).

## Try it

    build/bin/pecc hello.pc -o hello -l:pcrt.a     # pcrt.a: Personal C's run time
    ./hello

    build/bin/pecc --to-c hello.pc -o hello.c      # Personal C as plain C23

Every program with Personal C in it needs `-l:pcrt.a` when it is linked:
pecc does not add the run time by itself.

[docs/using.md](docs/using.md) covers the rest: compiling with gcc or
clang, calling Personal C from C, and pecc's options.

## Documentation

* [docs/why.md](docs/why.md): why Rust's ideas belong in C, why not
  just use Rust, what Personal C promises and what is still missing
* [docs/tour.md](docs/tour.md): the language, by example
* [docs/using.md](docs/using.md): pecc on the command line, the C
  route, mixing C and Personal C

## Where it comes from

pecc began as a fork of TinyCC (Fabrice Bellard and others). Since then
it has been rewritten in large part: an optimizer with an intermediate
representation, vectorization, C23, the Personal C front, and more. It is
developed as the system compiler of a personal operating system. This
repository is a one-way mirror of the compiler's directory there.
Changes arrive here as periodic snapshots.

## Contributing

Issues are welcome. Because this repository is a mirror, pull requests
are not merged here directly: a change is applied to the source tree and
comes back with the next snapshot, with credit in its commit. The files
keep the same paths, so a patch made here applies there as it is.

## Licence

GPL-3.0-or-later for the compiler. What pecc puts into the programs it
builds is under terms that let any program use it: the support library
and headers under the LGPL 2.1 or later, and Personal C's run time and
the C that `--to-c` writes under the GPL with a runtime exception.
[LICENSE](LICENSE) gives each part's terms and the copyright notices.

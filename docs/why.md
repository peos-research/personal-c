# Why Personal C

## Rust's ideas, C's language

Most memory-safety bugs come from a few mistakes made again and again:
an index past the end of a buffer, memory used after it was freed or
freed twice, a NULL pointer used, two threads writing the same data
without a lock. Rust showed that a compiler can rule all of these out
before the program runs. It does so with a set of ideas: one owner per
value, moves, borrows checked against their uses, slices that carry
their length, `Option` instead of null, `unsafe` as the explicit way
out, and types that say what may cross threads (`Send`, `Sync`, `Arc`,
`Mutex`).

None of those ideas needs Rust's syntax, its trait system or its
compiler. **Personal C is the fusion: Rust's mechanisms in C23.** A C
programmer keeps the language, the headers, the build and the tools,
and gets the guarantees Rust gives:

| Rust | Personal C |
|---|---|
| `Box<T>`, moves | `owned T *`, `move(x)` |
| `&T`, `&mut T`, non-lexical lifetimes | `borrow T *`, `borrow mut T *`; a borrow lasts until its last use |
| `&[T]`, `&mut [T]`, `Box<[T]>` | `borrow Slice<T>`, `borrow mut Slice<T>`, `owned Slice<T>`; `len(s)`, checked `s[i]`, `subslice` |
| `Option<&T>`, no null | `Option<T *>`, compared with NULL before use; plain pointers are never NULL |
| `Drop` | owned values and owned fields freed where their owner's scope ends; structs that own get a drop function written for them |
| structs holding references (`struct S<'a>`) | structs with `borrow` fields, one implied lifetime |
| `Arc<T>` | `shared T *`, `share(x)` |
| `Mutex<T>`, `MutexGuard`, `Condvar` | `Mutex<T>`, `LockGuard<T>`, `Condvar` |
| atomics | `Atomic<T>`: `load`, `store`, `swap`, `compare_swap`, `fetch_add`, ... |
| `Send`, `Sync` | Sendable and Shareable, worked out from the types |
| `thread::spawn`, `JoinHandle::join` | `spawn(f, move(x))`, `owned Thread *`, `join(t)`; a handle dropped is joined |
| `unsafe { }` | `unsafe { }` |
| a safe wrapper around an FFI call | a `safe` declaration of a C function |
| `static mut` only in `unsafe` | a mutable global only in `unsafe` |
| defined overflow, checked division | signed integers wrap; division by zero stops the program |
| a panic on a failed check | the program stops with the file and line |

## And full C23

The other half of the fusion is that nothing of C is given up:

* **Every C program stays valid.** pecc compiles C23 (and most of GNU C:
  statement expressions, inline assembly, attributes, vector types). The
  new words are keywords only in `.pc` and `.ph` files, and only where
  they can be nothing else. A variable called `len` or a function called
  `move` in a C header still works.
* **Safety goes by file.** `.pc` and `.ph` files are checked; `.c` and
  `.h` files are plain C and never checked. A reader, a tool and the
  build can tell from the name alone what is checked.
* **C and Personal C call each other directly.** No bindings generator
  and no FFI layer. C calls Personal C through a plain header that pecc
  writes from the `.ph` (a slice becomes a pointer and a length).
  Personal C calls C through declarations marked `safe`.
* **A file moves over by being renamed.** Rename `x.c` to `x.pc`, then
  add the ownership words until pecc accepts it. The rest of the program
  does not change, and the C around it still calls it.
* **The output is C.** Personal C is checked and then lowered to plain
  C23. pecc compiles that in the same process, or writes it out for gcc
  or clang. Debuggers, profilers, sanitizers and build systems keep
  working, and `#line` markers make messages and debug information name
  the `.pc` lines.

## Why not just Rust

Rust is the proven way to get these guarantees in a new program, and
nothing here argues against it. Personal C is for where Rust does not
reach:

* **C code that exists.** Moving a C code base to Rust is a rewrite,
  with an FFI boundary in the middle until it is done. With Personal C
  the code base stays one program in one language, and it can become
  safe a file at a time.
* **C programmers.** The syntax is C's with a few words added. Nothing
  else has to be learned before the first checked file compiles.
* **A system that builds itself.** Building Rust means building rustc,
  which needs LLVM: millions of lines of C++. The other Rust compilers
  are large C++ or Rust programs too; none is written in C. pecc is
  about 90,000 lines of C, the checker included, and builds itself from
  gcc or clang in about half a minute on a current machine. It was made
  for an operating system that compiles its own source, where that
  difference decides everything.

## What came before

Each piece has been tried on its own. What is new is putting all of
Rust's model into C at once:

* **Cyclone** had fat pointers and regions for C. It needed so many
  annotations that it was never used much. Personal C keeps lifetimes
  out of the syntax (below).
* **Checked C** and **Clang's `-fbounds-safety`** add bounds-carrying
  pointers to C, adopted file by file. That is the adoption path
  Personal C follows too, but they cover bounds only, not ownership or
  threads.
* **Clang's thread-safety analysis** checks that data marked as guarded
  by a lock is used under it. Personal C instead puts the data inside the
  lock's type, `Mutex<T>`, as Rust does, so there is no way around it.
* **Circle**'s borrow checker for C++ found that the hardest part was the
  safe library, not the checker.
* **Austral** showed that a borrow checker can be small enough to follow
  from its specification.

## What it promises

In a `.pc` file, outside `unsafe { }` blocks:

* **No use after free, no double free, no leak by forgetting.** Every
  owned value has one owner. Moving it needs `move(x)`, and the old name
  cannot be used afterwards. An owned value is freed where its owner's
  scope ends, on every way out.
* **No dangling borrow.** A borrow cannot outlive what it borrows. While
  it lasts, what it borrows cannot be changed, moved or freed.
* **No out-of-bounds access.** Slices carry their length. Every index is
  checked, unless the compiler can prove it in range.
* **No NULL dereference.** Pointers cannot be NULL. `Option<T>` can be,
  and must be compared with NULL before use.
* **No data races.** Data reached by several threads is read-only
  (`shared`), inside a `Mutex<T>`, or `Atomic<T>`. A value moved to
  another thread is gone from this one.
* **No undefined arithmetic.** Signed integers wrap, shift counts are
  taken modulo the width, and division by zero stops the program.
* **No uninitialized reads.** Locals start zeroed.

A check that can only fail at run time (an index, a division) stops the
program with the file and line, as a Rust panic does. Nothing catches
it.

## What it does not promise

These are Rust's limits too:

* **Code inside `unsafe { }`** is C. Raw pointers, casts to pointers,
  unions and calls of unchecked C functions are allowed there. Every
  other check stays on.
* **A `safe` declaration of a C function** is a promise nobody checks: the
  function must do what its Personal C signature says, from any thread.
  Keep these few, together, and reviewed.
* **Deadlocks** are not prevented, except the ones a single function
  shows: taking a lock it already holds, waiting while holding another
  lock, or joining a thread under a lock.
* **Logic races**, such as a check and an action under two separate
  locks, are not prevented either.
* **Leaks through cycles** of `shared` pointers are not prevented. Rust
  offers weak pointers against those; Personal C does not have them yet.

## Rust features not yet on par

These Rust features are not yet on par in Personal C:

| Rust | Personal C today |
|---|---|
| Named lifetimes (`'a`) | Elided only: a function returns a borrow only when it takes exactly one borrowed parameter, and a struct holding borrows has one lifetime. What needs two is written another way (return an index, or a struct) |
| User-defined generic types and functions | The built-in generic types only: `Slice`, `Option`, `Mutex`, `Atomic`, `LockGuard` |
| Traits and trait objects | None; C's function pointers |
| Closures | None; functions and function pointers |
| Enums with data, `match`, patterns | C's enums; unions only inside `unsafe` |
| `Option<T>` of any type | `Option` of pointers and slices only |
| `Rc`/`Arc` with `Weak` | `shared` (atomic count) without weak pointers, so a cycle is not freed |
| `thread_local!` | Not in safe code |
| Atomic memory orderings | Sequentially consistent only |
| `AtomicPtr`, atomic `Option<Box<T>>` | None |
| `Vec<T>` | Left out on purpose: a `Slice<T>` has a fixed length, as Rust's `[T]` has, and growing stays C's (a C function behind a `safe` declaration, or `realloc` in `unsafe`) |
| Modules, crates, Cargo | C's headers and build systems: `.ph` files are included like `.h` files |

## What it costs

Ownership, borrows and the thread rules are checked while compiling and
cost nothing when the program runs. What costs a little is what Rust
also pays for: index checks the compiler cannot prove away, division
checks, and locals zeroed. In two ports of real C code, the Personal C
version took 1.07 and about 1.13 times the original's time in hot
loops. A hot loop can still be written in `unsafe { }`, or in C beside
it.

The words added cost more than the checks do. The same ports needed 24
and 40 of Personal C's words per 100 lines of code, most of them
`borrow`. A service written in Personal C from the start needed 10.

## Why "Personal"

The name comes from the Personal OS, an operating system written for one
person, where pecc and Personal C began. The name stays in this
published version because it fits anyone doing the same: writing an
operating system, or any system, of their own, for themselves.

That origin shaped two decisions. The compiler had to be small and
written in C, so that a system of its own can build itself. And the
messages had to be precise enough for a programmer, or a coding agent,
to act on without looking anything up: each one names the rule it
applies, the lines that conflict, and what would satisfy it, and none
of them sends you to a document.

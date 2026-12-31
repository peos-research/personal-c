# A tour of Personal C

Personal C is C23 with Rust's safety model: ownership, borrowing,
slices, `Option`, `unsafe`, and the thread rules. This tour shows it
through small programs, each section naming the Rust feature it
corresponds to. Each program was compiled by pecc, and the messages
shown are pecc's own.

To build the examples:

    pecc prog.pc -o prog -l:pcrt.a

`pcrt.a` is Personal C's run time: allocation, failed checks and
threads. It is installed beside pecc's headers, so `-l:pcrt.a` finds it.
Every program with Personal C in it is linked with it; pecc does not add
it by itself ([using.md](using.md), "Linking").

## 1. Files

| File | Holds | Checked |
|---|---|---|
| `.c` | C | no |
| `.h` | C declarations | no |
| `.pc` | Personal C | yes |
| `.ph` | Personal C declarations | yes |

A `.pc` file may include `.h` and `.ph` files. A `.c` file includes the
plain `.h` that `pecc --to-c x.ph` writes from a `.ph` (section 9).
`<stdio.ph>`, `<string.ph>`, `<stdlib.ph>` and `<math.ph>` are safe
declarations of the C library's most used functions, each including the
C header it covers.

## 2. Slices (Rust: `&[T]`, `Box<[T]>`)

```c
#include <stdio.ph>

int sum(borrow Slice<int> v)
{
    int s = 0;
    for (size_t i = 0; i < len(v); i++)
        s += v[i];
    return s;
}

int main(void)
{
    int a[] = { 1, 2, 3, 4 };
    printf("%d\n", sum(a));                 // an array is lent as a slice
    owned Option<Slice<int>> b = alloc_slice(int, 3);
    if (b == NULL)
        return 1;
    b[0] = 5;
    printf("%d %zu\n", sum(b), len(b));
    printf("%d\n", b[3]);                   // one past the end
    return 0;
}
```

```
10
5 3
hello.pc:20:21: index out of range (3, length 3)
```

The program stops with status 134 (`abort`). `Slice<T>` is a pointer and
a length. `len(s)` is the length, and `s[i]` is checked against it. An
index the compiler can prove in range, such as a loop's `i < len(v)`, is
not checked again at run time. `subslice(s, from, n)` is a checked view
of part of a slice. Plain C arrays in a `.pc` are checked the same way.
A slice's length is fixed when it is made: there are no growable arrays
in the language.

## 3. Ownership (Rust: `Box<T>`, moves, `Drop`)

`owned` marks the one owner of an allocation. Assigning it to another
owner needs `move(x)`, and the old name may not be used afterwards.
Whatever an owner still holds when its scope ends is freed there, on
every way out of the scope:

```c
static int total(owned Slice<int> v)     // total owns v, and frees it
{
    int s = 0;
    for (size_t i = 0; i < len(v); i++)
        s += v[i];
    return s;
}

int main(void)
{
    owned Option<Slice<int>> v = alloc_slice(int, 4);
    if (v == NULL)
        return 1;
    v[0] = 7;
    printf("%d\n", total(move(v)));
    printf("%d\n", v[0]);
    return 0;
}
```

```
error: 'v' is used after it was moved
  --> moved.pc:18:20
   |
17 |     printf("%d\n", total(move(v)));
   |                          ---- 'v' was moved here
18 |     printf("%d\n", v[0]);
   |                    ^ used here after it was moved
   |
   = help: assign it again before using it, or lend it (a borrow) instead of moving it
```

`alloc(T)` gives an `owned Option<T *>` to a zeroed `T`, and
`alloc_slice(T, n)` an `owned Option<Slice<T>>` of `n` zeroed `T`s. Both
are NULL when there is no memory. `release(x)` frees early. Assigning a
new value to an owner frees the old one first.

## 4. Borrowing (Rust: `&T`, `&mut T`)

A function that only looks at a value borrows it instead of taking it:
`borrow` to read, `borrow mut` to write. Lending needs no word at the
call: `sum(b)` lends `b`.

* While a `borrow mut` lasts, nothing else may use the value.
* While a `borrow` lasts, nothing may change, move or free it.
* A borrow lasts until its last use, not until the end of its block.

```c
static void fill(borrow mut Slice<int> v, int x)
{
    for (size_t i = 0; i < len(v); i++)
        v[i] = x;
}

int main(void)
{
    owned Option<Slice<int>> v = alloc_slice(int, 4);
    if (v == NULL)
        return 1;
    borrow Slice<int> view = v;
    fill(v, 3);
    printf("%d\n", view[0]);
    return 0;
}
```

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

Move the `printf` above `fill` and the file compiles: the borrow then
ends before `fill` writes.

**There are no lifetime annotations.** A borrow may not be stored in a
global. It may be returned only by a function with exactly one borrowed
parameter, and then it borrows from that parameter. A struct may hold
borrows, and then it is itself a borrow of what they borrow.

## 5. NULL: `Option<T>` (Rust: `Option<&T>`)

In a `.pc` file pointers and slices are never NULL. `Option<T>` may be.
It must be compared with NULL before it is used, and inside the
comparison it is a plain `T`. The check follows the code: `if (p ==
NULL) return;`, `while (p != NULL && ...)` and `p && p->x` all count.

```c
struct node {
    int value;
    owned Option<struct node *> next;   // an owned field is an Option
};

static owned Option<struct node *> push(owned Option<struct node *> head, int value)
{
    owned Option<struct node *> n = alloc(struct node);
    if (n == NULL)
        return head;                    // no memory: the list as it was
    n->value = value;
    n->next = move(head);
    return n;
}

static int sum(borrow Option<struct node *> n)
{
    if (n == NULL)
        return 0;
    return n->value + sum(n->next);
}

int main(void)
{
    owned Option<struct node *> list = NULL;
    for (int i = 1; i <= 4; i++)
        list = push(move(list), i);
    printf("%d\n", sum(list));
    printf("%d\n", list->value);
    return 0;
}
```

```
error: 'list' may be NULL here
  --> nulls.pc:31:20
   |
31 |     printf("%d\n", list->value);
   |                    ^^^^ used without a NULL check before it
   |
   = help: compare it with NULL first: if (list != NULL) { ... }
```

A struct with owned fields owns what they hold. Freeing the struct frees
its fields first, so freeing `list` frees the whole list. pecc writes the
code that does it. A new struct starts zeroed, which makes every owned
field NULL, so zeroed memory is always a valid struct.

## 6. `unsafe` and C functions (Rust: `unsafe`, FFI behind a safe wrapper)

Some things cannot be checked: casting integers to pointers, using raw
pointers, reading unions, calling C functions not declared `safe`, and
using mutable globals. They are allowed only inside `unsafe { }`, and
every other check stays on there.

A C function becomes callable from safe code through a `safe`
declaration in a `.ph`, with a Personal C signature:

```c
/* sum.h, C */
uint32_t checksum(const uint8_t *p, size_t n);

/* sum.ph */
#include "sum.h"
safe uint32_t checksum(borrow Slice<const uint8_t> data);
```

The slice becomes the pointer and the length when lowered, so the two
declarations agree, and pecc checks that they do. Nothing checks the
promise itself: the C body must read only those bytes, keep nothing, and
be safe to call from any thread. So keep such declarations few and
reviewed.

```c
#include <stdio.ph>
#include "sum.ph"

int main(void)
{
    uint8_t data[] = { 1, 2, 3 };
    printf("%u\n", checksum(data));
    printf("%u\n", checksum(subslice(data, 1, 2)));

    uint32_t word = 0x01020304;
    uint32_t c;
    unsafe {
        /* the bytes of word: a slice of a raw pointer, which only unsafe may make */
        c = checksum(from_raw((const uint8_t *)&word, sizeof word));
    }
    printf("%u\n", c);
    return 0;
}
```

Without the `unsafe`:

```
error: a cast to const uint8_t * outside unsafe { }
  --> nounsafe.pc:14:31
   |
14 |         c = checksum(from_raw((const uint8_t *)&word, sizeof word));
   |                               ^^^^^^^^^^^^^^^^^^^^^^ the pointer it makes is not checked
   |
   = help: do it inside unsafe { }, once you have checked it by hand
```

## 7. Threads (Rust: `Arc`, `Mutex`, atomics, `Send` and `Sync`)

In safe code, data that several threads reach is in one of three forms:

| Form | Who may use it |
|---|---|
| `shared T *` | any number of threads, read only (reference counted, as Rust's `Arc`) |
| inside a `Mutex<T>` | the thread holding the lock |
| `Atomic<T>` | any thread, through atomic operations |

Anything else belongs to one thread. Moving an owned value to a thread
gives it away.

```c
struct tally {
    Mutex<long> sum;
    Atomic<int> done;
};

static int worker(shared struct tally *t)
{
    for (int i = 1; i <= 1000; i++) {
        LockGuard<long> g = lock(t->sum);   // unlocked where g's scope ends
        *g += i;
    }
    fetch_add(t->done, 1);
    return 0;
}

int main(void)
{
    owned Option<struct tally *> t = alloc(struct tally);
    if (t == NULL)
        return 1;
    shared Option<struct tally *> s = share(move(t));
    if (s == NULL)
        return 1;
    owned Option<Thread *> a = spawn(worker, share(s));   // one more owner each
    owned Option<Thread *> b = spawn(worker, share(s));
    if (a != NULL)
        join(a);
    if (b != NULL)
        join(b);
    LockGuard<long> g = lock(s->sum);
    printf("%ld from %d threads\n", *g, load(s->done));
    return 0;
}
```

```
1001000 from 2 threads
```

Writing to the shared data without the lock is refused:

```c
static int worker(shared struct tally *t)
{
    t->sum += 1;            // struct tally { long sum; }
    return 0;
}
```

```
error: this writes through shared struct tally *, which may only be read
 --> race.pc:5:5
  |
5 |     t->sum += 1;
  |     ^^^^^^ written here
  |
  = help: what a shared pointer points at is read only: change it through a Mutex<T> or an Atomic<T> in it
```

What may be moved to a thread (Sendable) or reached by several at once
(Shareable) is worked out from the types, and a refusal names the field
that is not. `Condvar` gives `wait`, `signal` and `broadcast`.
A `Thread` not joined by hand is joined where its owner's
scope ends, so no thread outlives its handle. Deadlocks are not
prevented in general, only the ones a single function shows.

## 8. Smaller rules

* **Arithmetic is defined.** Signed integers wrap. A shift count is taken
  modulo the width. Division by zero, and `INT_MIN / -1`, stop the
  program.
* **A float becomes an integer only where it fits.** `(int)x` of a
  `double` is refused unless the compiler can prove that it fits, as in
  `if (x >= 0 && x < 256)`; nothing is checked when the program runs.
  `saturate(int, x)` clamps instead (Rust's `x as i32`).
* **Locals start zeroed.** Inside `unsafe { }` they are left as C leaves
  them, so a large buffer that is written before it is read costs
  nothing.
* **printf is checked.** Calls of a function declared with
  `format(printf, ...)` are checked the way gcc's `-Wformat` checks them,
  and a mismatch is an error. `%s` takes a slice, which needs no NUL at
  its end. `%n` is refused:

  ```
  error: %d in the format of printf takes an int (or narrower)
   --> fmt.pc:7:20
    |
  7 |     printf("%d\n", 1.5);
    |                    ^^^ this is double
  ```

* **Globals.** A mutable global is read and written only in `unsafe { }`.
  A `const` one is read anywhere. Shared state in safe code is a
  parameter, `shared`, or a global `Mutex<T>`, `Atomic<T>` or `Condvar`.

## 9. C calling Personal C

A `.ph` is the interface. `pecc --to-c` writes the plain header C needs:

```c
/* parse.ph */
#include <stddef.h>
#include <stdint.h>

/* the length of the record at the start of buf, or 0 when it does not fit */
size_t record_length(borrow Slice<const uint8_t> buf);
```

    pecc --to-c parse.ph -o parse.h

```c
/* parse.h, as written (its line markers left out) */
size_t record_length( const uint8_t *buf, pc_size buf_len);
```

```c
/* main.c */
#include <stdio.h>
#include "parse.h"

int main(void)
{
    unsigned char good[] = { 0, 3, 'a', 'b', 'c' };
    unsigned char bad[] = { 0, 9, 'a' };
    printf("%zu %zu\n", record_length(good, sizeof good), record_length(bad, sizeof bad));
    return 0;
}
```

    pecc main.c parse.pc -o rec -l:pcrt.a        # prints 3 0

The C caller does not know the difference. Calls from C are trusted to
pass a pointer that holds the given length, as C calls always are.

## 10. Next

* [using.md](using.md): building with gcc or clang, and pecc's options.
* [why.md](why.md): what Rust has that Personal C does not yet.

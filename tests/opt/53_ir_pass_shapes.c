/* Two shapes whose IR a pass left broken (found by -fopt-check's
   verifier after each pass, PECC-RELIABILITY.md CR1; the final
   verifier had caught both and the function stayed unoptimized):

   - jump threading (ir_jthread) moved an edge past a block that compares
     its parameter with a constant while a block after it branched on the
     same comparison again (libvpx's vpx_thread.c reset: ok tested by an
     if and by the assertion). Its shape needs libvpx's surroundings:
     make pecc-check-tree builds vpx_thread.c itself with -fopt-check;
     reset, reset2 and vreset here are that function's shape as programs;
   - the inliner (xk_inline) copied a callee's block its entry never
     reaches: an int function that ends in abort() without a return has
     its epilogue after the call, and its return handed the caller a value
     defined nowhere (picotls's ptls_buffer__adjust_asn1_blocksize).

   The expected output is gcc's (-O0). */
#include <stdio.h>
#include <stdlib.h>

enum { NOT_OK = 0, OK = 1, WORK = 2 };
struct worker { int status, had_error, impl; };

__attribute__((noreturn, noinline)) static void failed(const char *e, int line)
{
    printf("failed %s\n", e);
    (void)line;
    exit(3);
}
#define CHECK(x) ((x) ? (void)0 : failed(#x, __LINE__))

__attribute__((noinline)) static int sync_(struct worker *w)
{
    w->status = OK;
    return !w->had_error;
}

__attribute__((noinline)) static int reset(struct worker *w)
{
    int ok = 1;
    w->had_error = 0;
    if (w->status < OK) {
        if (!w->impl) {
            ok = 0;
            goto out;
        }
        w->status = OK;
    } else if (w->status > OK) {
        ok = sync_(w);
    }
out:
    CHECK(!ok || w->status == OK);
    return ok;
}

/* (reset's own shape: ok from a constant on some ways, tested by an if
   and by the assertion) */
__attribute__((noinline)) static int lock_fails(struct worker *w) { return w->impl == 2; }
__attribute__((noinline)) static int create(struct worker *w) { return w->impl == 3; }
__attribute__((noinline)) static void cleanup(struct worker *w) { w->had_error = 7; }
__attribute__((noinline)) static int reset2(struct worker *w)
{
    int ok = 1;
    w->had_error = 0;
    if (w->status < OK) {
        if (!w->impl)
            return 0;
        if (lock_fails(w))
            goto Error;
        ok = !create(w);
        if (ok)
            w->status = OK;
        if (!ok) {
            cleanup(w);
        Error:
            w->impl = 0;
            return 0;
        }
    } else if (w->status > OK) {
        ok = sync_(w);
    }
    CHECK(!ok || w->status == OK);
    return ok;
}

/* (libvpx's own reset, its calls stubs that fail by the worker's impl) */
struct impl { int mutex_, condition_, thread_; };
typedef enum { V_NOT_OK = 0, V_OK, V_WORK } vstatus;
struct vworker { struct impl *impl_; vstatus status_; int had_error, fail; };
static struct impl impls[8];
static int nimpl;
__attribute__((noinline)) static void *v_calloc(struct vworker *w) { return w->fail == 1 ? NULL : &impls[nimpl++ & 7]; }
__attribute__((noinline)) static void v_free(void *p) { (void)p; }
__attribute__((noinline)) static int m_init(struct vworker *w, int *m) { *m = 1; return w->fail == 2; }
__attribute__((noinline)) static int c_init(struct vworker *w, int *c) { *c = 1; return w->fail == 3; }
__attribute__((noinline)) static void m_destroy(int *m) { *m = 0; }
__attribute__((noinline)) static void c_destroy(int *c) { *c = 0; }
__attribute__((noinline)) static void m_lock(int *m) { *m = 2; }
__attribute__((noinline)) static void m_unlock(int *m) { *m = 1; }
__attribute__((noinline)) static int t_create(struct vworker *w, int *t) { *t = 5; return w->fail == 4; }
__attribute__((noinline)) static void c_wait(struct vworker *w) { w->status_ = V_OK; }
__attribute__((noinline)) static void c_signal(int *c) { *c = 3; }
static void change_state(struct vworker *const worker, vstatus new_status)
{
    if (worker->impl_ == NULL) return;
    m_lock(&worker->impl_->mutex_);
    if (worker->status_ >= V_OK) {
        while (worker->status_ != V_OK) {
            c_wait(worker);
        }
        if (new_status != V_OK) {
            worker->status_ = new_status;
            c_signal(&worker->impl_->condition_);
        }
    }
    m_unlock(&worker->impl_->mutex_);
}
static int vsync(struct vworker *const worker)
{
    change_state(worker, V_OK);
    CHECK(worker->status_ <= V_OK);
    return !worker->had_error;
}
__attribute__((noinline)) static int vreset(struct vworker *const worker)
{
    int ok = 1;
    worker->had_error = 0;
    if (worker->status_ < V_OK) {
        worker->impl_ = (struct impl *)v_calloc(worker);
        if (worker->impl_ == NULL) {
            return 0;
        }
        if (m_init(worker, &worker->impl_->mutex_)) {
            goto Error;
        }
        if (c_init(worker, &worker->impl_->condition_)) {
            m_destroy(&worker->impl_->mutex_);
            goto Error;
        }
        m_lock(&worker->impl_->mutex_);
        ok = !t_create(worker, &worker->impl_->thread_);
        if (ok) worker->status_ = V_OK;
        m_unlock(&worker->impl_->mutex_);
        if (!ok) {
            m_destroy(&worker->impl_->mutex_);
            c_destroy(&worker->impl_->condition_);
        Error:
            v_free(worker->impl_);
            worker->impl_ = NULL;
            return 0;
        }
    } else if (worker->status_ > V_OK) {
        ok = vsync(worker);
    }
    CHECK(!ok || (worker->status_ == V_OK));
    return ok;
}

/* (global, not declared noreturn: kept for inlining) */
__attribute__((noinline)) void say(const char *s) { printf("%s\n", s); }
int never(int x)
{
    say("never");
    (void)x;
    abort();
}
__attribute__((noinline)) static int user(int x)
{
    if (x > 100)
        return never(x);
    return x + 1;
}

int main(void)
{
    struct worker w[4] = { { NOT_OK, 0, 0 }, { NOT_OK, 0, 1 }, { OK, 0, 1 }, { WORK, 1, 1 } };
    int i;
    for (i = 0; i < 4; i++) {
        int r = reset(&w[i]);
        printf("%d %d\n", r, w[i].status);
    }
    {
        struct worker v[6] = { { NOT_OK, 0, 0 }, { NOT_OK, 0, 1 }, { NOT_OK, 0, 2 }, { NOT_OK, 0, 3 },
                               { OK, 0, 1 }, { WORK, 1, 1 } };
        for (i = 0; i < 6; i++) {
            int r = reset2(&v[i]);
            printf("%d %d %d %d\n", r, v[i].status, v[i].had_error, v[i].impl);
        }
    }
    {
        struct vworker v[7] = { { 0, NOT_OK, 0, 0 }, { 0, NOT_OK, 0, 1 }, { 0, NOT_OK, 0, 2 }, { 0, NOT_OK, 0, 3 },
                                { 0, NOT_OK, 0, 4 }, { &impls[7], OK, 1, 0 }, { &impls[7], WORK, 1, 0 } };
        for (i = 0; i < 7; i++) {
            int r = vreset(&v[i]);
            printf("%d %d %d %d\n", r, v[i].status_, v[i].had_error, v[i].impl_ != NULL);
        }
    }
    printf("%d %d\n", user(5), user(100));
    return 0;
}

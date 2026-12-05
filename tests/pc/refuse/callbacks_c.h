/* a C library's table of callbacks, each given the context the program defines */
struct app_ctx;
struct app_ops {
    int (*step)(struct app_ctx *ctx, int *state, const int *input);
};
int app_run(const struct app_ops *ops, struct app_ctx *ctx);

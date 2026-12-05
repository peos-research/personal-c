/* outerr PROGRAM [ARGS...]: runs PROGRAM with its standard error going
 * where its standard output goes (this program's standard output), as a
 * shell's 2>&1, so a test sees the two in the order they were written.
 * Exits with PROGRAM's status; a signal is 128 + its number (no core file
 * is written). Linux only: the programs the test suite runs through it are
 * Linux programs. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: outerr PROGRAM [ARGS...]\n");
        return 2;
    }
    struct rlimit core = { 0, 0 };
    setrlimit(RLIMIT_CORE, &core);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    pid_t pid;
    fflush(stdout);
    int err = posix_spawnp(&pid, argv[1], &fa, NULL, argv + 1, environ);
    if (err) {
        fprintf(stderr, "outerr: %s: %s\n", argv[1], strerror(err));
        return 127;
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) {
            perror("outerr: waitpid");
            return 127;
        }
    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);
    return WEXITSTATUS(status);
}

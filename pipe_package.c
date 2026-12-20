#include <stdlib.h>
#include <unistd.h>

#include "pipe_package.h"

int pipe_package_init_nostdin(PipePackage* pipes) {
    pipes->stdin_pipe[0] = pipes->stdin_pipe[1] = -1;
    return
        pipe(pipes->stdout_pipe) +
        pipe(pipes->stderr_pipe);
}

int pipe_package_init(PipePackage* pipes)
{
     return
         pipe(pipes->stdin_pipe) +
         pipe(pipes->stdout_pipe) +
         pipe(pipes->stderr_pipe);
}

int pipe_close_parent_controlled_fds(PipePackage* pipes) {
    return
    close(pipes->stdin_pipe[PIPE_WRITE]) +
    close(pipes->stdout_pipe[PIPE_READ]) +
    close(pipes->stderr_pipe[PIPE_READ]);
}

int pipe_close_child_controlled_fds(PipePackage* pipes) {
    return
    close(pipes->stdin_pipe[PIPE_READ]) +
    close(pipes->stdout_pipe[PIPE_WRITE]) +
    close(pipes->stderr_pipe[PIPE_WRITE]);
}

/// Replaces stdin, stdout, and stderr with pipe fds initted by PipePackage.
int pipe_replace_stdfds(PipePackage* pipes) {
    if (
        dup2(pipes->stdin_pipe[PIPE_READ], STDIN_FILENO) == -1 ||
        dup2(pipes->stdout_pipe[PIPE_WRITE], STDOUT_FILENO) == -1 ||
        dup2(pipes->stderr_pipe[PIPE_WRITE], STDERR_FILENO) == -1
    ) {
        return -1;
    }
    return 0;
}
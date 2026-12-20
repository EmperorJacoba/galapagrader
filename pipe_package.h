#pragma once

#define PIPE_WRITE 1
#define PIPE_READ 0

typedef struct {
    int stdout_pipe[2];
    int stderr_pipe[2];
    int stdin_pipe[2];
} PipePackage;

int pipe_package_init_nostdin(PipePackage* pipes);
int pipe_package_init(PipePackage*);
int pipe_close_parent_controlled_fds(PipePackage* pipes);
int pipe_close_child_controlled_fds(PipePackage* pipes);
int pipe_replace_stdfds(PipePackage* pipes);
#pragma once
#include <pthread.h>

#define JUNCTION_BUFFER_SIZE 8192

typedef struct {
    int incoming_fd;
    int fd1;
    int fd2;
    pthread_t tid;
} junction_args;

/*
 *                               ------ stdwhatever(.txt) (fd1)
 *                               |
 * stdwhatever (incoming_fd) -----
 *                               |
 *                               ------ child process/spied upon program (fd2)
 * --------------------------------------
 * args = junction_args
 */
void* thread_fd_junction(void* args);

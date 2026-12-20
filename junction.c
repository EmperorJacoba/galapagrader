#include "junction.h"

#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

void* thread_fd_junction(void* args) {
    junction_args* junc = args;

    char buf[DEFAULT_BUFFER_SIZE];
    ssize_t nbytes;
    while (
        (
            nbytes = read(junc->incoming_fd, buf, DEFAULT_BUFFER_SIZE)
        ) > 0) {
            if (write(junc->fd1, buf, nbytes) != nbytes) {
                perror("Error when writing to fd1");
            };
            if (write(junc->fd2, buf, nbytes) != nbytes) {
                perror("Error when writing to fd2");
            }
        }

    return NULL;
}
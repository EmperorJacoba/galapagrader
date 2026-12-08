#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <getopt.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <pthread.h>
#include <sys/wait.h>

#define COLOR_MAGENTA "\033[0;35m"
#define RESET_COLOR "\x1b[0m"
#define PROGRAM_NAME "galapagrader_test_creator"
#define PROGRAM_HEADER "[galapagrader_test_creator]==> "

#define PIPE_WRITE 1
#define PIPE_READ 0

typedef struct {
    char c_buffer_override;
    int program_arg_start_index;
    char* test_number; // char* because input will already be a char, why atoi and then go back when not needed?
    char* output_directory;
    char* name;
} OutputMetadata;

static void free_metadata(OutputMetadata* meta) {
    free(meta->test_number);
    free(meta->output_directory);
    free(meta->name);
    // assumes is on stack (no free(meta))
}

static void print_program_header() {
    printf(COLOR_MAGENTA PROGRAM_HEADER);
}

OutputMetadata parse_cmd_line_args(int argc, char** argv) {
    OutputMetadata output;
    static struct option options[] = {
        {"output", required_argument, NULL, 'o'},
        {"test-number", required_argument, NULL, 't'},
        {"name", required_argument, NULL, 'n'},
        {"c-buffer-override", required_argument, NULL, 'b'},
        {"help", no_argument, NULL, 'h'},
        {0,0,0,0}
    };

    output.test_number = malloc(sizeof(char) * 4);
    snprintf(output.test_number, 4, "%d", rand() % 1000);

    output.output_directory = strdup("./");

    output.name = malloc(sizeof(char) * 13);
    snprintf(output.name, sizeof(char) * 13, "DefaultName%s", output.test_number);

    output.c_buffer_override = 1;

    while (1) {
        int option_index;
        int c = getopt_long(argc, argv, "+o:t:n:b:h", options, &option_index);
        if (c == -1)
            break;

        char* buf = NULL;
        if (c != 'h') {
            buf = malloc(sizeof(char) * (strlen(optarg) + 1 /* null term */ ));
            strcpy(buf, optarg);
        }

        switch (c) {
            case 'o':
                free(output.output_directory);
                output.output_directory = buf;
                break;
            case 't':
                free(output.test_number);
                output.test_number = buf;
                break;
            case 'n':
                free(output.name);
                output.name = buf;
                break;
            case 'b':
                char* no = "no";
                if (strcmp(no, buf) == 0) {
                    output.c_buffer_override = 0;
                }
                free(buf);
                break;
            case 'h':
                printf(
                    COLOR_MAGENTA // color
                    "Usage: %s [-o|--output <directory] "
                    "[-t|--test-number <int>] [-n|--name \"<name>\"] [-b|-c-buffer-override <yes/no>] "
                    "./program_name [args]",
                    argv[0]
                    );
                free_metadata(&output);
                exit(0);
                break;
            default:
                printf("Unrecognized option %s\n", argv[optind]);
                break;
        }
    }

    output.program_arg_start_index = optind;

    if (output.program_arg_start_index >= argc) {
        fprintf(stderr, "No program to run/test specified. "
                        "Please provide a program name following all program arguments, "
                        "or use -h to get help with using this program."
                        );
        free_metadata(&output);
        exit(1);
    }

    return output;
}

typedef struct {
    int incoming_fd;
    int fd1;
    int fd2;
    pthread_t tid;
} junction_args;

void* thread_fd_junction(void* args) {
    junction_args* pipes = args;

    char buf[1024];
    ssize_t nbytes;
    while (
        (
            nbytes = read(pipes->incoming_fd, buf, 1024)
        ) > 0) {

        if (write(pipes->fd1, buf, nbytes) != nbytes) {
            perror("Error when writing to fd");
        };
        if (write(pipes->fd2, buf, nbytes) != nbytes) {
            perror("Error when writing to fd");
        }
    }

    return NULL;
}

char* get_dir_name(OutputMetadata* meta) {
    const unsigned long directory_name_size =
        strlen(meta->output_directory) +
        5 + // test_
        strlen(meta->name) +
        1 + // _
        strlen(meta->test_number)
        + 1; // terminator
    char* target_dir = malloc(directory_name_size);

    strcpy(target_dir, meta->output_directory);
    strcat(target_dir, "test_");
    strcat(target_dir, meta->test_number);
    strcat(target_dir, "_");
    strcat(target_dir, meta->name);
    return target_dir;
}

typedef struct {
    int exit_code;
    char* dir_name;
} ProgramInfo;

ProgramInfo run_program(int target_program_argc, char** argv, OutputMetadata* meta) {
    char* dir_name = get_dir_name(meta);
    if (mkdir(dir_name, 0700)) {
        perror(PROGRAM_HEADER "Could not make test output directory");
        free(dir_name);
        free_metadata(meta);
        exit(2);
    }

    int stdout_pipe[2];
    int stderr_pipe[2];
    int stdin_pipe[2];

    pipe(stdin_pipe);
    pipe(stdout_pipe);
    pipe(stderr_pipe);

    pid_t pid_main_prog = fork();
    if (pid_main_prog == 0) {
        close(stdin_pipe[PIPE_WRITE]);
        close(stdout_pipe[PIPE_READ]);
        close(stderr_pipe[PIPE_READ]);

        dup2(stdin_pipe[PIPE_READ], STDIN_FILENO);
        close(stdin_pipe[PIPE_READ]);

        dup2(stdout_pipe[PIPE_WRITE], STDOUT_FILENO);
        close(stdout_pipe[PIPE_WRITE]);

        dup2(stderr_pipe[PIPE_WRITE], STDERR_FILENO);
        close(stderr_pipe[PIPE_WRITE]);

        // This is to get around C programs not outputting their output buffers to pipes in a timely manner.
        // Basically just inserts stdbuf -o0 in front of argv
        // Other languages don't need this apparently?
        char* new_argv[target_program_argc + 3];
        if (meta->c_buffer_override == 1) {
            new_argv[0] = "stdbuf";
            new_argv[1] = "-o0";

            int i;
            for (i = 0; i < target_program_argc; i++) {
                new_argv[i + 2] = argv[meta->program_arg_start_index + i];
            }

            new_argv[i+2] = NULL;
            argv = new_argv;
        }
        else {
            argv = &argv[meta->program_arg_start_index];
        }

        //execvp(argv[meta->program_arg_start_index], &argv[meta->program_arg_start_index]);
        execvp(argv[0], argv);
        perror(PROGRAM_HEADER "execvp (starting subprocess for user program)");
        exit(-1);
    }
    close(stdout_pipe[PIPE_WRITE]);
    close(stderr_pipe[PIPE_WRITE]);
    close(stdin_pipe[PIPE_READ]);

    if (chdir(dir_name)) {
        perror(PROGRAM_HEADER "Could not cd to testing directory");
        free(dir_name);
        free_metadata(meta);
        exit(2);
    }

    junction_args thread_args[3];
    int target_fds[3] =        {stdin_pipe[PIPE_WRITE], STDOUT_FILENO, STDERR_FILENO};
    int incoming_fds[3] = {STDIN_FILENO, stdout_pipe[PIPE_READ], stderr_pipe[PIPE_READ]};
    static char* file_names[3] =   {"stdin", "stdout", "stderr"};

    for (int i = 0; i < 3; ++i) {
        thread_args[i].incoming_fd = incoming_fds[i]; // stdin/stdout/stderr is same number
        thread_args[i].fd1 = target_fds[i];
        thread_args[i].fd2 = open(file_names[i], O_WRONLY | O_CREAT, 0700);
        pthread_create(&thread_args[i].tid, NULL, thread_fd_junction, &thread_args[i]);
    }

    int status;
    waitpid(pid_main_prog, &status, 0);

    // cancel because this thread is waiting on stdin which will not have a pipe termination
    pthread_cancel(thread_args[STDIN_FILENO].tid);
    for (int i = 0; i < 3; ++i) {
        pthread_join(thread_args[i].tid, NULL);
    }

    close(stdout_pipe[PIPE_READ]);
    close(stderr_pipe[PIPE_READ]);
    close(stdin_pipe[PIPE_WRITE]);

    ProgramInfo ret;
    ret.dir_name = dir_name;
    ret.exit_code = WEXITSTATUS(status);

    char exit_code_buf[3];
    int exit_code_bytes = snprintf(exit_code_buf, 3, "%d", ret.exit_code);

    int exit_code_fd = open("exit_code", O_WRONLY | O_CREAT, 0700);
    write(exit_code_fd, exit_code_buf, exit_code_bytes);
    close(exit_code_fd);

    int command_fd = open("command", O_WRONLY | O_CREAT, 0700);
    for (int i = meta->program_arg_start_index; i < meta->program_arg_start_index + target_program_argc; i++) {
        write(command_fd, argv[i], strlen(argv[i]));
        write(command_fd, " ", 1);
    }
    close(command_fd);

    char* name = "name=\"";
    int options_fd = open("options", O_WRONLY | O_CREAT, 0700);
    write(options_fd, name, strlen(name));
    write(options_fd, meta->name, strlen(meta->name));
    write(options_fd, "\"\n", 2);
    close(options_fd);

    return ret;
}

int main(int argc, char** argv) {
    OutputMetadata meta = parse_cmd_line_args(argc, argv);

    print_program_header();
    printf("Beginning capture job for %s\n", argv[meta.program_arg_start_index]);
    print_program_header();
    if (meta.program_arg_start_index <= argc) {
        printf("<No arguments provided>\n");
    }
    else {
        printf("Using arguments [[ ");
        for (int i = meta.program_arg_start_index + 1; i < argc; ++i) {
            printf("%s ", argv[i]);
        }
        printf("]]\n");
    }

    printf("\033[0m");
    fflush(stdout); // reset colors

    if (!meta.c_buffer_override) {
        print_program_header();
        printf("Hint: If you're running a C-compiled program and expecting output here, run this program with the flag -b"
               "to disable C pipe buffering (which prevents stdout content from immediately printing to the console).");
    }

    ProgramInfo info = run_program(argc - meta.program_arg_start_index, argv, &meta);

    free_metadata(&meta);
    print_program_header();
    printf("Finished test creation with a captured exit code of %d. Test information saved to %s", info.exit_code, info.dir_name);

    free(info.dir_name);
    printf("\033[0m");
    fflush(stdout); // reset colors
}


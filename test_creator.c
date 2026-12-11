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

#define JUNCTION_BUFFER_SIZE 8192

#define PROGRAM_NAME "galapagrader_test_creator"
#define PROGRAM_HEADER "[galapagrader_test_creator]==> "
#define VERSION "1.0"

static void print_program_header_w_color() {
    printf(COLOR_MAGENTA PROGRAM_HEADER);
}

static void reset_term_color() {
    printf("\033[0m");
    fflush(stdout); // reset colors
}

#define PIPE_WRITE 1
#define PIPE_READ 0

#pragma region Options

typedef struct {
    char c_buffer_override;
    char* test_number; // char* because input will already be a char, why atoi and then go back when not needed?
    char* output_directory;
    char* name;
} TestCreationOptions;

static void free_metadata(TestCreationOptions* meta) {
    free(meta->test_number);
    free(meta->output_directory);
    free(meta->name);
    free(meta);
    // assumes is on stack (no free(meta))
}

static void update_meta_output_directory(TestCreationOptions* meta, char* new_dir) {
    free(meta->output_directory);
    meta->output_directory = new_dir;
}

static TestCreationOptions* init_default_options() {
    TestCreationOptions* output = malloc(sizeof(TestCreationOptions));
    output->test_number = malloc(sizeof(char) * 4);
    snprintf(output->test_number, 4, "%d", rand() % 1000);

    output->output_directory = strdup("./");

    output->name = malloc(sizeof(char) * 13);
    snprintf(output->name, sizeof(char) * 13, "DefaultName%s", output->test_number);

    output->c_buffer_override = 1;
    return output;
}

#pragma endregion

void die(TestCreationOptions* metadata, int exit_code) {
    free_metadata(metadata);
    if (exit_code) {
        fprintf(stderr, PROGRAM_HEADER "Cancelling job...\n");
    }
    exit(exit_code);
}

static TestCreationOptions* parse_cmd_line_args(int* parent_argc, char*** parent_argv) {
    int argc = *parent_argc;
    char** argv = *parent_argv;

    static struct option options[] = {
        {"output-dir", required_argument, NULL, 'o'},
        {"test-number", required_argument, NULL, 't'},
        {"name", required_argument, NULL, 'n'},
        {"c-buffer-override", required_argument, NULL, 'b'},
        {"help", no_argument, NULL, 'h'},
        {"version", no_argument, NULL, 'v'},
        {0,0,0,0}
    };

    TestCreationOptions* ops = init_default_options();

    while (1) {
        int option_index;
        int c = getopt_long(argc, argv, "+o:t:n:b:hv", options, &option_index);
        if (c == -1)
            break;

        char* buf = NULL;
        if (c != 'h' && c != 'v') {
            buf = malloc(sizeof(char) * (strlen(optarg) + 1 /* null term */ ));
            strcpy(buf, optarg);
        }

        switch (c) {
            case 'o':
                free(ops->output_directory);
                ops->output_directory = buf;
                break;
            case 't':
                free(ops->test_number);
                ops->test_number = buf;
                break;
            case 'n':
                free(ops->name);
                ops->name = buf;
                break;
            case 'b':
                char* no = "no";
                if (strcmp(no, buf) == 0) {
                    ops->c_buffer_override = 0;
                }
                free(buf);
                break;
            case 'h':
                printf(
                    COLOR_MAGENTA // color
                    "Usage: %s [-v|--version] [-h|--help] [-o|--output <directory] "
                    "[-t|--test-number <int>] [-n|--name \"<name>\"] [-b|-c-buffer-override <yes/no>] "
                    "./program_name [args]",
                    argv[0]
                    );

                die(ops, 0);
                break;
            case 'v':
                // macro city
                printf(COLOR_MAGENTA PROGRAM_HEADER "version=" VERSION RESET_COLOR "\n");
            default:
                printf("Unrecognized option %s\n", argv[optind]);
                break;
        }
    }

    // stopping point after args has no program therefore no run needed
    if (optind >= argc) {
        fprintf(stderr, "No program to run/test specified. "
                        "Please provide a program name following all program arguments, "
                        "or use -h to get help with using this program."
                        );

        die(ops, 1);
    }

    // optind = starting point of the real program's args
    // modify main()'s argc/argv so that it's just the program we're capturing output of
    *parent_argv += optind;
    *parent_argc = argc - optind;

    return ops;
}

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
void* thread_fd_junction(void* args) {
    junction_args* pipes = args;

    char buf[JUNCTION_BUFFER_SIZE];
    ssize_t nbytes;
    while (
        (
            nbytes = read(pipes->incoming_fd, buf, JUNCTION_BUFFER_SIZE)
        ) > 0) {

        if (write(pipes->fd1, buf, nbytes) != nbytes) {
            perror("Error when writing to fd1");
        };
        if (write(pipes->fd2, buf, nbytes) != nbytes) {
            perror("Error when writing to fd2");
        }
    }

    return NULL;
}

struct StrBundle {
    char* str;
    size_t len;
};

void load_dir_name(TestCreationOptions* meta) {
    struct StrBundle strs[5] = {
        {meta->output_directory, 0},
        {"test_", 0},
        {meta->test_number, 0},
        {"_", 0},
        {meta->name, 0},
    };

    size_t directory_name_size = 1; // null terminator always
    for (int i = 0; i < 5; ++i) {
        strs[i].len = strlen(strs[i].str);
        directory_name_size += strs[i].len;
    }

    char* target_dir = malloc(directory_name_size);
    if (target_dir == NULL) {
        perror("malloc");
        die(meta, -1);
    }
    char* current_pos = target_dir;

    for (int i = 0; i < 5; i++) {
        memcpy(current_pos, strs[i].str, strs[i].len);
        current_pos += strs[i].len;
    }
    *current_pos = '\0';

    update_meta_output_directory(meta, target_dir);
}

typedef struct {
    int stdout_pipe[2];
    int stderr_pipe[2];
    int stdin_pipe[2];
} ProgramPipes;

ProgramPipes* set_up_pipes() {
    ProgramPipes* pipes = malloc(sizeof(ProgramPipes));

    int n_success =
        pipe(pipes->stdin_pipe) +
        pipe(pipes->stdout_pipe) +
        pipe(pipes->stderr_pipe);

    if (n_success != 0) return NULL;

    return pipes;
}

void child_process(int argc, char** argv, TestCreationOptions* ops, ProgramPipes* pipes) {
    close(pipes->stdin_pipe[PIPE_WRITE]);
    close(pipes->stdout_pipe[PIPE_READ]);
    close(pipes->stderr_pipe[PIPE_READ]);

    dup2(pipes->stdin_pipe[PIPE_READ], STDIN_FILENO);
    close(pipes->stdin_pipe[PIPE_READ]);

    dup2(pipes->stdout_pipe[PIPE_WRITE], STDOUT_FILENO);
    close(pipes->stdout_pipe[PIPE_WRITE]);

    dup2(pipes->stderr_pipe[PIPE_WRITE], STDERR_FILENO);
    close(pipes->stderr_pipe[PIPE_WRITE]);

    // This is to get around C programs not outputting their output buffers to pipes in a timely manner.
    // Basically just inserts stdbuf -o0 in front of argv
    // Other languages don't need this apparently?
    char* new_argv[argc + 3];
    if (ops->c_buffer_override == 1) {
        new_argv[0] = "stdbuf";
        new_argv[1] = "-o0";

        int i;
        for (i = 0; i < argc; i++) {
            new_argv[i + 2] = argv[i];
        }

        new_argv[i+2] = NULL;
        argv = new_argv;
    }

    execvp(argv[0], argv);
    perror(PROGRAM_HEADER "execvp (starting subprocess for user program)");
    exit(-1);
}

void write_exit_code(int exit_code) {
    char exit_code_buf[3];
    int exit_code_bytes = snprintf(exit_code_buf, 3, "%d", exit_code);

    int exit_code_fd = open("exit_code", O_WRONLY | O_CREAT, 0700);
    write(exit_code_fd, exit_code_buf, exit_code_bytes);
    close(exit_code_fd);
}

void write_command(int argc, char** argv) {
    int command_fd = open("command", O_WRONLY | O_CREAT, 0700);
    for (int i = 0; i < argc; i++) {
        write(command_fd, argv[i], strlen(argv[i]));
        write(command_fd, " ", 1);
    }
    close(command_fd);
}

void write_name_to_options(TestCreationOptions* ops) {
    char* name = "name=\"";
    int options_fd = open("options", O_WRONLY | O_CREAT, 0700);
    write(options_fd, name, strlen(name));
    write(options_fd, ops->name, strlen(ops->name));
    write(options_fd, "\"\n", 2);
    close(options_fd);
}

int run_and_monitor_program(int argc, char** argv, TestCreationOptions* ops) {
    ProgramPipes* pipes = set_up_pipes();
    if (pipes == NULL) {
        perror("pipe");
        die(ops, -1);
    }

    pid_t pid_main_prog = fork();
    if (pid_main_prog == 0)
        child_process(argc, argv, ops, pipes);

    close(pipes->stdout_pipe[PIPE_WRITE]);
    close(pipes->stderr_pipe[PIPE_WRITE]);
    close(pipes->stdin_pipe[PIPE_READ]);

    // doing this after child process so that child does not run in testing dir
    // (i.e file structure dependencies are ok to use with child process)
    if (chdir(ops->output_directory)) {
        perror(PROGRAM_HEADER "Could not cd to testing directory");
        free(ops->output_directory);
        free_metadata(ops);
        exit(2);
    }

    // make threads to tee stdin, stdout, stderr
    // would break this out to own function but the join process is a bit weird
    junction_args thread_args[3];
    int target_fds[3] =        {pipes->stdin_pipe[PIPE_WRITE], STDOUT_FILENO, STDERR_FILENO};
    int incoming_fds[3] = {STDIN_FILENO, pipes->stdout_pipe[PIPE_READ], pipes->stderr_pipe[PIPE_READ]};
    static char* file_names[3] =   {"stdin", "stdout", "stderr"};

    for (int i = 0; i < 3; ++i) {
        thread_args[i].incoming_fd = incoming_fds[i]; // stdin/stdout/stderr is same number
        thread_args[i].fd1 = target_fds[i];
        thread_args[i].fd2 = open(file_names[i], O_WRONLY | O_CREAT, 0700);
        pthread_create(&thread_args[i].tid, NULL, thread_fd_junction, &thread_args[i]);
    }

    int status;
    waitpid(pid_main_prog, &status, 0);
    int exit_code = WEXITSTATUS(status);

    // cancel stdin because this thread is waiting on stdin which will not have a pipe termination
    // also tried to write to stdin myself to avoid cancelling. C does not like that :/
    pthread_cancel(thread_args[STDIN_FILENO].tid);
    for (int i = 0; i < 3; ++i) {
        pthread_join(thread_args[i].tid, NULL);
    }

    close(pipes->stdout_pipe[PIPE_READ]);
    close(pipes->stderr_pipe[PIPE_READ]);
    close(pipes->stdin_pipe[PIPE_WRITE]);

    write_exit_code(exit_code);
    write_command(argc, argv);
    write_name_to_options(ops);

    free(pipes);
    return exit_code;
}

int main(int argc, char** argv) {
    TestCreationOptions* ops = parse_cmd_line_args(&argc, &argv);

    // make output directory FIRST as if this fails there is nowhere to put test results and thus everything
    // past this point is redundant
    load_dir_name(ops);
    if (mkdir(ops->output_directory, 0700)) {
        perror(PROGRAM_HEADER "Could not make test output directory");
        die(ops, 2);
    }

    print_program_header_w_color();
    printf("Beginning capture job for %s\n", argv[0]);

    print_program_header_w_color();
    if (argc == 1) {
        printf("<No arguments provided>\n");
    }
    else {
        printf("Using arguments [[ ");
        for (int i = argc + 1; i < argc; ++i) {
            printf("%s ", argv[i]);
        }
        printf("]]\n");
    }

    print_program_header_w_color();
    if (ops->c_buffer_override) {
        printf("Hint: If you're not running a C-compiled program and don't see expected output here, "
            "run this program with the flag '-b no' to disable C-specific pipe buffering fixes, which can interfere "
            "with the stdout of programs written in languages other than C.\n");
    }
    else {
        printf("Hint: If you're running a C-compiled program and expecting output here, "
            "run this program with the flag '-b yes' to disable C pipe buffering (which prevents stdout content from "
            "immediately printing to the console).\n");
    }

    reset_term_color();

    int exit_code = run_and_monitor_program(argc, argv, ops);

    print_program_header_w_color();
    printf("Finished test creation with a captured exit code of %d. Test information saved to %s\n",
        exit_code, ops->output_directory);
    reset_term_color();

    die(ops, 0);
}


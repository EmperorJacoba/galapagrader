#include <unistd.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#define VERSION "1.0"

#define TEST_DIRECTORY_ID "test_"

typedef enum {
    YES,
    NO,
    DUE_DATE,
    PUBLISH
} Visibility;

typedef struct {
    int timeout;
    int time_low;
    int time_high;
    char strict;
    char* success_text;
    char* failure_text;
    char display_diff;
    char display_stdout;
    int value;
    char* name;
    char exit_code;
} TestCreationOptions;

typedef struct {
    char* submission_dir;
    char* result_dir;
    char display_results;
} ProgramOptions;

void free_program_options(ProgramOptions* prog) {
    free(prog->submission_dir);
    free(prog->result_dir);
    free(prog);
}

ProgramOptions* init_default_program_options() {
    ProgramOptions* prog = malloc(sizeof(ProgramOptions));

    prog->submission_dir = strdup("/autograder/submission");
    prog->result_dir = strdup("/autograder/results");
    prog->display_results = 0;

    return prog;
}

ProgramOptions* parse_cmd_line_args(int argc, char** argv) {
    static struct option options[] = {
        {"submission-dir", required_argument, NULL, 's'},
        {"result-dir", required_argument, NULL, 'o'},
        {"display-results", no_argument, NULL, 'd'},
        {"help", no_argument, NULL, 'h'},
        {0,0,0,0}
    };

    ProgramOptions* prog = init_default_program_options();

    while (1) {
        int option_index;
        int c = getopt_long(argc, argv, "s:o:dh", options, &option_index);
        if (c == -1)
            break;

        char* buf = NULL;
        if (c != 'h' && c != 'v' && optarg != NULL) {
            buf = malloc(sizeof(char) * (strlen(optarg) + 1 /* null term */ ));
            strcpy(buf, optarg);
        }

        switch (c) {
            case 's':
                free(prog->submission_dir);
                prog->submission_dir = buf;
                break;
            case 'o':
                free(prog->result_dir);
                prog->result_dir = buf;
                break;
            case 'd':
                prog->display_results = 1;
                break;
            case 'h':
                printf("%s [-s|--submission-dir </your/student/code/directory>] "
                       "[-o|--result-dir </your/results/directory>] [-d|--display-results] [-h|--help]\n",
                       argv[0]);
                free_program_options(prog);
                exit(0);
            case 'v':
                printf("version=" VERSION "\n");
                free_program_options(prog);
                exit(0);
            default:
                free_program_options(prog);
                exit(1);
        }
    }

    return prog;
}

char** get_test_directories(char* directory) {
    DIR* dir = opendir(directory);
    if (dir == NULL) {
        perror("Could not open target directory (opendir)");
        return NULL;
    }

    struct dirent *dp;

    // need dynamic array of strings here, 4 is a good starting point imo
    int dir_capacity = 4;
    int current_dir_pos = 0;
    char** found_directories = malloc(sizeof(char*) * dir_capacity);
    if (found_directories == NULL) {
        perror("malloc");
        return NULL;
    }

    // iterate through all dirs to find test ones
    while ((dp = readdir(dir)) != NULL) {
        // note: if this ever needs to be ported to not linux (ew), this will need to be changed
        // dp->d_type is not supported on all systems for some reason
        if (dp->d_type != DT_DIR) continue;

        // find "test_" in directory, which signals test directory
        if (strstr(dp->d_name, TEST_DIRECTORY_ID) != NULL) {
            found_directories[current_dir_pos] = strdup(dp->d_name);
            current_dir_pos++;

            // simple way to expand dir capacity
            if (dir_capacity == current_dir_pos) {
                dir_capacity *= 2;
                found_directories = realloc(found_directories, sizeof(char*) * dir_capacity);
                if (found_directories == NULL) {
                    perror("realloc");
                    free(found_directories);
                    return NULL;
                }
            }
        }
    }

    if (!current_dir_pos) {
        printf("No test directories found. Exiting...\n");
        return NULL;
    }

    found_directories[current_dir_pos] = NULL;

    return found_directories;
}

int main(int argc, char** argv) {
    ProgramOptions* ops = parse_cmd_line_args(argc, argv);

    char** target_test_directories;
    if ((target_test_directories = get_test_directories(ops->submission_dir)) == NULL) {
        free_program_options(ops);
        return 1;
    }

    char* td = target_test_directories[0];
    int current_td = 0;
    while (td != NULL) {
        printf("%s\n", td);
        current_td++;
        td = target_test_directories[current_td];
    }

    // run pretest.sh here




    free_program_options(ops);
}
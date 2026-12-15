#include <unistd.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <pthread.h>

#define VERSION "1.0"

#define TEST_DIRECTORY_ID "test_"
#define PRETEST_NAME "pretest.sh"
#define POSTTEST_NAME "posttest.sh"
#define ENVIRONMENT_NAME "environment"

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

typedef struct {
    TestCreationOptions* creation_options;
    pthread_t tid;
    pthread_barrier_t barrier;

    pid_t child_process_id;
} RunnerThreadPackage;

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

typedef struct {
    int dir_count;
    char pretest_exists;
    char posttest_exists;
    char environment_exists;
} TestDirectoryInformation;

typedef struct {
    char** found_test_directories;
    int dir_capacity;
    int current_dir_pos;
} WorkingDirectoryData;

WorkingDirectoryData* init_dir_data() {
    // need dynamic array of strings here, 4 is a good starting point imo
    int starting_dir_capacity = 4;
    char** directory_buf = malloc(sizeof(char*) * starting_dir_capacity);
    WorkingDirectoryData* out;

    // check both mallocs at once here for simplicity
    if (
        directory_buf == NULL ||
        (out = malloc(sizeof(WorkingDirectoryData))) == NULL
        )
    {
        perror("malloc");
        return NULL;
    }

    out->dir_capacity = starting_dir_capacity;
    out->current_dir_pos = 0;
    out->found_test_directories = directory_buf;
    return out;
}

int check_for_test_directory(char* dir_name, WorkingDirectoryData* dir_data) {
    // find "test_" in directory, which signals test directory
    if (strstr(dir_name, TEST_DIRECTORY_ID) != NULL) {
        // strdup because origin of dir_name is not guaranteed to be exclusively allocated to us
        dir_data->found_test_directories[dir_data->current_dir_pos] = strdup(dir_name);
        dir_data->current_dir_pos++;

        // simple way to expand dir capacity
        if (dir_data->dir_capacity == dir_data->current_dir_pos) {
            dir_data->dir_capacity *= 2;
            dir_data->found_test_directories = realloc(dir_data->found_test_directories, sizeof(char*) * dir_data->dir_capacity);
            if (dir_data->found_test_directories == NULL) {
                perror("realloc");
                free(dir_data->found_test_directories);
                return 1;
            }
        }
    }
    return 0;
}

char** get_test_directories(char* directory, TestDirectoryInformation* directory_information) {
    DIR* dir = opendir(directory);
    if (dir == NULL) {
        perror("Could not open target directory (opendir)");
        return NULL;
    }

    struct dirent *dp;

    WorkingDirectoryData* dir_data = init_dir_data();

    // iterate through directory files to find
    // a) pretest.sh
    // b) posttest.sh
    // c) environment/
    // d) all directories with the name test_*.
    // these are all checked for here to avoid reiterating over the test package. we're already here, might as well
    // check for all of it!
    while ((dp = readdir(dir)) != NULL) {
        // note: if this ever needs to be ported to not linux (ew), this will need to be changed
        // dp->d_type is not supported on all systems for some reason

        if (dp->d_type == DT_REG) {
            if (strcmp(dp->d_name, PRETEST_NAME) == 0) {
                directory_information->pretest_exists = 1;
            }
            else if (strcmp(dp->d_name, POSTTEST_NAME) == 0) {
                directory_information->posttest_exists = 1;
            }
        }

        if (dp->d_type == DT_DIR) {
            // check to see if environment dir exists before checking for substring
            if (strcmp(dp->d_name, ENVIRONMENT_NAME) == 0) {
                directory_information->environment_exists = 1;
            }
            else if (check_for_test_directory(dp->d_name, dir_data) != 0) {
                free(dir_data);
                return NULL;
            }
        }
    }

    if (!dir_data->current_dir_pos) {
        printf("No test directories found. Exiting...\n");
        return NULL;
    }

    if (directory_information != NULL) {
        directory_information->dir_count = dir_data->current_dir_pos;
    }

    char** ret = dir_data->found_test_directories;
    free(dir_data);

    return ret;
}

// arg should be char* for target_directory
void* run_shell_script(void* args) {
    char* target_directory = args;
}

void* runner_thread(void* args) {
    RunnerThreadPackage* pack = args;

    // use runuser -u student
}

int main(int argc, char** argv) {
    ProgramOptions* ops = parse_cmd_line_args(argc, argv);

    // run pretest.sh here

    char** target_test_directories;
    TestDirectoryInformation directory_information;
    if ((target_test_directories = get_test_directories(ops->submission_dir, &directory_information)) == NULL) {
        free_program_options(ops);
        return 1;
    }

    char* tds = target_test_directories[0];
    RunnerThreadPackage threads[test_dir_count];

    pthread_barrier_t bar;
    pthread_barrier_init(&bar, NULL, test_dir_count + 1); // all runner threads + main thread

    for (int i = 0; i < test_dir_count; ++i) {
        threads[i].creation_options = malloc(sizeof(TestCreationOptions));
        threads[i].barrier = bar;
        pthread_create(&threads[i].tid, NULL, runner_thread, &threads[i]);
    }






    free(target_test_directories);
    free_program_options(ops);
}
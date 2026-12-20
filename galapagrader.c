#include <ctype.h>
#include <unistd.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <pwd.h>
#include <time.h>

#include "junction.h"
#include "pipe_package.h"

#define VERSION "1.0"

#define TEST_DIRECTORY_ID "test_"
#define PRETEST_NAME "pretest.sh"
#define POSTTEST_NAME "posttest.sh"
#define ENVIRONMENT_NAME "environment"

#define NO_PTS_ASSIGNED (-1)
#define DEFAULT_GROUP_ID (0)

#define STUDENT_PROGRAM_STDOUT_NAME "__student_stdout"
#define STUDENT_PROGRAM_STDERR_NAME "__student_stderr"
#define TESTER_EXTRA_SH_STDOUT_ERR_NAME "__tester_extra_std"
#define TESTER_PRETEST_SH_STDOUT_ERR_NAME "__pretest_sh_std"

#define TEST_PACKAGE "package/"

int local_runthrough = 0;

static struct passwd* student_user;

typedef enum {
    SH_RUN_FAILURE = -1,
    SH_EXIT_FAILURE = 0,
    SH_EXIT_STATUS = 1,
    SH_OK = 2
} BashScriptRunStatus;

int run_bash_script(char* script_name) {
    // use simple shell here b/c
    int err = system(script_name);
    if (err == -1) {
        fprintf(stderr, "%s failed to run.", script_name);
        return SH_RUN_FAILURE;
    }

    if (!WIFEXITED(err)) {
        fprintf(stderr, "%s failed to exit correctly; may have encountered an error or have been terminated.", script_name);
        return SH_EXIT_FAILURE;
    }

    if (WEXITSTATUS(err) != 0) {
        fprintf(stderr,"\nThe exit status of the test setup script '%s' was not 0.\n", script_name);
        return SH_EXIT_STATUS;
    }
    return SH_OK;
}

char* get_last_child_dir_name(char* dir) {
    // want to get dir name for unique environment names as this is guaranteed to be unique
    // this WILL have a / because of how the directories are parsed in main()
    size_t t_dir_len = strlen(dir);
    for (size_t i = t_dir_len; i > 0; i--) {
        if (dir[i - 1] == '/') {
            return dir + i;
            break;
        }
    }
    return NULL;
}

// src with trailing slash is required because the source file is interpolated as "%s*" which should expand to "the/directory/*"
int copy_directory(char* src_with_trailing_slash, char* dest) {
    // on a time crunch & the code i have found for natively copying a directory is insanely long & resource intensive
    // thus use unix default cp command
    const char cp_command[] = "cp -r '%s'* %s";
    // max len possible command = path maximums for two paths + the size of the command itself
    long command_max_size = PATH_MAX * 2 + sizeof(cp_command);
    char env_copy_command_buf[command_max_size];

    snprintf(env_copy_command_buf, command_max_size, cp_command, src_with_trailing_slash, dest);
    return system(env_copy_command_buf);
}

// more convienient on a time crunch to use shell version of this for recursiveness
int remove_directory_recursive(char* directory) {
    // :)
    if (strcmp(directory, "/") == 0) {
        fprintf(stderr,"WOahhhhh, hold on there pardner! We don' delete root directorees 'round these parts\n");
        return -1;
    }
    const char rm_command[] = "rm -rf '%s'";
    long command_max_size = PATH_MAX + sizeof(rm_command);
    char rm_command_buf[command_max_size];

    snprintf(rm_command_buf, command_max_size, rm_command, directory);
    return system(rm_command_buf);
}

int copy_file_contents_to_another(FILE* receiver, FILE* source) {
    if (receiver == NULL || source == NULL) {
        return 1;
    }

    ssize_t source_bytes;
    char buf[DEFAULT_BUFFER_SIZE]; // 8192
    while ((source_bytes = fread(buf, 1, sizeof(buf), source)) > 0) {
        size_t dest_bytes = fwrite(buf, 1, source_bytes, receiver);
        if (dest_bytes < source_bytes) {
            perror("Error when copying file contents (copy_file_contents_to_another)");
            return 1;
        }
    }
    return 0;
}

typedef enum {
    OK,
    NO_COMMAND,
    BAD_OPTIONS,
    BAD_TEST_DIR_NAME,
    SYSTEM_ERROR
} TestThreadError;

typedef enum {
    YES,
    NO,
    DUE_DATE,
    PUBLISH
} Visibility;

char* visibility_to_str(Visibility vis) {
    switch (vis) {
        case NO:
            return "hidden";
        case DUE_DATE:
            return "after_due_date";
        case PUBLISH:
            return "after_published";
        default:
        case YES:
            return "visible";
    }
}

typedef enum {
    INVALID,        // sentinel to avoid invalid tokens
    TIMEOUT,        // testing flag
    TIME_HIGH,      // testing flag
    STRICT,         // testing flag
    VISIBLE,        // gradescope results flag
    SUCCESS_TEXT,   // gradescope results flag
    FAILURE_TEXT,   // gradescope results flag
    DISPLAY_DIFF,   // testing flag (print expected next to actual)
    DISPLAY_STDOUT, // gradescope results flag
    VALUE,          // gradescope results flag
    NAME,           // gradescope results flag
    GROUP,          // testing flag
} OptionIdentifier;

typedef struct {
    char* test_dir_name;

    char* success_text;
    char* failure_text;
    char* name;
    long test_number;

    // Scan group name at first, tokenize it once found (might as well be long because sizeof(*) = sizeof(long)
    union {
        char* group_name;
        long group_id;
    } group;

    int point_value;
    long time_high;
    int timeout;
    Visibility visible;

    char strict;
    char display_diff;
    char display_stdout;
} LoadedTestOptions;

// *test_dir_name must be externally freed! (which it is)
int init_default_test_options(LoadedTestOptions* ops, char* test_dir_name) {
    if (ops == NULL) {
        fprintf(stderr,"Invalid pointer given to initialize default LoadedTestOptions.\n");
        return 1;
    }
    ops->success_text = strdup("Test passed.");
    ops->failure_text = strdup("Test failed.");
    ops->name = strdup("Default Test Name");
    ops->group.group_name = NULL;

    ops->test_dir_name = test_dir_name;

    char* folder_name = get_last_child_dir_name(test_dir_name);

    char dig_found = 0;
    int digit_start = 0;
    while (folder_name[digit_start] != '\0') {
        if (isdigit(folder_name[digit_start])) {
            dig_found = 1;
            break;
        }
        digit_start++;
    }

    if (dig_found == 0) {
        fprintf(stderr, "Directory %s is missing required test number. (no num found)\n", test_dir_name);
        return 1;
    }

    // Anything passed in here is guaranteed to have `test_` as the starting 5 chars.
    // So start here in order to parse the test number.
    char* start_ptr = folder_name + digit_start;
    char* end_ptr = NULL;
    ops->test_number = strtol(start_ptr, &end_ptr, 10);

    if (start_ptr == end_ptr) {
        fprintf(stderr, "Directory %s is missing required test number. (no nums found)\n", test_dir_name);
        return 1;
    }

    ops->point_value = NO_PTS_ASSIGNED;
    ops->timeout = 20000;
    ops->time_high = LONG_MAX;

    ops->strict = 0;
    ops->display_diff = 1;
    ops->display_stdout = 1;
    ops->visible = YES;

    return 0;
}

// does not free the ptr itself!!
void free_test_options(LoadedTestOptions* ops) {
    // note that freeing a nullptr does nothing
    free(ops->success_text);
    free(ops->failure_text);
    free(ops->name);
}

typedef struct {
    LoadedTestOptions* options;
    char* test_directory;
    char* envs_parent_directory;
    long* target_running_group;

    // barrier to sync options -> test start transitionary period (need to know group ids to coordinate execution)
    // mutex and cond to sync test runs -> need to only allow certain groups to run at certain times for the "group" feature
    pthread_t tid;
    char reaped;
    pthread_barrier_t* barrier;
    pthread_mutex_t* tester_mutex;
    pthread_cond_t* tester_cond;

    TestThreadError err;
    int thread_test_passed;
    FILE* printable_stdout;
} RunnerThreadPackage;

typedef struct {
    char* group_name;
    long thread_count;
} GroupNameInfo;

void free_gni_strs(GroupNameInfo* gni, int len) {
    for (int i = DEFAULT_GROUP_ID + 1; i < len; ++i) {
        free(gni[i].group_name);
    }
}

typedef struct {
    char* submission_dir;
    char* result_dir;
    char* tests_dir;
    char* env_dir;
} ProgramOptions;

void free_program_options(ProgramOptions* prog) {
    free(prog->submission_dir);
    free(prog->result_dir);
    free(prog->tests_dir);
    free(prog->env_dir);
    free(prog);
}

ProgramOptions* init_default_program_options() {
    ProgramOptions* prog = malloc(sizeof(ProgramOptions));

    // strs are duped here instead of static so that if the same arg is passed in/processed twice
    // there will be a valid ptr to free
    prog->submission_dir = strdup("/autograder/submission/");
    prog->result_dir = strdup("/autograder/results/");
    prog->env_dir = strdup("/galapagrader/environments/");
    prog->tests_dir = strdup(".");

    return prog;
}

ProgramOptions* parse_cmd_line_args(int argc, char** argv) {
    static struct option options[] = {
        {"submission-dir", required_argument, NULL, 's'},
        {"tests-dir", required_argument, NULL, 't'},
        {"result-dir", required_argument, NULL, 'o'},
        {"environment-dir", required_argument, NULL, 'e'},
        {"display-results", no_argument, NULL, 'd'},
        {"help", no_argument, NULL, 'h'},
        {"version", no_argument, NULL, 'v'},
        {0,0,0,0}
    };

    ProgramOptions* prog = init_default_program_options();
    if (prog == NULL) {
        perror("malloc (parsing cmd line)");
        return NULL;
    }

    while (1) {
        int option_index;
        int c = getopt_long(argc, argv, "s:o:t:e:dhv", options, &option_index);
        if (c == -1)
            break;

        // args = running locally, not on gradescope
        local_runthrough = 1;

        char* buf = NULL;
        size_t optlen = 0;
        if (c != 'h' && c != 'v' && optarg != NULL) {
            optlen = strlen(optarg);
            // +1 for nullterm and +1 if a '/' is needed in directory
            buf = malloc(sizeof(char) * (optlen + 2));
            if (buf == NULL) {
                perror("malloc (getting option buffer)");
                return NULL;
            }
            strcpy(buf, optarg);
        }

        switch (c) {
            case 's':
                free(prog->submission_dir);
                // optlen should be > 0 however this is a sanity check to make sure that optlen-1 does not segfault
                // we need to append / here for wildcard expansion when copying (very volatile, i know -_-)
                if (optlen > 0 && buf[optlen - 1] != '/') {
                    buf[optlen] = '/';
                    buf[optlen + 1] = '\0';
                }
                prog->submission_dir = buf;
                break;
            case 'o':
                free(prog->result_dir);
                prog->result_dir = buf;
                break;
            case 't':
                free(prog->tests_dir);
                prog->tests_dir = buf;
                break;
            case 'e':
                free(prog->env_dir);
                prog->env_dir = buf;
                break;
            case 'h':
                printf("%s [-s|--submission-dir </your/student/code/directory>] "
                       "[-o|--result-dir </your/results/directory>] "
                       "[-t|--tests-dir] "
                       "[-e|--environment-dir] "
                       "[-h|--help] "
                       "[-v|--version]"
                       "\n",
                       argv[0]);
                free_program_options(prog);
                exit(0);
            case 'v':
                printf("version=" VERSION "\n");
                free_program_options(prog);
                exit(0);
            default:
                printf("Unrecognized option: %c\n", c);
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

void init_test_directory_information(TestDirectoryInformation* tdi) {
    tdi->dir_count = 0;
    tdi->pretest_exists = tdi->posttest_exists = tdi->environment_exists = 0;
}

typedef struct {
    char** found_test_directories;
    char* parent_directory;
    size_t parent_directory_len;
    int dir_capacity;
    int current_dir_pos;
} WorkingDirectoryData;

int init_dir_data(WorkingDirectoryData* out, char* parent_directory) {
    if (out == NULL) {
        fprintf(stderr, "Tried to init invalid WorkingDirectoryData*");
        return 1;
    }

    // need dynamic array of strings here, 4 is a good starting point imo
    int const starting_dir_capacity = 4;

    if (
        (out->found_test_directories = malloc(sizeof(char*) * starting_dir_capacity)) == NULL
        )
    {
        perror("malloc");
        return 1;
    }

    out->parent_directory = parent_directory;
    out->parent_directory_len = strlen(parent_directory);
    out->dir_capacity = starting_dir_capacity;
    out->current_dir_pos = 0;

    return 0;
}

int check_for_test_directory(char* dir_name, WorkingDirectoryData* dir_data) {
    // find "test_" in directory, which signals test directory
    if (strstr(dir_name, TEST_DIRECTORY_ID) != NULL) {
        size_t dir_name_len = strlen(dir_name);

        // cat parent so that error messages are more descriptive & cds more precise
        // +2 is for / between parent and null term
        char* directory_w_parent = malloc(dir_data->parent_directory_len + dir_name_len + 2);
        if (directory_w_parent == NULL) {
            perror("malloc");
            return 1;
        }

        memcpy(directory_w_parent, dir_data->parent_directory, dir_data->parent_directory_len);
        directory_w_parent[dir_data->parent_directory_len] = '/';
        memcpy(directory_w_parent + dir_data->parent_directory_len + 1, dir_name, dir_name_len + 1);

        dir_data->found_test_directories[dir_data->current_dir_pos] = directory_w_parent;
        dir_data->current_dir_pos++;

        // simple way to expand dir capacity
        if (dir_data->dir_capacity == dir_data->current_dir_pos) {
            dir_data->dir_capacity *= 2;
            char** new_test_dirs = realloc(dir_data->found_test_directories, sizeof(char*) * dir_data->dir_capacity);
            if (new_test_dirs == NULL) {
                perror("realloc");
                free(dir_data->found_test_directories);
                dir_data->found_test_directories = NULL;
                return 1;
            }
            dir_data->found_test_directories = new_test_dirs;
        }
    }
    return 0;
}

// Gives all test_ named directories with absolute path and other checks about the directory containing tests.
char** get_test_directories(char* directory, TestDirectoryInformation* directory_information) {
    if (directory_information == NULL) {
        fprintf(stderr, "Bad directory information ptr (get_test_directories)");
        return NULL;
    }

    DIR* dir = opendir(directory);
    if (dir == NULL) {
        perror("Could not open target directory (opendir)");
        // can just return here b/c no cleanup needed (nothing happened and the program will abort soon anyway)
        return NULL;
    }

    struct dirent *dp;

    WorkingDirectoryData dir_data;
    if (init_dir_data(&dir_data, directory)) {
        // mem error = no free needed
        dir_data.found_test_directories = NULL;
        goto td_cleanup;
    }

    // iterate through directory files to find
    // a) pretest.sh
    // b) posttest.sh
    // c) environment/
    // d) all directories with the name test_*.
    // these are all checked for here to avoid reiterating over the test package. we're already here, might as well
    // cache our findings!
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
            else if (check_for_test_directory(dp->d_name, &dir_data) != 0) {
                free(dir_data.found_test_directories);
                dir_data.found_test_directories = NULL;
                goto td_cleanup;
            }
        }
    }

    if (!dir_data.current_dir_pos) {
        printf("No test directories found. Exiting...\n");
        free(dir_data.found_test_directories);
        dir_data.found_test_directories = NULL;
        goto td_cleanup;
    }

    directory_information->dir_count = dir_data.current_dir_pos;

    td_cleanup:

    closedir(dir);
    return dir_data.found_test_directories;
}

struct str_to_token {
    char* str;
    OptionIdentifier token;
};

void set_token_in_struct(LoadedTestOptions* ops, OptionIdentifier id, char* str) {
    switch (id) {
        case TIMEOUT:
            // Timeout = 0 is still bad so atoi conversion is not an issue here
            if ((ops->timeout = atoi(str)) == 0) {
                printf("Bad timeout value given: '%s'\n", str);
                ops->timeout = 20000;
            }
            return;
        case TIME_HIGH:
            char* end = NULL;

            if ((ops->time_high = strtol(str, &end, 10)) == 0 || str == end) {
                printf("Bad time_expectation_high given: '%s'\n", str);
                ops->time_high = LONG_MAX;
            }
            return;
        case STRICT:
            if (strcmp(str, "yes") == 0) {
                ops->strict = 1;
            }
            return;
        case VISIBLE:
            if (strcmp(str, "no") == 0) {
                ops->visible = NO;
            }
            else if (strcmp(str, "after_due_date") == 0) {
                ops->visible = DUE_DATE;
            }
            else if (strcmp(str, "after_published") == 0) {
                ops->visible = PUBLISH;
            }
            return;

            case SUCCESS_TEXT:
            free(ops->success_text);
            ops->success_text = strdup(str);
            return;
        case FAILURE_TEXT:
            free(ops->failure_text);
            ops->failure_text = strdup(str);
            return;
        case DISPLAY_DIFF:
            if (strcmp(str, "no") == 0) {
                ops->display_diff = 0;
            }
            return;
        case DISPLAY_STDOUT:
            if (strcmp(str, "no") == 0) {
                ops->display_stdout = 0;
            }
            return;
        case VALUE: { // shut up clang-tidy
            // Use strtol here because 0 is a distinct possibility however we still need to check for errors
            char* check = NULL;
            ops->point_value = (int)strtol(str, &check, 10);
            if (*check != '\0' || ops->point_value < 0) {
                printf("Bad point value given: '%s'\n", str);
            }
            return;
        }
        case NAME:
            free(ops->name);
            ops->name = strdup(str);
            return;
        case GROUP:
            // No tokens assigned yet, id is NULL aka NO_GROUP
            // If this happens then group has been assigned. Prevent a memory leak with this if group assigned 2+ times
            if (ops->group.group_name != NULL) {
                free(ops->group.group_name);
            }
            ops->group.group_name = strdup(str);
            return;
        default:
            printf("Unrecognized processed token: %d\n", id);
    }
}

OptionIdentifier id_token(char* token) {
    static struct str_to_token tokens[] = {
        {"timeout", TIMEOUT},
        {"time_expectation_high", TIME_HIGH},
        {"strict", STRICT},
        {"visible", VISIBLE},
        {"success_text", SUCCESS_TEXT},
        {"failure_text", FAILURE_TEXT},
        {"display_diff", DISPLAY_DIFF},
        {"display_stdout", DISPLAY_STDOUT},
        {"value", VALUE},
        {"group", GROUP},
        {"name", NAME},
    };
    const size_t count = sizeof(tokens) / sizeof(tokens[0]);

    for (int i = 0; i < count; i++) {
        if (strcmp(tokens[i].str, token) == 0) {
            return tokens[i].token;
        }
    }
    return INVALID;
}

void parse_test_options(LoadedTestOptions* ops, FILE* file_buffer) {
    // need to read line by line and easiest way to do this was with FILE*

    char* line_buf = NULL;
    size_t size = 0;
    ssize_t nread;
    long line_number = 1;

    while ((nread = getline(&line_buf, &size, file_buffer)) != -1) {
        for (int i = 0; i < nread; i++) {
            if (line_buf[i] != '=') {
                continue;
            }
            // for token parsing, make key null terminated string
            line_buf[i] = '\0';

            // quick way to remove newline chars
            // linux/win check, mac check
            // linux more common so that will likely short circuit in most cases
            if (line_buf[nread-1] == '\n' || line_buf[nread-1] == '\r') {
                // if the file was made on a windows machine
                if (line_buf[nread-2] == '\r') {
                    line_buf[nread-2] = '\0';
                }
                else {
                    line_buf[nread-1] = '\0';
                }
            }

            OptionIdentifier token = id_token(line_buf);

            if (token == INVALID) {
                fprintf(stderr,"Unrecognized identifier at line %ld of %s: '%s'\n", line_number, ops->test_dir_name, line_buf);
            }
            else {
                set_token_in_struct(ops, token, &line_buf[i+1]);
            }

            break;
        }

        line_number++;
    }

    // docs say to free here for getline usage
    free(line_buf);
}

// Assumes sizeof(pathbuf) = PATH_MAX.
// If the path max length is ever an issue that is NOT my fault. name your directories more efficiently next time :p
void cat_path_into_buffer(char* pathbuf, char* directory, char* file) {
    snprintf(pathbuf, PATH_MAX, "%s/%s", directory, file);
}

void exec_student_test(char* command) {
    // https://stackoverflow.com/a/1511860 (remove need for path parsing nonsense)
    // add runuser on top
    if (!local_runthrough) {
        execlp("runuser", "runuser", "-u", "student", "--", "/bin/sh", "-c", command, NULL);
    }
    else {
        // this is so that you don't have to run this as root (runuser requires root perms)
        // if you've put in ANY cmd line args this will trigger because you don't need them in Gradescope
        execlp("/bin/sh", "/bin/sh", "-c", command, NULL);
    }
    fprintf(stderr, "Problem executing command %s with execl", command);
    perror("");
    _exit(-1);
}

typedef struct {
    long timeout;
    long time_high;
    pid_t pid;
} ThreadMonitoringArgs;

// arg = ThreadMonitoringArgs
void* student_proc_monitor_thread(void* arg) {
    ThreadMonitoringArgs* monitoring = arg;

    // my rationale for this: if there is no time high, then time high is automatically
    // greater than timeout so this kicks in. if there is, but it's greater than timeout,
    // then it's a garbage value and we can just ignore it.
    if (monitoring->time_high > monitoring->timeout) {
        monitoring->time_high = monitoring->timeout;
    }

    struct timespec inbetween_check_cycle_wait = {
        .tv_sec = 0, .tv_nsec = 10 * 1000000 // wait 10 ms between checks to avoid checking too often (means timeout/time_high has a res of 10ms but don't tell anyone that teehee)
    };

    char pathbuf[64];
    snprintf(pathbuf, sizeof(pathbuf), "/proc/%d/stat", monitoring->pid);

    double d_timeout = (double)monitoring->timeout / 1000.0;
    double d_time_high = (double)monitoring->time_high / 1000.0;

    // utime and stime measure CPU time which is the most relevant for this specific case
    unsigned long utime = 0, stime = 0;
    while (1) {
        // reading is expensive, yes, but it doubles as a validity check
        pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
        FILE* pid_stat_fp = fopen(pathbuf, "r");
        if (pid_stat_fp == NULL) {
            // lmao the process already finished so our work here is done
            return NULL;
        }

        // skip some funkier ids in /proc/id/stat (no i will not pretend to understand this fully)
        fscanf(pid_stat_fp, "%*d (%*[^)]) ");

        // Skip fields 3 through 13 in /proc/id/stat to reach field 14 (utime) and 15 (stime)
        if (fscanf(pid_stat_fp, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &utime, &stime) != 2) {
            // if we get here then the process was reaped inbetween fopen and reading
            fclose(pid_stat_fp);
            return NULL;
        }

        double total_cpu_time = (double)(utime+stime) / (double)sysconf(_SC_CLK_TCK);

        if (total_cpu_time >= d_timeout) {
            monitoring->timeout = -1;

            if (kill(monitoring->pid, SIGKILL) != 0) {
                fprintf(stderr, "Failed to kill timed out program with pid %d.\n", monitoring->pid);
                perror("");
            }

            fclose(pid_stat_fp);
            pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL);
            return NULL;
        }

        if (monitoring->time_high != -1 && total_cpu_time >= d_time_high) {
            monitoring->time_high = -1;
        }

        // In case fscanf isn't able to read this before the pid closes, then we need to check this next
        // cycle. Obviously we aren't going to have 9 quintillion cpu cycles so I think this is a good sentinel.
        fclose(pid_stat_fp);

        pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL);

        // wait here to avoid checking too often and blocking up all the other threads
        nanosleep(&inbetween_check_cycle_wait, NULL);
    }
}

// 1 if no match, 0 if match
int compare_two_files(FILE* file_expected, FILE* file_actual, int strict) {
    if (file_expected == NULL) {
        return 0;
    }

    if (file_actual == NULL) {
        return 1;
    }

    char* e_line = NULL, *a_line = NULL;
    size_t e_bytes = 0, a_bytes = 0;

    int ret = 0;
    while (1) {
        ssize_t len_e = getline(&e_line, &e_bytes, file_expected);
        ssize_t len_a = getline(&a_line, &a_bytes, file_actual);

        // both are done at same time means they are the same
        if (len_a == -1 && len_e == -1) break;
        if (len_a == -1 || len_e == -1) {
            ret = 1;
            break;
        }

        char* e_ptr = e_line, *a_ptr = a_line;
        while (1) {
            // not strict means we don't care about spaces
            while (!strict && isspace((unsigned char)*e_ptr)) {
                e_ptr++;
            }
            while (!strict && isspace((unsigned char)*a_ptr)) {
                a_ptr++;
            }

            if (*a_ptr == '\0' || *e_ptr == '\0') {
                // one line hit \0 but the other didn't
                if (*a_ptr != *e_ptr) {
                    ret = 1;
                }
                break;
            }

            char a, e;

            // not strict also means we don't care about capitalization
            if (strict) {
                a = *a_ptr;
                e = *e_ptr;
            }
            else {
                a = tolower((unsigned char)*a_ptr);
                e = tolower((unsigned char)*e_ptr);
            }
            if (a != e) {
                ret = 1;
                break;
            }

            a_ptr++;
            e_ptr++;
        }

        if (ret) break;
    }
    free(e_line);
    free(a_line);
    return ret;
}

struct error_active {
    char active;
    const char* text;
};

void* runner_thread(void* args) {
    RunnerThreadPackage* pack = args;
    LoadedTestOptions* ops = pack->options;
    FILE* command_file;
    FILE* options_file;


    char pathbuf[PATH_MAX];
    cat_path_into_buffer(pathbuf, pack->test_directory, "command");

    // check command first as we really shouldn't waste time on a test if nothing is there
    if ((command_file = fopen(pathbuf, "r")) == NULL) {
        pack->err = NO_COMMAND;
        pthread_barrier_wait(pack->barrier);
        return NULL;
    }

    // get command content now so that we can weed out problems parsing command now
    char* command_txt = NULL;

    // using fopen because line buffering is more convenient here
    size_t size = 0;
    ssize_t command_len = getline(&command_txt, &size, command_file);

    if (command_len == -1) {
        fprintf(stderr, "Problem parsing command in test directory '%s'", pack->test_directory);
        pack->err = NO_COMMAND;
        fclose(command_file);
        free(command_txt);
        pthread_barrier_wait(pack->barrier);
        return NULL;
    }

    fclose(command_file);

    if (init_default_test_options(pack->options, pack->test_directory) == 1) {
        pack->err = BAD_TEST_DIR_NAME;
        pthread_barrier_wait(pack->barrier);
        return NULL;
    }

    cat_path_into_buffer(pathbuf, pack->test_directory, "options");

    // no options = skip parse options
    if ((options_file = fopen(pathbuf, "r")) != NULL) {
        parse_test_options(ops, options_file);
        fclose(options_file);
    }

    pthread_barrier_wait(pack->barrier);

    pthread_mutex_lock(pack->tester_mutex);

    // wait FIRST because group id will still be the ptr string here at first
    // we need to make sure the main thread has directed us to run our tests
    while (*(pack->target_running_group) != ops->group.group_id) {
        pthread_cond_wait(pack->tester_cond, pack->tester_mutex);
    }

    pthread_mutex_unlock(pack->tester_mutex);

    cat_path_into_buffer(pathbuf, pack->envs_parent_directory, get_last_child_dir_name(pack->test_directory));

    // dup this here for clarity and so we can clean up this directory later
    char* env_working_directory = strdup(pathbuf);

    if (access(env_working_directory, F_OK) == 0) {
        if (remove_directory_recursive(env_working_directory)) {
            fprintf(stderr, "There was an error cleaning up a previous instance of the environment directory for %s", pack->test_directory);
            free(env_working_directory);
            pthread_barrier_wait(pack->barrier);
            return NULL;
        }
    }
    if (mkdir(env_working_directory, 0700) == -1) {
        fprintf(stderr, "Could not make environment directory for %s\n", pack->test_directory);
        perror("");
        free(env_working_directory);
        pthread_barrier_wait(pack->barrier);
        return NULL;
    }

    if (!local_runthrough && chown(env_working_directory, student_user->pw_uid, -1) == -1) {
        fprintf(stderr, "Could not give access rights to the student for environment directory %s", env_working_directory);
        perror("");
        free(env_working_directory);
        pthread_barrier_wait(pack->barrier);
        return NULL;
    }

    copy_directory("environment/", env_working_directory);

    // if user provided a test package, copy all the files now
    cat_path_into_buffer(pathbuf, pack->test_directory, TEST_PACKAGE);
    if (access(pathbuf, F_OK) == 0) {
        copy_directory(pathbuf, env_working_directory);
    }

    // must give student ownership of files so that they may interact with/run them
    if (!local_runthrough) {
        char command_template[] = "cd %s; chown student *";
        int command_size = sizeof(command_template) + strlen(env_working_directory);
        char command_real[command_size];
        snprintf(command_real, command_size, command_template, env_working_directory);
        system(command_real);
    }
    // note that this only copies THIS thread and not all the other ones running (thank god...)
    pid_t child_id = fork();

    if (child_id == -1) {
        fprintf(stderr, "Could not fork into student process for test %s\n", pack->test_directory);
        perror("");
        pthread_barrier_wait(pack->barrier);
        return NULL;
    }
    if (child_id == 0) {
        cat_path_into_buffer(pathbuf, pack->test_directory, "stdin");

        // do this here because stdin is special in this case (comes from file instead of export)
        // also we don't care about what stdin is all that much atp, we only care about output
        if (access(pathbuf, F_OK) == 0) {
            int stdin_fd = open(pathbuf, O_RDONLY);
            dup2(stdin_fd, STDIN_FILENO);
            close(stdin_fd);
        }

        cat_path_into_buffer(pathbuf, pack->test_directory, STUDENT_PROGRAM_STDOUT_NAME);
        int stdout_fd = open(pathbuf, O_CREAT | O_WRONLY, 0700);

        dup2(stdout_fd, STDOUT_FILENO);
        close(stdout_fd);

        cat_path_into_buffer(pathbuf, pack->test_directory, STUDENT_PROGRAM_STDERR_NAME);
        int stderr_fd = open(pathbuf, O_CREAT | O_WRONLY, 0700);

        dup2(stderr_fd, STDERR_FILENO);
        close(stderr_fd);

        if (chdir(env_working_directory)) {
            fprintf(stderr, "Error changing to environment working directory for test '%s'", pack->test_directory);
            // _exit in child process to avoid flushing duped bufs
            _exit(1);
        }

        exec_student_test(command_txt);
    }
    free(command_txt);

    pthread_t monitor_tid;
    ThreadMonitoringArgs monitoring_args = {
        .timeout = ops->timeout,
        .time_high = ops->time_high,
        .pid = child_id
    };
    pthread_create(&monitor_tid, NULL, student_proc_monitor_thread, &monitoring_args);

    int status = 0;
    waitpid(child_id, &status, 0);

#define TEST_ERR_EXITED 0
#define TEST_ERR_EXITCODE 1
#define TEST_TIMEOUT 2
#define TEST_RUNTIME_OVER 3
#define TEST_FILE_MISMATCH 4
    struct error_active errors[] = {
        {0, "Program did not exit normally."},
        {0, "Exit code did not match expected exit code"},
        {0, "Program timed out."},
        {0, "Program did not meet runtime expectation."},
        {0, "Expected stdout/stderr does not match produced stdout/stderr."}
    };

    if (WIFEXITED(status) == 0) {
        // most likely caused by a timeout, however if bash fails to catch the segfault then
        // maybe it could fail that way?
        pack->thread_test_passed = 0;
        errors[TEST_ERR_EXITED].active = 1;
    }

    cat_path_into_buffer(pathbuf, pack->test_directory, "exit_code");
    if (errors[TEST_ERR_EXITED].active == 0 && access(pathbuf, F_OK) == 0) {
        FILE* exit_file = fopen(pathbuf, "r");

        int exit_code;
        if (fscanf(exit_file, "%d", &exit_code) != 1) {
            fprintf(stderr, "Invalid exit code read. Setting exit code check for test %s to match 0.", pack->test_directory);
            exit_code = 0;
        }
        else if (exit_code != WEXITSTATUS(status)) {
            pack->thread_test_passed = 0;
            errors[TEST_ERR_EXITCODE].active = 1;
        }
        fclose(exit_file);
    }

    pthread_cancel(monitor_tid);
    pthread_join(monitor_tid, NULL);

    // -1 means that it exceeded this.
    if (monitoring_args.timeout == -1) {
        pack->thread_test_passed = 0;
        errors[TEST_TIMEOUT].active = 1;
    }
    else if (monitoring_args.time_high == -1) {
        pack->thread_test_passed = 0;
        errors[TEST_RUNTIME_OVER].active = 1;
    }

    cat_path_into_buffer(pathbuf, pack->test_directory, "stderr");
    FILE* expected_stderr = fopen(pathbuf, "r");
    cat_path_into_buffer(pathbuf, pack->test_directory, STUDENT_PROGRAM_STDERR_NAME);
    FILE* real_stderr = fopen(pathbuf, "r");

    cat_path_into_buffer(pathbuf, pack->test_directory, "stdout");
    FILE* expected_stdout = fopen(pathbuf, "r");
    cat_path_into_buffer(pathbuf, pack->test_directory, STUDENT_PROGRAM_STDOUT_NAME);
    FILE* real_stdout = fopen(pathbuf, "r+"); // r+ because we are going to add to this later

    int stderr_comp = compare_two_files(expected_stderr, real_stderr, ops->strict);
    int stdout_comp = compare_two_files(expected_stdout, real_stdout, ops->strict);

    if (
        real_stdout != NULL &&
        real_stderr != NULL &&
        fseek(real_stdout, 0L, SEEK_END) == 0 &&
        fseek(real_stderr, 0L, SEEK_SET) == 0
        )
    {
        fprintf(real_stdout, "\n-----STDERR-----\n");
        copy_file_contents_to_another(real_stdout, real_stderr);
    }
    if (real_stderr != NULL) fclose(real_stderr);

    cat_path_into_buffer(pathbuf, pack->test_directory, "extra.sh");
    if (access(pathbuf, F_OK) == 0) {
        // we want to run this in environment/ but keep the main process here
        // put log in file in environment for us to pick up later
        char extra_cmd_template[] = "cd '%s'; bash '%s' > " TESTER_EXTRA_SH_STDOUT_ERR_NAME " 2>&1";
        long command_size = (long)strlen(env_working_directory) + sizeof(extra_cmd_template);
        char real_command_buf[command_size];
        snprintf(real_command_buf, command_size, extra_cmd_template, env_working_directory, pathbuf);

        if (run_bash_script(real_command_buf) != SH_OK) {
            pack->thread_test_passed = 0;
        }

        cat_path_into_buffer(pathbuf, env_working_directory, TESTER_EXTRA_SH_STDOUT_ERR_NAME);
        FILE* script_log;
        if ((script_log = fopen(pathbuf, "r")) != NULL) {
            fprintf(real_stdout, "\n-----CUSTOM TESTS (extra.sh)-----\n");
            copy_file_contents_to_another(real_stdout, script_log);
            fclose(script_log);
        }
    }

    if (stderr_comp + stdout_comp != 0) {
        pack->thread_test_passed = 0;
        errors[TEST_FILE_MISMATCH].active = 1;

        if (ops->display_diff) {
            if (expected_stdout != NULL && fseek(expected_stdout, 0L, SEEK_SET) == 0) {
                fprintf(real_stdout, "\n-----EXPECTED STDOUT-----\n");
                copy_file_contents_to_another(real_stdout, expected_stdout);
            }
            if (expected_stderr != NULL && fseek(expected_stderr, 0L, SEEK_SET) == 0) {
                fprintf(real_stdout, "\n-----EXPECTED STDERR-----\n");
                copy_file_contents_to_another(real_stdout, expected_stderr);
            }
        }

        if (ops->display_stdout) {
            cat_path_into_buffer(pathbuf, pack->test_directory, STUDENT_PROGRAM_STDOUT_NAME);

            fclose(real_stdout);
            real_stdout = fopen(pathbuf, "w"); // w this time so that the student can't see their results, but can still see feedback
        }

        fprintf(real_stdout, "\n-----GENERAL FEEDBACK-----\n");
        for (int i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
            if (errors[i].active) {
                fprintf(real_stdout, "%s\n", errors[i].text);
            }
        }
    }

    if (expected_stderr != NULL) fclose(expected_stderr);
    if (expected_stdout != NULL) fclose(expected_stdout);
    pack->printable_stdout = real_stdout;

    if (remove_directory_recursive(env_working_directory)) {
        fprintf(stderr, "There was an error cleaning up a "
                        "finished instance of the environment directory for %s", pack->test_directory);
    }

    free(env_working_directory);

    pthread_barrier_wait(pack->barrier);

    return NULL;
}

void cleanup_runner_thread(RunnerThreadPackage* thread_package) {
    if (thread_package->reaped == 1) return;

    // must free here from the main thread to avoid race condition
    if (thread_package->options != NULL) free_test_options(thread_package->options);
    free(thread_package->options);
    thread_package->options = NULL;
    pthread_join(thread_package->tid, NULL);
    thread_package->tid = 0;
    thread_package->reaped = 1;
}

void cleanup_runner_thread_no_options(RunnerThreadPackage* thread_package) {
    if (thread_package->reaped == 1) return;

    pthread_join(thread_package->tid, NULL);
    thread_package->tid = 0;
    thread_package->reaped = 1;
}

// Frees the char*'s in a char** but not the char** itself!
void free_char_doubleptr(char** ptr, int len) {
    for (int i = 0; i < len; ++i) {
        free(ptr[i]);
    }
}

void print_json_field_int(FILE* fp, char* identifier, int value, int comma) {
    fprintf(fp, "\t\t\"%s\": %d%s\n", identifier, value, comma ? "," : "");
}

void print_json_field_str(FILE* fp, char* identifier, char* value, int comma) {
    size_t old_value_len = strlen(value);
    char quotesless_value[old_value_len];
    int nv_pos = 0;
    int i = 0;
    for (i = 0; i < old_value_len; ++i) {
        if (value[i] != '\"') {
            quotesless_value[nv_pos] = value[i];
            nv_pos++;
        }
    }
    quotesless_value[nv_pos] = '\0';
    fprintf(fp, "\t\t\"%s\": \"%s\"%s\n", identifier, quotesless_value, comma ? "," : "");
}

void print_json_field_file(FILE* json_fp, char* identifier, char* value_preceder, FILE* src_fp, int comma) {
    fprintf(json_fp, "\t\t\"%s\": \"%s\\n", identifier, value_preceder);

    unsigned char buf[DEFAULT_BUFFER_SIZE];
    size_t nbytes;

    while ((nbytes = fread(buf, 1, sizeof(buf), src_fp)) > 0) {
        int last_safe_char = 0;

        // essentially only write bytes when it's needed to preserve escape chars
        // note that \n, \r, \b, etc. will get crushed down to their \uXXXX counterparts
        // should still work
        for (int char_pos = 0; char_pos < nbytes; char_pos++) {
            switch (buf[char_pos]) {
                // accounts for \r, \n, and any other trash students write to the term
                // gcc only. sorry!
                case 0 ... 31:
                    fwrite(buf + last_safe_char, 1, char_pos - last_safe_char, json_fp);
                    fprintf(json_fp, "\\u%04x", buf[char_pos]);
                    last_safe_char = char_pos + 1;
                    break;
                case '"':
                    fwrite(buf + last_safe_char, 1, char_pos - last_safe_char, json_fp);
                    fprintf(json_fp, "\\\"");
                    last_safe_char = char_pos + 1;
                    break;
                case '\\':
                    fwrite(buf + last_safe_char, 1, char_pos - last_safe_char, json_fp);
                    last_safe_char = char_pos + 1;
                    fprintf(json_fp, "\\\\");
                    break;
                default:
                    break;
            }
        }

        // write remaining non-replaced bytes
        fwrite(buf + last_safe_char, 1, nbytes - last_safe_char, json_fp);
    }

    fprintf(json_fp, "\"%s\n", comma ? "," : "");
}

void export_pretest_json(FILE* json_fp, int failed) {
    fprintf(json_fp, "\t{\n");

    print_json_field_int(json_fp, "score", 0, 1);
    print_json_field_str(json_fp, "status", failed == 1 ? "failed" : "passed", 1);
    print_json_field_str(json_fp, "name", "Run test setup (pretest.sh)", 1);

    FILE* pretest_output = fopen(TESTER_PRETEST_SH_STDOUT_ERR_NAME, "r");
    print_json_field_file(json_fp, "output", failed ? "Test setup failed." : "Test setup passed.", pretest_output , 0);

    fprintf(json_fp, "\t}");

    // pretest failed = no tests (tests aborted)
    if (failed) {
        fprintf(json_fp, "\n");
    }
    else {
        fprintf(json_fp, ",\n");
    }
}

void export_single_test_json(FILE* json_fp, RunnerThreadPackage* thread_package) {
    LoadedTestOptions* ops = thread_package->options;
    fprintf(json_fp, "\t{\n");

    print_json_field_int(json_fp, "max_score", ops->point_value, 1);

    char* output_header;
    if (!thread_package->thread_test_passed) {
        ops->point_value = 0;
        output_header = ops->failure_text;
    }
    else {
        output_header = ops->success_text;
    }
    print_json_field_int(json_fp, "score", ops->point_value, 1);
    // no max score (partial credit can be implemented here
    // status is determined by point value already
    print_json_field_str(json_fp, "name", ops->name, 1);
    // name format is default

    // possible optimizationn: save test_number as a string instead
    // this did not occur to me when designning this
    //
    // min bytes for a long
    char strintbuf[24];
    snprintf(strintbuf, sizeof(strintbuf), "%ld", ops->test_number);
    print_json_field_str(json_fp, "number", strintbuf, 1);

    // diff options already resolved
    fseek(thread_package->printable_stdout, 0L, SEEK_SET);
    print_json_field_file(json_fp, "output", output_header, thread_package->printable_stdout, 1);

    // we done with it now boys
    fclose(thread_package->printable_stdout);

    // format is default
    // no tags
    print_json_field_str(json_fp, "visibility", visibility_to_str(ops->visible), 0);
    // no extra data

    fprintf(json_fp, "\t}");

}

void correct_thread_pts(RunnerThreadPackage* thread_packs, int num_tests) {

    // fix missing values
    int missing_test_values[num_tests];

    int point_sum = 0;
    int test_values_len = 0;
    for (int i = 0; i < num_tests; ++i) {
        if (thread_packs[i].options == NULL) continue;

        if (thread_packs[i].options->point_value != NO_PTS_ASSIGNED) {
            point_sum += thread_packs[i].options->point_value;
        }
        else {
            missing_test_values[test_values_len] = i;
            test_values_len++;
        }
    }

    int remaining_pts = 100 - point_sum;
    int division = remaining_pts / test_values_len - 1;
    for (int i = 0; i < test_values_len; ++i) {
        int new_pt_val;
        if (remaining_pts > 0) {
            // ceiling division to avoid 0-weighted tests if possible
            new_pt_val = division;
            remaining_pts -= division;
            if (remaining_pts < division) {
                new_pt_val += remaining_pts;
            }
        }
        else {
            new_pt_val = 10;
        }
        thread_packs[missing_test_values[i]].options->point_value = new_pt_val;
    }
}

// Pass -1 into num_tests to signal that pretest.sh failed.
void export_results_json(char* results_dir, RunnerThreadPackage* thread_packs, int num_tests, char pretest_ran) {
    char pathbuf[PATH_MAX];
    cat_path_into_buffer(pathbuf, results_dir, "results.json");

    FILE* json_fp;
    if ((json_fp = fopen(pathbuf, "w")) == NULL) {
        perror("Could not open results.json.");
        return;
    }

    if (num_tests >= 0) correct_thread_pts(thread_packs, num_tests);

    fprintf(json_fp, "{\n");

    // follow along with autograder specs output format!
    //
    // score will be calculated via individual tests
    // execution time at a later point?
    // no holistic output needed
    // output format is default, not needed
    // test output format is text, not needed
    // test name format is text, not needed
    // visibility is controlled by individual tests
    // stdout visibility is controlled by galapagrader
    // no extra data needed

    // open tests list
    fprintf(json_fp, "\t\"tests\":\n\t[\n");

    if (pretest_ran) {
        // will take care of comma
        export_pretest_json(json_fp, num_tests == -1);
    }

    for (int i = 0; i < num_tests; i++) {
        if (thread_packs[i].options == NULL) continue;

        // will NOT take care of comma\n, because it doesn't know if it's the last test in the chain or not
        export_single_test_json(json_fp, &thread_packs[i]);
        if (i != num_tests - 1) fprintf(json_fp, ",");
        fprintf(json_fp, "\n");
    }

    // close tests list
    fprintf(json_fp, "\t]\n");

    // no leaderboard (what even is that anyway? some corny ahh feature lolol)
    fprintf(json_fp, "}\n");
    fclose(json_fp);
}

void export_results_system_error(char* results_dir, char* details) {
    FILE* json_fp;

    char pathbuf[PATH_MAX];
    cat_path_into_buffer(pathbuf, results_dir, "results.json");

    if ((json_fp = fopen(pathbuf, "w")) == NULL) {
        perror("Could not open results.json.");
        return;
    }
    fprintf(json_fp, "{\n");

    fprintf(json_fp, "\"output\": The autograder has failed. Failure information: '%s'\n", details);
    fprintf(json_fp, "}\n");

}

int main(int argc, char** argv) {
    // not thread-safe so just do it here and have a global variable for simplicity
    student_user = getpwnam("student");
    if (student_user == NULL) {
        fprintf(stderr, "WARNING: The user 'student' does not exist. If you are running this program default (no arguments), this program will crash.\n");
    }
    ProgramOptions* ops = parse_cmd_line_args(argc, argv);
    if (ops == NULL) {
        exit(1);
    }

    if (chdir(ops->tests_dir)) {
        char* info = "Could not change to work in testing directory.";
        perror(info);
        export_results_system_error(ops->result_dir, info);
        return 1;
    }

    // for easy cleanup
    int exit_status = 0;

    // all ptr nonsense is initted here to make cleanup on error easier
    // also means many stackable things are on heap. oh well
    GroupNameInfo* thread_test_groups = NULL;
    int group_count = 1; // default group exists

    RunnerThreadPackage* threads = NULL;

    char** target_test_directories;
    TestDirectoryInformation test_dir_info;
    init_test_directory_information(&test_dir_info);

    int num_tests = 0;

    // --- get all tests, exit early if no tests found

    if ((target_test_directories = get_test_directories(ops->tests_dir, &test_dir_info)) == NULL) {
        exit_status = 1;
        export_results_system_error(ops->result_dir, "Internal error when attempting to scan for tests.");
        goto main_cleanup;
    }

    num_tests = test_dir_info.dir_count;

    // --- make environment/, copy student code to it

    if (!test_dir_info.environment_exists) {
        if (mkdir("environment", 0700) == -1) {
            char* info = "Could not make environment directory";
            perror(info);
            export_results_system_error(ops->result_dir, info);
            exit_status = 1;
            goto main_cleanup;
        }
    }

    copy_directory(ops->submission_dir, "./environment/");

    // --- run pretest

    char pretest_ran = 0;
    if (test_dir_info.pretest_exists) {
        BashScriptRunStatus script_status = run_bash_script("./pretest.sh > " TESTER_PRETEST_SH_STDOUT_ERR_NAME " 2>&1");
        if (script_status == SH_RUN_FAILURE) {
            exit_status = 29;
            export_results_system_error(ops->result_dir, "Internal error attempting to run 'pretest.sh'.");
            goto main_cleanup;
        }
        if (script_status != SH_OK) {
            exit_status = 1;
            // here it is the student's fault most likely so we need better json output
            export_results_json(ops->result_dir, NULL, -1, 1);
            goto main_cleanup;
        }
        pretest_ran = 1;
    }

    // --- set up testing threads

    threads = malloc(sizeof(RunnerThreadPackage) * num_tests);
    if (threads == NULL) {
        char* info = "Internal error mallocing for thread packages";
        perror(info);
        export_results_system_error(ops->result_dir, info);
        exit_status = 1;
        goto main_cleanup;
    }

    pthread_barrier_t bar;
    pthread_mutex_t mutex;
    pthread_cond_t cond;

    // all runner threads           + main thread
    if (pthread_barrier_init(&bar, NULL, num_tests + 1)) {
        char* info = "Internal error initializing thread barrier";
        perror(info);
        export_results_system_error(ops->result_dir, info);
        exit_status = 1;
        goto main_cleanup;
    }

    if (pthread_mutex_init(&mutex, NULL)) {
        char* info = "Internal error initializing thread mutex";
        perror(info);
        export_results_system_error(ops->result_dir, info);
        exit_status = 1;
        goto main_cleanup;
    }

    if (pthread_cond_init(&cond, NULL)) {
        char* info = "Internal error initializing thread condition";
        perror(info);
        export_results_system_error(ops->result_dir, info);
        exit_status = 1;
        goto main_cleanup;
    }

    long working_group = -1;

    for (int i = 0; i < test_dir_info.dir_count; ++i) {
        threads[i].reaped = 0;
        threads[i].barrier = &bar;
        threads[i].tester_mutex = &mutex;
        threads[i].tester_cond = &cond;
        threads[i].test_directory = target_test_directories[i];
        threads[i].err = OK;
        threads[i].target_running_group = &working_group;
        threads[i].envs_parent_directory = ops->env_dir;
        threads[i].thread_test_passed = 1;
        // calloc b/c there may be an early return that causes the main thread to try to free garbage ptrs
        // options is initted here because the main thread must free it post-thread. it must persist past the end of
        // a thread's life for error handling (and I'd prefer to malloc/dealloc in the same level if possible)
        threads[i].options = calloc(1, sizeof(LoadedTestOptions));
        pthread_create(&threads[i].tid, NULL, runner_thread, &threads[i]);
    }

    // wait for all threads to finish initting
    pthread_barrier_wait(&bar);

    // --- check for thread groupings and tokenize them

    // this is the max number of groups that will exist. can definitely make this a dynamic array but i prefer
    // the tradeoff of memory for CPU here b/c GroupNameInfo is literally two fields
    // + 1 is for the default group in case every test is given an explicit group
    thread_test_groups = malloc(sizeof(GroupNameInfo) * (num_tests + 1));
    if (thread_test_groups == NULL) {
        char* info = "Internal error mallocing for thread grouping";
        perror(info);
        export_results_system_error(ops->result_dir, info);
        exit_status = 1;
        goto main_cleanup;
    }
    thread_test_groups[DEFAULT_GROUP_ID].thread_count = 0;

    // just some random crap here that no one will ever put in a text file
    thread_test_groups[DEFAULT_GROUP_ID].group_name = "\0\1";
    // we have access to group_count here for an index

    for (int i = 0; i < num_tests; ++i) {
        // resolve errors

        switch (threads[i].err) {
            case NO_COMMAND:
                printf("Warning: test found in directory %s has no file 'command' to run test from. "
                        "Test has been aborted.\n", threads[i].test_directory);

                // test is aborted (it returned NULL), so let's clean it up
                cleanup_runner_thread(&threads[i]);
                continue;
            case SYSTEM_ERROR:
                printf("Thread with directory %s ran into a system error. Test has been cancelled.\n", threads[i].test_directory);
                cleanup_runner_thread(&threads[i]);
                continue;
            case BAD_TEST_DIR_NAME:
                printf("Thread with directory %s could not identify its test number. Test has been cancelled.\n", threads[i].test_directory);
                cleanup_runner_thread(&threads[i]);
                continue;
            default:
                break;
        }

        /// now we want to tokenize groups (i.e merge them so we can isolate them)
        /// note that char* ptrs from group ids themselves are freed here (if already seen)
        /// or freed with free_char_doubleptr(groups,group_count) below. they all get freed eventually

        char* group_str_id = threads[i].options->group.group_name;
        if (group_str_id == NULL) {
            threads[i].options->group.group_id = DEFAULT_GROUP_ID;
            thread_test_groups[DEFAULT_GROUP_ID].thread_count++;
            continue;
        }

        char group_matched = 0;
        int current_group = DEFAULT_GROUP_ID + 1;
        for (current_group = DEFAULT_GROUP_ID + 1; current_group < group_count; current_group++) {
            if (strcmp(group_str_id, thread_test_groups[current_group].group_name) == 0) {
                group_matched = 1;
                break;
            }
        }

        if (!group_matched) { // make a new group
            thread_test_groups[current_group].group_name = threads[i].options->group.group_name;
            thread_test_groups[current_group].thread_count = 0;
            group_count++;
        }
        else { // avoid memory leak with old group name (we will be overwriting group.group_name w/ group.group_id)
            free(threads[i].options->group.group_name);
        }

        // even no group has a group!
        threads[i].options->group.group_id = current_group;
        thread_test_groups[current_group].thread_count++;
    }

    // -- now let the threads run their tests as needed

    for (int i = 0; i < group_count; ++i) {
        // reinit barrier so that we can return here once tests are done
        pthread_barrier_destroy(&bar);
        pthread_barrier_init(&bar, NULL, thread_test_groups[i].thread_count + 1);

        pthread_mutex_lock(&mutex);

        working_group = i;
        pthread_cond_broadcast(&cond);

        pthread_mutex_unlock(&mutex);

        pthread_barrier_wait(&bar);
    }

    for (int i = 0; i < num_tests; ++i) {
        // this accounts for already cleaned up threads
        // we will need those options for exporting!
        cleanup_runner_thread_no_options(&threads[i]);
    }

    export_results_json(ops->result_dir, threads, num_tests, pretest_ran);

    for (int i = 0; i < num_tests; ++i) {
        if (threads[i].options != NULL) {
            free_test_options(threads[i].options);
            free(threads[i].options);
        }
    }

    // yes gotos are bad, but they are okay for cleanup stuff like this from what i've read
    main_cleanup:

    if (test_dir_info.posttest_exists) {
        if (run_bash_script("./posttest.sh") != SH_OK) {
            fprintf(stderr, "Running of posttest.sh failed.");
        }
    }

    free_char_doubleptr(target_test_directories, num_tests);
    free(target_test_directories);

    free_gni_strs(thread_test_groups, group_count);
    free(thread_test_groups);

    free(threads);

    free_program_options(ops);

    return exit_status;
}
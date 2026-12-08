#include <stdio.h>
#include <string.h>
#include <getopt.h>
#include <stdlib.h>

#define COLOR_MAGENTA "\033[0;35m"
#define RESET_COLOR "\033[0m"
#define PROGRAM_NAME "galapagrader_test_creator"

typedef struct {
    int program_arg_start_index;
    int test_number;
    char* output_directory;
    char* name;
} OutputMetadata;

static void print_program_header() {
    printf(COLOR_MAGENTA "[" PROGRAM_NAME "]==> ");
}

OutputMetadata parse_cmd_line_args(int argc, char** argv) {
    OutputMetadata output;
    static struct option options[] = {
        {"output", required_argument, NULL, 'o'},
        {"test-number", required_argument, NULL, 't'},
        {"name", required_argument, NULL, 'n'},
        {"help", no_argument, NULL, 'h'},
        {0,0,0,0}
    };

    output.test_number = rand() % 1000;

    output.output_directory = malloc(sizeof(char) * 2);
    strcpy(output.output_directory, "./");

    output.name = malloc(sizeof(char) * 13);
    snprintf(output.name, sizeof(char) * 13, "DefaultName%d", output.test_number);

    while (1) {
        int option_index;
        int c = getopt_long(argc, argv, "+o:t:n:h", options, &option_index);
        if (c == -1)
            break;

        switch (c) {
            case 'o':
                free(output.output_directory);

                output.output_directory = malloc(sizeof(char) * strlen(optarg));
                strcpy(output.output_directory, optarg);
                break;
            case 't':
                output.test_number = atoi(optarg);
                break;
            case 'n':
                free(output.name);

                output.name = malloc(sizeof(char) * strlen(optarg));
                strcpy(output.name, optarg);

                // replace all spaces with underscores
                char* current_pos = strchr(output.name, ' ');
                while (current_pos != NULL) {
                    *current_pos = '_';
                    current_pos = strchr(current_pos + 1, ' ');
                }
                break;
            case 'h':
                printf(
                    COLOR_MAGENTA // color
                    "Usage: %s [-o|--output <directory] [-t|--test-number <int>] [-n|--name \"<name>\"] ./program_name [args]",
                    argv[0]
                    );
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
        exit(1);
    }

    return output;
}

int main(int argc, char** argv) {
    OutputMetadata meta = parse_cmd_line_args(argc, argv);

    print_program_header();
    printf("Beginning capture job for %s\n", argv[meta.program_arg_start_index]);
    print_program_header();
    printf("Using arguments [[ ");
    for (int i = meta.program_arg_start_index + 1; i < argc; ++i) {
        printf("%s ", argv[i]);
    }
    printf("]]\n" RESET_COLOR);

}


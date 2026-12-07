#include <stdio.h>
#include <string.h>
#include <getopt.h>
#include <stdlib.h>

#define COLOR_MAGENTA "\033[0;35m"

typedef struct {
    char* output_directory;
    int test_number;
    char* name;
} OutputMetadata;

int main(int argc, char** argv) {
    static struct option options[] = {
        {"output", required_argument, NULL, 'o'},
        {"test-number", required_argument, NULL, 't'},
        {"name", required_argument, NULL, 'n'},
        {"help", no_argument, NULL, 'h'},
        {0,0,0,0}
    };

    OutputMetadata output;

    while (1) {
        int option_index;
        int c = getopt_long(argc, argv, "o:t:n:h", options, &option_index);
        if (c == -1)
            break;

        switch (c) {
            case 'o':
                output.output_directory = malloc(sizeof(char) * strlen(optarg));
                strcpy(output.output_directory, optarg);
                break;
            case 't':
                output.test_number = atoi(optarg);
                break;
            case 'n':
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

    int program_argument_start = optind;

    if (program_argument_start >= argc) {
        fprintf(stderr, "No program to run/test specified. Please provide a program name following all program arguments.");
        exit(1);
    }


}


# galapagrader
Get it? [It's because I like penguins...](https://en.wikipedia.org/wiki/Galapagos_penguin)

*Made for UCONN CSE 3100 Systems Programming Fall 2026 Honors Project*

## Overview

This is an autograder for Gradescope, a website tool used by universities to simplify grading and grade distribution.
Gradescope has the ability to automatically grade programming assignments with a backing program. That's what this is.

The basic idea of this autograder is that there are three stages to a test suite. 
- A setup (pretest.sh)
  - Compilation, installation of required libraries (like python for a python testing suite)
- Actual tests you need to run
  - Which ultimately boil down to "inputs should yield a certain output"
  - As well as other things to check for, like speed of the program (timeout)
- A teardown (posttest.sh)
  - Post-test hooks that you may need to run (like switching off a docker instance, say, if you wanted to test a file making API calls to a "server")

## Test Structure

Every test is a folder, structured as such. 

```
test_<number>_<name>/
├── command.txt
├── stdin.txt
├── stdout.txt
├── stderr.txt
├── exit_code.txt
├── options.txt
└── test_package/
|   └── (your files here)
```

All files are optional, except for `command.txt`. The `.txt` file extension is also optional in all cases. It is recommended to be consistent.

`<number>` is the numerical ID for the test. This will dictate how the tests are ordered in Gradescope. If there are duplicate test IDs, one (at random) will be assigned the next largest available value in the test suite.
Test numbers will be assigned randomly if a number is not given before `<name>`.

`<name>` is the plaintext name for the test to appear in Gradescope.

The command will not be run in the test folder itself to prevent students from accessing and modifying the expected outputs.
All other files in this directory are up to your discretion. All files in `test_package/` will be copied to the testing environment, specified below, only for that specified test.

You can either populate this data manually, or use [`test_creator`](#galapagrader_test_creator) to create a test folder from a single run of a program.

### File  descriptions

| File name       | Purpose                                                                                                                                                                                                                                                                             | Default Behavior                                                                                     |
|-----------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|------------------------------------------------------------------------------------------------------|
| `command.txt`   | The command to test against.                                                                                                                                                                                                                                                        | None. No test will be run if `command.txt` is absent.                                                |
| `stdin.txt`     | `stdin` for the test. Basically what a user would put into the console in a real environment.                                                                                                                                                                                       | No `stdin` inputs will be given to the process created by `command.txt`.                             |
| `stdout.txt`    | Expected `stdout` for the test. Basically an expectation of what the program should output to the environment command line.                                                                                                                                                         | Galapagrader will expect the process to print nothing to `stdout`, and will fail the test otherwise. |
| `stderr.txt`    | Expected `stderr` for the test. Basically an expectation of what the program should output to the standard error output. (`perror()` in C)                                                                                                                                          | Same as `stdout.txt`                                                                                 |
| `exit_code.txt` | Expected exit code of the program. This file is one line, one number. Galapagrader will ignore all data in `exit_code.txt` except for the first data "word" (non-space characters to a space) it reads. If the first character is not a number, the expected exit code will be `0`. | Galapagrader will expect an exit code of `0`, and will fail the test otherwise.                      |
| `options.txt`   | Specify special options/expectations for the program. One line=one option. Available options and format specified below.                                                                                                                                                                                 | No extra options are provided. Default values for options are provided in the Test Options section   |

### Test Options for `options.txt`

| Option                  | Purpose                                                                                                                                                                                                                                                                                                                        | Example Usage                                                                               | Default                                                                                                                                                           |
|-------------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|---------------------------------------------------------------------------------------------|-------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `timeout`               | How long the test needs to run before being killed and marked as a failure. Measured in milliseconds.                                                                                                                                                                                                                          | `timeout=15000`                                                                             | `20000`                                                                                                                                                           |
| `time_expectation_low`  | How long the test is expected to run for at minimum. This is to weed out students who may hardcode their stdout after seeing the expected stdout of a test. Measured in milliseconds.                                                                                                                                          | `timeout_expectation_low=1250`                                                              | `0`                                                                                                                                                               |
| `time_expectation_high` | How long the test is expected to run for at maximum. This is to weed out students who may be using an more inefficient algorithm than is required by the assignment. <br> This is different from `timeout` in that the program will not be killed if it exceeds this time. `stdout` and `stderr` comparisons will still occur. | `time_expectation_high=6000`                                                                | `2^64 - 1`                                                                                                                                                        |
| `strict`                | Does the student get points taken off for incorrect spacing/capitalization in their output?                                                                                                                                                                                                                                    | `strict=yes` <br> `strict=no`                                                               | `no`                                                                                                                                                              |
| `visible`               | Should this test be visible to the user on Gradescope?                                                                                                                                                                                                                                                                         | `visible=yes` <br>`visible=no` <br> `visible=after_due_date` <br> `visible=after_published` | `yes`                                                                                                                                                             |
| `success_text`          | Text to display on Gradescope when test is successful. Surround with quotes.                                                                                                                                                                                                                                                   | `success_text="Good job my fine student!!`                                                  | `Test passed.`                                                                                                                                                    |
| `failure_text`          | Text to display on Gradescope when test fails. Surround with quotes.                                                                                                                                                                                                                                                           | `failure_text="You are a terrible student!!! Drop out now!!!`                               | `Test failed.`                                                                                                                                                    |
| `display_diff`          | Should Gradescope provide stdout comparison feedback to the student when their output is wrong?                                                                                                                                                                                                                                | `display_diff=yes` <br> `display_diff=no` <br> `display_diff=if_close`                      | `yes`                                                                                                                                                             |
| `display_stdout`        | Should Gradescope give the student back their stdout?                                                                                                                                                                                                                                                                          | `display_stdout=yes` <br> `display_stdout=no`                                               | `yes`                                                                                                                                                             |
| `value`                 | How much is this test worth out of 100% of the final grade? <br> Note: if sum of all test values is greater than 100, maximum point value will be expanded to fit the number of points provided. All other tests with a value not specified will be given a point value of `10`.                                               | `value=20`                                                                                  | `non_allocated_points / non_value_specified_tests` (i.e. all tests not given a value will have remaining, non-delegated points via this field distributed evenly) |
| `name`                  | Alternate method to name this test, in case your desired test name is too long for a directory.                                                                                                                                                                                                                                | `name="Get calculator output from multiplication."`                                         | `Test #<arbitrary number>`                                                                                                                                        |
| `value_exit_code`       | Strictly check for the exit code? (i.e. take off points for an incorrect exit code even if stdout/stderr checks pass?                                                                                                                                                                                                          | `value_exit_code=yes` <br> `value_exit_code=no`                                             | `yes`                                                                                                                                                             |

### Example options.txt

```text
timeout=7000
timeout_expectation_low=1250
value=15
display_stdout=no
strict=yes
failure_text="Output does not follow the class standards. Please do not delete formatting statements."
```

## `galapagrader_test_creator`

You can run the test creation program with the command below. `galapagrader_test_creator` will capture the command, stdin, stdout, stderr, and exit code of a program run from an already implemented version of the programming assignment  and populate a test directory from it.
`galapagrader_test_creator` creates files without the `.txt` extension.

Example:

```commandline
./galapagrader_test_creator --output-dir your/directory/here/ --test-number 3 --name "Test multiplication" ./calculator --multiply 16 729
[galapagrader_test_creator]==> Beginning capture job for ./calculator
[galapagrader_test_creator]==> Using arguments [[ --multiply 16 729 ]]
11664
[galapagrader_test_creator]==> Finished test creation. Captured exit code of 0. Test created in /your/directory/here/test_3_Test_multiplication
```

### `galapagrader_test_creator` command line options

| Option                        | Description                                                                                                                                                                                                                                                                                                           | Usage                                    | Default                                |
|-------------------------------|-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|------------------------------------------|----------------------------------------|
| `--output-dir`<br>`-o`        | The directory to output the test assets to. `galapagrader_test_creator` will create a subdirectory in the expected `galapagrader` form `test_<number>_<name>`                                                                                                                                                         | `--output-dir /home/emperor/tests/lab17` | `./` (working directory)               |
| `--name`<br>`-n`              | Set the name of the test. This will be present in the output test directory name and in `options`.                                                                                                                                                                                                                    | `--name "My Test"`                       | `DefaultName<number>`                  |
| `--c-buffer-override`<br>`-b` | Inserts the command `stdbuf -o0` before your process arguments. This is to circumvent C pipe buffering behavior that prevents quick, reliable `stdout` to the console through `galapagrader_test_creator`. This will need to be explicitly disabled when attempting to read the output from a non C-buffered program. | `-b no`<br>`-b yes`                      | `yes` (assumes C programs are default) |
| `--help`<br>`-h`              | Print help menu and exit                                                                                                                                                                                                                                                                                              | `-h`                                     |                                        |
| `--version`<br>`-v`           | Print the `galapagrader_test_creator` version number and exit                                                                                                                                                                                                                                                         | `-v`                                     |                                        |

## Test Setup/Teardown, Test Environment

All tests will be run inside a separate testing environment directory that you create in `environment/`. This is to prevent students from 
easily mucking about with the files integral to the autograder structure/operation. This is where your student's files will live
and also where your build files (like a Makefile) should live. 

### `pretest.sh`

This is where you should compile/set up your student's files and do any other necessary setup (like install dependencies). 
This script will be run inside the `environment/` directory.
If this script fails, galapagrader will take note and return total test failure to Gradescope.

### `posttest.sh`

This is where you should cleanly tear down any necessary setup needed. 
This script will also be run inside the `environment/` directory.

## Running from the command line (not within Gradescope)

If you want to run this locally for testing purposes, you can set the input student code and output results directory as needed.

```commandline
./galapagrader --submission-dir /path/to/your/submission/directory --output-dir /path/to/your/results/directory --display-results=yes
```

`submission-dir` is `/autograder/submission` by default. `output-dir` is `/autograder/results` by default.
`display-results` will cat the output back to you once finished if yes (no by default).

## Overall grader structure

```
my_test_package/
├── galapagrader
├── run_autograder (galapagrader provided)
├── setup.sh (galapagrader provided)
├── pretest.sh
├── posttest.sh
├── test_1_your_name_here/
|   └── (your files)
├── test_2_your_name_here/
|   └── (your files)
└── environment/
    └── (your files)
```

Zip up `my_test_package` and upload to gradescope.  

### personal (testing) notes
https://gradescope-autograders.readthedocs.io/en/latest/best_practices/
- handle exceptions
- capture compiler errors and give to students
- Ensure that a results.json file is written out in some way even if the autograder fails
- don't run student as root
- provide message for missing files/directories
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
test_<number>_<your_text_here>/
├── command
├── stdin
├── stdout
├── stderr
├── exit_code
├── options
├── extra.sh
└── test_package/
    └── (your files here)
```

All files are plaintext. All files are optional, except for `command`.

`<number>` a required the numerical ID for the test. This will dictate how the tests are ordered in Gradescope. If there is a duplicate test ID, one (at random) will be assigned the next largest available value in the test suite.

Anything after `test_<number>_` will be ignored. This is so that you can create a descriptive name alongside the test number,
although the name that will actually appear in Gradescope will be dictated by `name=<your name here>` in `options`.

The command will not be run in the test folder itself to prevent students from accessing and modifying the expected outputs.
All other files in this directory are up to your discretion. 

All files in `test_package/` will be copied to the testing environment, [specified below](#Test-Environment,-Setup,-Teardown), only for that specified test.

The directory name `__temp` is reserved.

You can either populate this data manually, or use [`galapagrader_test_creator`](#galapagrader_test_creator) to create a test folder from a single run of a program.

### File  descriptions

| File name   | Purpose                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                  | Default Behavior                                                                                    |
|-------------|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|-----------------------------------------------------------------------------------------------------|
| `command`   | The command to test against. Only the first line of this file is run in a shell, all other lines are ignored.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            | None. No test will be run if `command.txt` is absent.                                               |
| `stdin`     | `stdin` for the test. Basically what a user would put into the console in a real environment.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                            | No `stdin` inputs will be given to the process created by `command.txt`.                            |
| `stdout`    | Expected `stdout` for the test. Basically an expectation of what the program should output to the environment command line.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                              | Galapagrader will not check the process's `stdout`.                                                 |
| `stderr`    | Expected `stderr` for the test. Basically an expectation of what the program should output to the standard error output. (`perror()` in C)                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                               | Same as `stdout.txt`                                                                                |
| `exit_code` | Expected exit code of the program. This file is one line, one number. Galapagrader will ignore all data in `exit_code` except for the first data "word" (non-space characters to a space) it reads. If the first character is not a number, the expected exit code will be `0`.                                                                                                                                                                                                                                                                                                                                                                          | Galapagrader will not check the exit code.                                                          |
| `options`   | Specify special options/expectations for the program. One line=one option. Available options and format specified below.                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                 | No extra options are provided. Default values for options are provided in the Test Options section. |
| `extra.sh`  | An extra bash script you can write to test extra things post-process run. Galapagrader will fail the test if the exit code of this script is not `0`.<br> An example of how to use this script would be to `diff` the student output file `example.txt` versus one present in the `test_` directory. See `post_copy_files` in `options` below for how to gain access to a file like `example.txt` within the testing `environment/` without giving the student access to it. The stdout and stderr of this script will be included alongside the stdout and stderr of the test below a header (to visually separate it from the student's stdout/stderr) | No extra script run.                                                                                | 

### Test Options for `options`

Options listed in `options` should be in `<option_key>=<option_value>` form, with no spaces between `<option_key>` and `<option_value>`, nor leading nor lagging spaces. All time values are measured in milliseconds.
Values are always separated by newlines, meaning quotes are not required for long strings (e.g. `name`.). 

| Option                  | Purpose                                                                                                                                                                                                                                                                                                                                                                                                        | Example Usage                                                                               | Default                                                       |
|-------------------------|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|---------------------------------------------------------------------------------------------|---------------------------------------------------------------|
| `timeout`               | How long the test needs to run in CPU time before being killed and marked as a failure.                                                                                                                                                                                                                                                                                                                        | `timeout=15000`                                                                             | `20000`                                                       |
| `time_expectation_high` | How long the test is expected to run for in CPU time at maximum. This is to weed out students who may be using an more inefficient algorithm than is required by the assignment. The test will fail if the process's time falls short of this value. <br> This is different from `timeout` in that the program will not be killed if it exceeds this time. `stdout` and `stderr` comparisons will still occur. | `time_expect_high=6000`                                                                     | same as timeout                                               |
| `strict`                | Does the student get credit with incorrect spacing/capitalization in their output?                                                                                                                                                                                                                                                                                                                             | `strict=yes` <br> `strict=no`                                                               | `no`                                                          |
| `visible`               | Should this test be visible to the student on Gradescope?                                                                                                                                                                                                                                                                                                                                                      | `visible=yes` <br>`visible=no` <br> `visible=after_due_date` <br> `visible=after_published` | `yes`                                                         |
| `success_text`          | Text to display on Gradescope when test is successful. Surround with quotes.                                                                                                                                                                                                                                                                                                                                   | `success_text=Good job my fine student!!`                                                   | `Test passed.`                                                |
| `failure_text`          | Text to display on Gradescope when test fails normally (i.e. program did not seg fault, timeout, or otherwise fail). Surround with quotes.                                                                                                                                                                                                                                                                     | `failure_text=You are a terrible student!!! Drop out now!!!`                                | `Test failed.`                                                |
| `display_diff`          | Should Gradescope provide stdout comparison feedback to the student when their output is wrong?                                                                                                                                                                                                                                                                                                                | `display_diff=yes` <br> `display_diff=no`                                                   | `yes`                                                         |
| `display_stdout`        | Should Gradescope give the student back their stdout?                                                                                                                                                                                                                                                                                                                                                          | `display_stdout=yes` <br> `display_stdout=no`                                               | `yes`                                                         |
| `value`                 | How many points is this test worth?                                                                                                                                                                                                                                                                                                                                                                            | `value=20`                                                                                  | See below                                                     |
| `name`                  | Give a descriptive name for your test on Gradescope.                                                                                                                                                                                                                                                                                                                                                           | `name=Get calculator output from multiplication.`                                           | `Test #<arbitrary number>`                                    |
| `group`                 | Defines a distinct group of tests that this test must be run with. For example, if test `A` and test `B` must be run concurrently, separate from other tests (say `C` and `D`), then you would set their `group` values to the same value and they would be run together, separately. Without `group`, tests `A`, `B`, `C`, and `D` would be run concurrently.                                                 | `group=server2`                                                                             | No group assigned; will run concurrently with all other tests |
| `post_copy_files`       | Define a list of files, separated by spaces, to copy from `test_` to the running test's `environment/` post-test. This is best used with `extra.sh` above to let you test against given files without giving the student access to said files.                                                                                                                                                                 | `post_copy_files="myfile.txt" "yourfile.txt" "myscript.sh" "yourscript.sh"`                 | No files copied post-test.                                    |

Note on how grading is assigned with and without `value`:

The maximum sum of the whole test suite score is by default 100 points. 
If all tests have a defined `value` field, then the maximum sum will be the sum of all defined values. If some tests have
defined values when others do not, the test is assigned an equal portion of the remaining points (assuming the maximum is 100). 
If the sum of all defined values is greater than or equal to 100, and there are still tests without points given, then the remaining tests will be given a point value of `10`.  

### Example `options`

```text
timeout=7000
timeout_expectation_low=1250
value=15
display_stdout=no
strict=yes
failure_text=Output does not follow the class standards. Please do not delete formatting statements.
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

| Option                        | Description                                                                                                                                                                                                                                                                                                                                          | Usage                                    | Default                                |
|-------------------------------|------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|------------------------------------------|----------------------------------------|
| `--output-dir`<br>`-o`        | The directory to output the test assets to. `galapagrader_test_creator` will create a subdirectory in the expected `galapagrader` form `test_<number>_<name>`                                                                                                                                                                                        | `--output-dir /home/emperor/tests/lab17` | `./` (working directory)               |
| `--name`<br>`-n`              | Set the name of the test. This will be present in the output test directory name and in `options`.                                                                                                                                                                                                                                                   | `--name "My Test"`                       | `DefaultName<number>`                  |
| `--c-buffer-override`<br>`-b` | Inserts the command `stdbuf -o0` before your process arguments (will not appear in `command`). This is to circumvent C pipe buffering behavior that prevents quick, reliable `stdout` to the console through `galapagrader_test_creator`. This will need to be explicitly disabled when attempting to read the output from a non C-buffered program. | `-b no`<br>`-b yes`                      | `yes` (assumes C programs are default) |
| `--help`<br>`-h`              | Print help menu and exit                                                                                                                                                                                                                                                                                                                             | `-h`                                     |                                        |
| `--version`<br>`-v`           | Print the `galapagrader_test_creator` version number and exit                                                                                                                                                                                                                                                                                        | `-v`                                     |                                        |
| `--test-number` <br> `-t`     | The test number written in the output directory name                                                                                                                                                                                                                                                                                                 | `-t 3`                                   | Random value between 0 and 999         |

## Test Environment, Setup, Teardown

All tests will be run inside a separate testing environment directory that you create in `environment/`. If `environment/`
does not exist, tests will be run in an empty directory.

All files in this section are optional. This is to prevent students from easily mucking about with the files integral to the autograder structure/operation.

Note that students will have their programs run with an unprivileged student user account instead of `root`
(which is the default in Gradescope), and that all testing code will run inside `environment/`, but exist outside of `environment/`.

### `environment/`

This is where your student's files will be copied to and also where your build files (like a Makefile) should live. 
After `pretest.sh` (see below), this directory will be duplicated for each individual test so that each test may be
run concurrently.

### `pretest.sh`

This is where you should compile/set up your student's files and do any other necessary setup (like install dependencies).
This script will be run inside the `/autograder/source` directory 
(i.e the directory containing the autograder files; `my_test_package/` in the example below, `--submission-dir` when running outside Gradescope). 
This script will be run with a template `environment/` directory before being individually copied for each test.

`stdout` and `stderr` of `pretest.sh` will be displayed to the student to notify them of any errors that occurred during test setup.

If this script fails (i.e. does not return 0), galapagrader will take note, make an early exit (run no tests), and return total test failure to Gradescope.
If the script fails due to a system issue, galapagrader will exit with a code of 29.

You should check for required files here to notify your students if there are files missing with this script.

### `posttest.sh`

This is where you should cleanly tear down anything that is necessary to be torn down. 
This script will also be run inside the `/autograder/source`/`--submission-dir` directory.

## Underlying Galapagrader Testing Flow

1. Load student submission into `environment/`
2. Run pretest.sh 
3. Duplicate `environment/` with assets in `test_package/` to temporary directories for tests to run inside of
4. Run tests (signaled with `test_`) inside their own separate `environment/`s 
5. Clean up `environment/` directories 
6. Run posttest.sh 
7. Generate `results.json` for Gradescope


## Running from the command line (not within Gradescope)

If you want to run this locally for testing purposes, you can set the input student code and output results directory as needed.
Note that you will need a user profile named `student` with permissions in the `--environment-dir` to do this.
Galapagrader will set up `student` automatically in `setup.sh` if you create a test package via the program.

```commandline
./galapagrader --submission-dir /path/to/your/submission/directory --output-dir /path/to/your/results/directory --tests-dir /path/to/your/test/directory --environments-dir /path/to/your/temp/envs/directory --display-results
```

`--submission-dir|-s` is `/autograder/submission` by default. 

`--result-dir|-o` is `/autograder/results` by default.

`--tests-dir|-t` is `./` by default (will be `/autograder/source` in Gradescope usage)

`--display-results|-d` will cat the outputted `/result/dir/results.json` back to you once finished if present.

`--environment-dir|-e` will be the temporary location where `environment/`s are created for testing purposes.

**DO NOT RUN GALAPAGRADER WITH COMMAND LINE ARGUMENTS IN GRADESCOPE!** Programs will be executed as root if so.

## Overall grader structure and usage

To create your test suite, use `./galapagrader --generate-from <your_directory> --name <name>` to create a new test suite, 
optionally with `--zip` to automatically zip the grader for use with Gradescope. This will create a directory/zip file
with `galapagrader` and required Gradescope files with `pretest.sh`, `posttest.sh`, `test_` named directories, and your
`environment/` coming from `<your_directory>`.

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

Zip up the files within `my_test_package` or used the generated zip with `--zip` and upload to Gradescope.  

### personal (testing) notes
https://gradescope-autograders.readthedocs.io/en/latest/best_practices/
- handle exceptions
- capture compiler errors and give to students
- Ensure that a results.json file is written out in some way even if the autograder fails
- don't run student as root
- provide message for missing files/directories
- switch to using shell (bash) to run scripts - research this

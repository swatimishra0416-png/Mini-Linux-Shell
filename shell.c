#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>



#define MAX_INPUT 1024
#define MAX_COMMANDS 10
#define MAX_ARGS 64

// Remove leading and trailing whitespace.

// Remove leading and trailing whitespace.
char *trim(char *str) {
    // Remove leading whitespace.
    while (*str == ' ' || *str == '\t' ||
           *str == '\n' || *str == '\r') {
        str++;
    }

    size_t len = strlen(str);

    // Remove trailing whitespace, including newline.
    while (len > 0 &&
           (str[len - 1] == ' ' ||
            str[len - 1] == '\t' ||
            str[len - 1] == '\n' ||
            str[len - 1] == '\r')) {
        str[--len] = '\0';
    }

    return str;
}


// Execute one command in the current process.
// Returns 1 to continue the shell, 0 to exit.
int execute_builtin(char *args[]) {
    if (args[0] == NULL) {
        return 1;
    }

    if (strcmp(args[0], "exit") == 0) {
        return 0;
    }

    if (strcmp(args[0], "cd") == 0) {
        const char *path = args[1];

        if (path == NULL) {
            path = getenv("HOME");
        }

        if (path == NULL || chdir(path) == -1) {
            perror("cd");
        }

        return 1;
    }

    return -1;  // Not a built-in command.
}

// Execute a single command.
void execute_single_command(char *command) {
    char *args[MAX_ARGS];
    int count = 0;

    char *saveptr;
    char *token = strtok_r(command, " \t", &saveptr);

    while (token != NULL && count < MAX_ARGS - 1) {
        args[count++] = token;
        token = strtok_r(NULL, " \t", &saveptr);
    }

    args[count] = NULL;

    if (args[0] == NULL) {
        return;
    }

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return;
    }

    if (pid == 0) {
        execvp(args[0], args);
        perror("execvp");
        _exit(127);
    }

    int status;
    while (waitpid(pid, &status, 0) == -1) {
        // Retry if interrupted by a signal.
        continue;
    }
}

// Execute multiple commands connected by pipes.
void execute_pipeline(char *commands[], int num_commands) {
    pid_t pids[MAX_COMMANDS];
    int started = 0;
    int previous_read = -1;

    for (int i = 0; i < num_commands; i++) {
        int pipe_fd[2] = {-1, -1};

        // Create a pipe except for the last command.
        if (i < num_commands - 1) {
            if (pipe(pipe_fd) == -1) {
                perror("pipe");

                if (previous_read != -1) {
                    close(previous_read);
                }
                break;
            }
        }

        pid_t pid = fork();

        if (pid < 0) {
            perror("fork");

            if (previous_read != -1) {
                close(previous_read);
            }
            if (pipe_fd[0] != -1) {
                close(pipe_fd[0]);
                close(pipe_fd[1]);
            }
            break;
        }

        if (pid == 0) {
            // Child process.

            // Connect previous pipe to standard input.
            if (previous_read != -1) {
                if (dup2(previous_read, STDIN_FILENO) == -1) {
                    perror("dup2");
                    _exit(1);
                }
            }

            // Connect current pipe to standard output.
            if (pipe_fd[1] != -1) {
                if (dup2(pipe_fd[1], STDOUT_FILENO) == -1) {
                    perror("dup2");
                    _exit(1);
                }
            }

            // Close unused descriptors.
            if (previous_read != -1) {
                close(previous_read);
            }
            if (pipe_fd[0] != -1) {
                close(pipe_fd[0]);
                close(pipe_fd[1]);
            }

            // Parse command arguments.
            char *args[MAX_ARGS];
            int count = 0;
            char *saveptr;

            char *token = strtok_r(
                commands[i], " \t", &saveptr
            );

            while (token != NULL && count < MAX_ARGS - 1) {
                args[count++] = token;
                token = strtok_r(NULL, " \t", &saveptr);
            }

            args[count] = NULL;

            if (args[0] == NULL) {
                fprintf(stderr, "Empty command in pipeline\n");
                _exit(1);
            }

            execvp(args[0], args);
            perror("execvp");
            _exit(127);
        }

        // Parent process.
        pids[started++] = pid;

        // Parent no longer needs the previous read descriptor.
        if (previous_read != -1) {
            close(previous_read);
        }

        // Parent must close the write end to allow EOF.
        if (pipe_fd[1] != -1) {
            close(pipe_fd[1]);
        }

        previous_read = pipe_fd[0];
    }

    if (previous_read != -1) {
        close(previous_read);
    }

    // Wait only after all pipeline processes have been launched.
    for (int i = 0; i < started; i++) {
        int status;

        while (waitpid(pids[i], &status, 0) == -1) {
            continue;
        }
    }
}

int main(void) {
    char input[MAX_INPUT];

    while (1) {
        printf("mini-shell$ ");
        fflush(stdout);

        if (fgets(input, sizeof(input), stdin) == NULL) {
            printf("\n");
            break;
        }

        // Reject and clear overlong input.
        if (strchr(input, '\n') == NULL && !feof(stdin)) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) {
                // Discard remaining characters.
            }

            fprintf(stderr, "Input too long\n");
            continue;
        }

        char *line = trim(input);

        if (*line == '\0') {
            continue;
        }

        // Split input into pipeline commands.
        char *commands[MAX_COMMANDS];
        int num_commands = 0;
        char *saveptr;

        char *token = strtok_r(line, "|", &saveptr);

        while (token != NULL) {
            if (num_commands == MAX_COMMANDS) {
                fprintf(stderr, "Too many pipeline commands\n");
                num_commands = 0;
                break;
            }

            commands[num_commands++] = trim(token);
            token = strtok_r(NULL, "|", &saveptr);
        }

        if (num_commands == 0) {
            continue;
        }

        // Handle built-ins only for standalone commands.
        if (num_commands == 1) {
            char *args[MAX_ARGS];
            int count = 0;

            char *arg_saveptr;
            char *arg = strtok_r(
                commands[0], " \t", &arg_saveptr
            );

            while (arg != NULL && count < MAX_ARGS - 1) {
                args[count++] = arg;
                arg = strtok_r(NULL, " \t", &arg_saveptr);
            }

            args[count] = NULL;

            if (args[0] == NULL) {
                continue;
            }

            int result = execute_builtin(args);

            if (result == 0) {
                printf("Exiting Mini Linux Shell...\n");
                break;
            }

            if (result == 1) {
                continue;
            }

            // Reconstruct the command for external execution.
            // The original line has been tokenized, so execute
            // the parsed arguments directly in a child process.
            pid_t pid = fork();

            if (pid < 0) {
                perror("fork");
                continue;
            }

            if (pid == 0) {
                execvp(args[0], args);
                perror("execvp");
                _exit(127);
            }

            int status;
            while (waitpid(pid, &status, 0) == -1) {
                continue;
            }
        } else {
            execute_pipeline(commands, num_commands);
        }
    }

    return 0;
}

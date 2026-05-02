/*
 * process.h
 * Version: 0.1.0
 * License: MIT
 * Description: Small single-header process library for C.
 *
 * Define PROCESS_IMPLEMENTATION in exactly one translation unit before
 * including this header to emit the function definitions.
 *
 * This library is currently POSIX-only. It uses fork, execvp, waitpid, and dup2.
 */
#ifndef PROCESS_H
#define PROCESS_H

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>

#include "strview/strview.h"

/* Dynamic array of command arguments. */
typedef struct {
    strview_t *data;
    size_t length;
    size_t capacity;
} process_args_t;

/* Command description: program, arguments, and optional stdio redirects. */
typedef struct {
    strview_t program;
    process_args_t args;

    FILE *in;
    FILE *out;
    FILE *err;
} process_cmd_t;

/* Started process handle and wait status. */
typedef struct {
    pid_t id;
    int status;
    bool exited;
} process_t;

/* Dynamic array of async processes. */
typedef struct {
    process_t *data;
    size_t length;
    size_t capacity;
} process_group_t;

/* Create a command builder for program. */
process_cmd_t process_cmd_create(strview_t program);

/* Append one argument to cmd. */
bool process_cmd_arg(process_cmd_t *cmd, strview_t arg);

/* Append count arguments from args to cmd. */
bool process_cmd_args_array(process_cmd_t *cmd, const strview_t *args,
                            size_t count);

/* Redirect child stdin from in. Pass NULL to inherit parent stdin. */
void process_cmd_stdin(process_cmd_t *cmd, FILE *in);

/* Redirect child stdout to out. Pass NULL to inherit parent stdout. */
void process_cmd_stdout(process_cmd_t *cmd, FILE *out);

/* Redirect child stderr to err. Pass NULL to inherit parent stderr. */
void process_cmd_stderr(process_cmd_t *cmd, FILE *err);

/* Free memory owned by cmd. Does not close FILE handles. */
void process_cmd_destroy(process_cmd_t *cmd);

/* Start cmd asynchronously and store the child handle in process. */
bool process_spawn_cmd(const process_cmd_t *cmd, process_t *process);

/* Start cmd, wait for it, and return true only on exit code 0. */
bool process_run_cmd(const process_cmd_t *cmd, process_t *process);

/* Wait for process to exit. This reports wait success, not exit code success. */
bool process_wait(process_t *process);

/* Return true when process exited normally with code 0. */
bool process_success(const process_t *process);

/* Return process exit code, or -1 if it is not available. */
int process_exit_code(const process_t *process);

/* Start cmd asynchronously and append it to group. */
bool process_group_spawn(process_group_t *group, const process_cmd_t *cmd);

/* Wait for all processes in group. */
bool process_group_wait(process_group_t *group);

/* Return true when every process in group exited with code 0. */
bool process_group_success(const process_group_t *group);

/* Free memory owned by group. Does not kill or wait for child processes. */
void process_group_destroy(process_group_t *group);

/* Run program with args and wait for exit code 0. */
bool process_run_with_args(strview_t program, const strview_t *args,
                           size_t count);

/* Run program with args while redirecting stdio to /dev/null. */
bool process_run_silent_with_args(strview_t program, const strview_t *args,
                                  size_t count);

/* Spawn program with args and append it to group. */
bool process_spawn_with_args(process_group_t *group, strview_t program,
                             const strview_t *args, size_t count);

/* Spawn program with args silently and append it to group. */
bool process_spawn_silent_with_args(process_group_t *group, strview_t program,
                                    const strview_t *args, size_t count);

/* Run a program with no arguments. */
#define process_run0(program) process_run_with_args((program), NULL, 0U)

/* Run a program with no arguments and stdio redirected to /dev/null. */
#define process_run0_silent(program)                                           \
    process_run_silent_with_args((program), NULL, 0U)

/* Spawn a program with no arguments. */
#define process_spawn0(group, program)                                         \
    process_spawn_with_args((group), (program), NULL, 0U)

/* Spawn a program with no arguments and stdio redirected to /dev/null. */
#define process_spawn0_silent(group, program)                                  \
    process_spawn_silent_with_args((group), (program), NULL, 0U)

/* Append variadic strview_t arguments to cmd. */
#define process_cmd_args(cmd, ...)                                             \
    process_cmd_args_array((cmd), (const strview_t[]){__VA_ARGS__},            \
                           sizeof((const strview_t[]){__VA_ARGS__}) /          \
                               sizeof(strview_t))

/* Run a program with variadic strview_t arguments. */
#define process_run(program, ...)                                              \
    process_run_with_args(                                                     \
        (program), (const strview_t[]){__VA_ARGS__},                           \
        sizeof((const strview_t[]){__VA_ARGS__}) / sizeof(strview_t))

/* Run a program silently with variadic strview_t arguments. */
#define process_run_silent(program, ...)                                       \
    process_run_silent_with_args(                                              \
        (program), (const strview_t[]){__VA_ARGS__},                           \
        sizeof((const strview_t[]){__VA_ARGS__}) / sizeof(strview_t))

/* Spawn a program with variadic strview_t arguments. */
#define process_spawn(group, program, ...)                                     \
    process_spawn_with_args(                                                   \
        (group), (program), (const strview_t[]){__VA_ARGS__},                  \
        sizeof((const strview_t[]){__VA_ARGS__}) / sizeof(strview_t))

/* Spawn a program silently with variadic strview_t arguments. */
#define process_spawn_silent(group, program, ...)                              \
    process_spawn_silent_with_args(                                            \
        (group), (program), (const strview_t[]){__VA_ARGS__},                  \
        sizeof((const strview_t[]){__VA_ARGS__}) / sizeof(strview_t))

#ifdef PROCESS_IMPLEMENTATION

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static bool process__grow(void **data, size_t *capacity, size_t length,
                          size_t item_size) {
    size_t new_capacity;
    void *new_data;

    if (length < *capacity) {
        return true;
    }

    new_capacity = *capacity == 0U ? 8U : *capacity * 2U;
    if (new_capacity < *capacity) {
        return false;
    }

    if (item_size != 0U && new_capacity > SIZE_MAX / item_size) {
        return false;
    }

    new_data = realloc(*data, new_capacity * item_size);
    if (new_data == NULL) {
        return false;
    }

    *data = new_data;
    *capacity = new_capacity;
    return true;
}

static bool process__args_append(process_args_t *args, strview_t arg) {
    if (!process__grow((void **)&args->data, &args->capacity, args->length,
                       sizeof(args->data[0]))) {
        return false;
    }

    args->data[args->length++] = arg;
    return true;
}

static char *process__view_to_cstr(strview_t view) {
    char *cstr = malloc(view.length + 1U);
    if (cstr == NULL) {
        return NULL;
    }

    if (view.length > 0U) {
        memcpy(cstr, view.data, view.length);
    }
    cstr[view.length] = '\0';
    return cstr;
}

static void process__free_argv(char **argv, size_t count) {
    size_t i;

    if (argv == NULL) {
        return;
    }

    for (i = 0U; i < count; ++i) {
        free(argv[i]);
    }

    free(argv);
}

static char **process__build_argv(const process_cmd_t *cmd) {
    size_t argc = cmd->args.length + 1U;
    char **argv = calloc(argc + 1U, sizeof(argv[0]));
    size_t i;

    if (argv == NULL) {
        return NULL;
    }

    argv[0] = process__view_to_cstr(cmd->program);
    if (argv[0] == NULL) {
        process__free_argv(argv, argc);
        return NULL;
    }

    for (i = 0U; i < cmd->args.length; ++i) {
        argv[i + 1U] = process__view_to_cstr(cmd->args.data[i]);
        if (argv[i + 1U] == NULL) {
            process__free_argv(argv, argc);
            return NULL;
        }
    }

    argv[argc] = NULL;
    return argv;
}

static bool process__redirect_file(FILE *file, int target_fd) {
    int fd;

    if (file == NULL) {
        return true;
    }

    fd = fileno(file);
    if (fd < 0) {
        return false;
    }

    return dup2(fd, target_fd) >= 0;
}

static void process__init(process_t *process) {
    process->id = -1;
    process->status = 0;
    process->exited = false;
}

process_cmd_t process_cmd_create(strview_t program) {
    process_cmd_t cmd;

    memset(&cmd, 0, sizeof(cmd));
    cmd.program = program;
    return cmd;
}

bool process_cmd_arg(process_cmd_t *cmd, strview_t arg) {
    if (cmd == NULL) {
        return false;
    }

    return process__args_append(&cmd->args, arg);
}

bool process_cmd_args_array(process_cmd_t *cmd, const strview_t *args,
                            size_t count) {
    size_t i;

    if (cmd == NULL || (args == NULL && count > 0U)) {
        return false;
    }

    for (i = 0U; i < count; ++i) {
        if (!process_cmd_arg(cmd, args[i])) {
            return false;
        }
    }

    return true;
}

void process_cmd_stdin(process_cmd_t *cmd, FILE *in) {
    if (cmd != NULL) {
        cmd->in = in;
    }
}

void process_cmd_stdout(process_cmd_t *cmd, FILE *out) {
    if (cmd != NULL) {
        cmd->out = out;
    }
}

void process_cmd_stderr(process_cmd_t *cmd, FILE *err) {
    if (cmd != NULL) {
        cmd->err = err;
    }
}

void process_cmd_destroy(process_cmd_t *cmd) {
    if (cmd == NULL) {
        return;
    }

    free(cmd->args.data);
    memset(cmd, 0, sizeof(*cmd));
}

bool process_spawn_cmd(const process_cmd_t *cmd, process_t *process) {
    char **argv;
    pid_t pid;

    if (cmd == NULL || process == NULL || cmd->program.length == 0U) {
        return false;
    }

    process__init(process);
    argv = process__build_argv(cmd);
    if (argv == NULL) {
        return false;
    }

    pid = fork();
    if (pid < 0) {
        process__free_argv(argv, cmd->args.length + 1U);
        return false;
    }

    if (pid == 0) {
        if (!process__redirect_file(cmd->in, STDIN_FILENO) ||
            !process__redirect_file(cmd->out, STDOUT_FILENO) ||
            !process__redirect_file(cmd->err, STDERR_FILENO)) {
            _exit(126);
        }

        execvp(argv[0], argv);
        _exit(127);
    }

    process__free_argv(argv, cmd->args.length + 1U);
    process->id = pid;
    return true;
}

bool process_run_cmd(const process_cmd_t *cmd, process_t *process) {
    if (!process_spawn_cmd(cmd, process)) {
        return false;
    }

    return process_wait(process) && process_success(process);
}

bool process_wait(process_t *process) {
    int status;

    if (process == NULL || process->id <= 0 || process->exited) {
        return false;
    }

    do {
        if (waitpid(process->id, &status, 0) >= 0) {
            process->status = status;
            process->exited = true;
            return true;
        }
    } while (errno == EINTR);

    return false;
}

bool process_success(const process_t *process) {
    return process != NULL && process->exited && WIFEXITED(process->status) &&
           WEXITSTATUS(process->status) == 0;
}

int process_exit_code(const process_t *process) {
    if (process == NULL || !process->exited || !WIFEXITED(process->status)) {
        return -1;
    }

    return WEXITSTATUS(process->status);
}

bool process_group_spawn(process_group_t *group, const process_cmd_t *cmd) {
    process_t process;

    if (group == NULL) {
        return false;
    }

    if (!process__grow((void **)&group->data, &group->capacity, group->length,
                       sizeof(group->data[0]))) {
        return false;
    }

    if (!process_spawn_cmd(cmd, &process)) {
        return false;
    }

    group->data[group->length++] = process;
    return true;
}

bool process_group_wait(process_group_t *group) {
    bool ok = true;
    size_t i;

    if (group == NULL) {
        return false;
    }

    for (i = 0U; i < group->length; ++i) {
        if (!group->data[i].exited && !process_wait(&group->data[i])) {
            ok = false;
        }
    }

    return ok;
}

bool process_group_success(const process_group_t *group) {
    size_t i;

    if (group == NULL) {
        return false;
    }

    for (i = 0U; i < group->length; ++i) {
        if (!process_success(&group->data[i])) {
            return false;
        }
    }

    return true;
}

void process_group_destroy(process_group_t *group) {
    if (group == NULL) {
        return;
    }

    free(group->data);
    memset(group, 0, sizeof(*group));
}

static bool process__run_with_args(strview_t program, const strview_t *args,
                                   size_t count, bool silent) {
    bool ok = false;
    FILE *devnull = NULL;
    process_cmd_t cmd = process_cmd_create(program);
    process_t process;

    if (silent) {
        devnull = fopen("/dev/null", "r+");
        if (devnull == NULL) {
            goto defer;
        }

        process_cmd_stdin(&cmd, devnull);
        process_cmd_stdout(&cmd, devnull);
        process_cmd_stderr(&cmd, devnull);
    }

    if (!process_cmd_args_array(&cmd, args, count)) {
        goto defer;
    }

    if (!process_run_cmd(&cmd, &process)) {
        goto defer;
    }

    ok = true;

defer:
    process_cmd_destroy(&cmd);
    if (devnull != NULL) {
        fclose(devnull);
    }
    return ok;
}

bool process_run_with_args(strview_t program, const strview_t *args,
                           size_t count) {
    return process__run_with_args(program, args, count, false);
}

bool process_run_silent_with_args(strview_t program, const strview_t *args,
                                  size_t count) {
    return process__run_with_args(program, args, count, true);
}

static bool process__spawn_with_args(process_group_t *group, strview_t program,
                                     const strview_t *args, size_t count,
                                     bool silent) {
    bool ok = false;
    FILE *devnull = NULL;
    process_cmd_t cmd = process_cmd_create(program);

    if (silent) {
        devnull = fopen("/dev/null", "r+");
        if (devnull == NULL) {
            goto defer;
        }

        process_cmd_stdin(&cmd, devnull);
        process_cmd_stdout(&cmd, devnull);
        process_cmd_stderr(&cmd, devnull);
    }

    if (!process_cmd_args_array(&cmd, args, count)) {
        goto defer;
    }

    ok = process_group_spawn(group, &cmd);

defer:
    process_cmd_destroy(&cmd);
    if (devnull != NULL) {
        fclose(devnull);
    }
    return ok;
}

bool process_spawn_with_args(process_group_t *group, strview_t program,
                             const strview_t *args, size_t count) {
    return process__spawn_with_args(group, program, args, count, false);
}

bool process_spawn_silent_with_args(process_group_t *group, strview_t program,
                                    const strview_t *args, size_t count) {
    return process__spawn_with_args(group, program, args, count, true);
}

#endif

#endif

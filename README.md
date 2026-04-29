# process

Small single-header process library for C.

`process.h` helps you run external commands from C code using a compact API:

- `process_run(...)` starts a command and waits for it to finish.
- `process_spawn(...)` starts a command asynchronously and stores it in a process group.
- `process_run_silent(...)` and `process_spawn_silent(...)` redirect stdin, stdout, and stderr to `/dev/null`.
- `process_cmd_t` is available when you need a command builder with custom stdio.

The library is currently POSIX-only. It uses `fork`, `execvp`, `waitpid`, and `dup2`.

## Quick Start

In one C file, define the implementations before including the headers:

```c
#define STRVIEW_IMPLEMENTATION
#include "strview.h"

#define PROCESS_IMPLEMENTATION
#include "process.h"
```

In other files, include only the declarations:

```c
#include "strview.h"
#include "process.h"
```

The examples below use a small alias for string literals:

```c
#define sv(cstr) STRVIEW_LIT(cstr)
```

## Run A Command

`process_run` runs a command synchronously. It returns `true` only when the
process exits successfully with code `0`.

```c
#define STRVIEW_IMPLEMENTATION
#include "strview.h"

#define PROCESS_IMPLEMENTATION
#include "process.h"

#include <stdio.h>

#define sv(cstr) STRVIEW_LIT(cstr)

int main(void) {
    if (!process_run(sv("cc"), sv("--version"))) {
        printf("command failed\n");
        return 1;
    }

    return 0;
}
```

## Run Silently

Use `process_run_silent` when you want to suppress all command output.

```c
if (!process_run_silent(sv("sh"), sv("-c"), sv("test -f process.h"))) {
    printf("process.h was not found\n");
}
```

Silent commands redirect stdin, stdout, and stderr to `/dev/null`.

## Run Without Arguments

Use the `0` variants for commands that do not need arguments:

```c
if (!process_run0(sv("pwd"))) {
    printf("pwd failed\n");
}

if (!process_run0_silent(sv("true"))) {
    printf("true failed\n");
}
```

## Spawn Async Commands

`process_spawn` starts a command and returns immediately. Spawned processes are
stored in a `process_group_t`, which you can wait on later.

```c
process_group_t group = {0};

if (!process_spawn(&group, sv("sh"), sv("-c"), sv("sleep 1"))) {
    printf("failed to spawn first command\n");
}

if (!process_spawn(&group, sv("sh"), sv("-c"), sv("sleep 2"))) {
    printf("failed to spawn second command\n");
}

if (!process_group_wait(&group)) {
    printf("failed while waiting for child processes\n");
}

if (!process_group_success(&group)) {
    printf("at least one child exited with a non-zero status\n");
}

process_group_destroy(&group);
```

There are silent async helpers too:

```c
process_group_t group = {0};

process_spawn_silent(&group, sv("make"), sv("check"));
process_group_wait(&group);
process_group_destroy(&group);
```

## Use The Command Builder

The simple `process_run` and `process_spawn` macros are best for short commands.
Use `process_cmd_t` when you want to build a command step by step or redirect
stdio yourself.

```c
process_cmd_t cmd = process_cmd_create(sv("sh"));
process_cmd_args(&cmd, sv("-c"), sv("printf hello > /tmp/process-example.txt"));

process_t process;
if (!process_run_cmd(&cmd, &process)) {
    printf("command failed with exit code %d\n", process_exit_code(&process));
}

process_cmd_destroy(&cmd);
```

## Redirect Output

You can attach `FILE *` handles to stdin, stdout, or stderr before spawning.

```c
FILE *out = fopen("ls.txt", "w");
if (out == NULL) {
    return 1;
}

process_cmd_t cmd = process_cmd_create(sv("ls"));
process_cmd_args(&cmd, sv("-la"));
process_cmd_stdout(&cmd, out);

process_t process;
bool ok = process_run_cmd(&cmd, &process);

process_cmd_destroy(&cmd);
fclose(out);

if (!ok) {
    return 1;
}
```

## API Naming

The public naming rule is intentionally small:

- `run` means start the process and wait for it.
- `spawn` means start the process and return without waiting.
- `silent` means redirect stdin, stdout, and stderr to `/dev/null`.
- `cmd` means use the command-builder API.
- `group` means manage multiple async processes.

## Notes

- Arguments are passed directly to `execvp`; no shell is used unless you run a
  shell yourself, such as `process_run(sv("sh"), sv("-c"), sv("echo hello"))`.
- `process_run(...)` returns `false` for spawn/wait errors and for non-zero exit
  codes.
- `process_wait(...)` only reports whether waiting worked. Use
  `process_success(...)` or `process_exit_code(...)` to inspect the result.
- Destroy command builders with `process_cmd_destroy(...)`.
- Destroy process groups with `process_group_destroy(...)`.

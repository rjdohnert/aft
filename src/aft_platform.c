#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#define _CRT_SECURE_NO_WARNINGS
#include "aft_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

void aft_sleep_milliseconds(unsigned milliseconds) {
#ifdef _WIN32
    Sleep(milliseconds);
#else
    (void)milliseconds;
#endif
}

int aft_run_compiler(const char *source_path, int cpp, char *diagnostic,
                     unsigned diagnostic_size) {
#ifdef _WIN32
    const char *compiler = cpp ? "clang++" : "clang";
    const char *arguments[] = {
        compiler, "-fsyntax-only", source_path, NULL
    };
#else
    const char *arguments[] = {
        "cc", "-x", cpp ? "c++" : "c", "-fsyntax-only", source_path, NULL
    };
#endif
    return aft_run_process(arguments, diagnostic, diagnostic_size);
}

int aft_run_program(const char *executable_path, char *output,
                    unsigned output_size) {
#ifdef _WIN32
    const char *arguments[] = {executable_path, NULL};
#else
    char local_path[4096];
    const char *path = executable_path;
    if (!strchr(executable_path, '/')) {
        snprintf(local_path, sizeof(local_path), "./%s", executable_path);
        path = local_path;
    }
    const char *arguments[] = {path, NULL};
#endif
    return aft_run_process(arguments, output, output_size);
}

static void append_output(char *output, unsigned output_size, size_t *length,
                          const char *data, size_t data_size) {
    if (!output || output_size == 0 || *length >= output_size - 1) return;
    size_t available = (size_t)output_size - *length - 1;
    if (data_size > available) data_size = available;
    memcpy(output + *length, data, data_size);
    *length += data_size;
    output[*length] = '\0';
}

#ifdef _WIN32
static wchar_t *utf8_to_wide(const char *text) {
    int length = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (length <= 0) return NULL;
    wchar_t *wide = malloc((size_t)length * sizeof(*wide));
    if (wide && !MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, length)) {
        free(wide);
        return NULL;
    }
    return wide;
}

static int append_wide_argument(wchar_t *line, size_t capacity, size_t *used,
                                const wchar_t *argument, int separator) {
    if (separator && *used + 1 >= capacity) return 0;
    if (separator) line[(*used)++] = L' ';
    size_t backslashes = 0;
    int needs_quotes = wcschr(argument, L' ') || wcschr(argument, L'\t') ||
                      !*argument;
    if (needs_quotes && *used + 1 >= capacity) return 0;
    if (needs_quotes) line[(*used)++] = L'"';
    for (const wchar_t *p = argument; ; p++) {
        if (*p == L'\\') {
            backslashes++;
        } else if (*p == L'"') {
            size_t count = backslashes * 2 + 1;
            if (*used + count >= capacity) return 0;
            while (count--) line[(*used)++] = L'\\';
            line[(*used)++] = *p;
            backslashes = 0;
        } else {
            size_t count = backslashes;
            if (*p == L'\0' && needs_quotes) count *= 2;
            if (*used + count + 1 >= capacity) return 0;
            while (count--) line[(*used)++] = L'\\';
            if (*p == L'\0') break;
            line[(*used)++] = *p;
            backslashes = 0;
        }
    }
    if (needs_quotes) line[(*used)++] = L'"';
    line[*used] = L'\0';
    return 1;
}

static wchar_t *make_windows_command_line(const char *const *arguments) {
    size_t capacity = 32768;
    wchar_t *line = malloc(capacity * sizeof(*line));
    if (!line) return NULL;
    size_t used = 0;
    for (int index = 0; arguments[index]; index++) {
        wchar_t *argument = utf8_to_wide(arguments[index]);
        if (!argument ||
            !append_wide_argument(line, capacity, &used, argument,
                                  index != 0)) {
            free(argument);
            free(line);
            return NULL;
        }
        free(argument);
    }
    return line;
}
#endif

int aft_run_process(const char *const *arguments, char *output,
                    unsigned output_size) {
    if (!arguments || !arguments[0]) return -1;
    if (output && output_size) output[0] = '\0';
    size_t length = 0;
#ifdef _WIN32
    wchar_t *command_line = make_windows_command_line(arguments);
    if (!command_line) return -1;
    STARTUPINFOW startup;
    PROCESS_INFORMATION process;
    memset(&startup, 0, sizeof(startup));
    memset(&process, 0, sizeof(process));
    startup.cb = sizeof(startup);
    HANDLE read_pipe = NULL;
    HANDLE write_pipe = NULL;
    if (output) {
        SECURITY_ATTRIBUTES security = {
            sizeof(security), NULL, TRUE
        };
        if (!CreatePipe(&read_pipe, &write_pipe, &security, 0) ||
            !SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0)) {
            if (read_pipe) CloseHandle(read_pipe);
            if (write_pipe) CloseHandle(write_pipe);
            free(command_line);
            return -1;
        }
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = write_pipe;
        startup.hStdError = write_pipe;
    }
    BOOL created = CreateProcessW(NULL, command_line, NULL, NULL,
                                  output != NULL, 0, NULL, NULL,
                                  &startup, &process);
    free(command_line);
    if (!created) {
        if (read_pipe) CloseHandle(read_pipe);
        if (write_pipe) CloseHandle(write_pipe);
        return -1;
    }
    if (write_pipe) CloseHandle(write_pipe);
    if (output) {
        char chunk[512];
        DWORD bytes = 0;
        while (ReadFile(read_pipe, chunk, sizeof(chunk), &bytes, NULL) &&
               bytes)
            append_output(output, output_size, &length, chunk, bytes);
        CloseHandle(read_pipe);
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD status = (DWORD)-1;
    GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return (int)status;
#else
    int descriptors[2] = {-1, -1};
    if (output && pipe(descriptors) != 0) return -1;
    pid_t child = fork();
    if (child < 0) {
        if (descriptors[0] >= 0) close(descriptors[0]);
        if (descriptors[1] >= 0) close(descriptors[1]);
        return -1;
    }
    if (child == 0) {
        if (output) {
            close(descriptors[0]);
            if (dup2(descriptors[1], STDOUT_FILENO) < 0 ||
                dup2(descriptors[1], STDERR_FILENO) < 0)
                _exit(127);
            close(descriptors[1]);
        }
        execvp(arguments[0], (char *const *)arguments);
        _exit(errno == ENOENT ? 127 : 126);
    }
    if (output) {
        close(descriptors[1]);
        char chunk[512];
        ssize_t bytes;
        while ((bytes = read(descriptors[0], chunk, sizeof(chunk))) > 0)
            append_output(output, output_size, &length, chunk,
                          (size_t)bytes);
        close(descriptors[0]);
    }
    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited != child) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
#endif
}

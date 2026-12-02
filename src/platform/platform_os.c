#include "platform_os.h"

#if defined(__unix__) || defined(__APPLE__)

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach/mach_time.h>
#endif

#if defined(__APPLE__) && defined(__aarch64__) && defined(MAP_JIT)
#include <pthread.h>
#define LR_PLATFORM_CAN_USE_MAP_JIT 1
#else
#define LR_PLATFORM_CAN_USE_MAP_JIT 0
#endif

int lr_platform_mkstemp(const char *prefix, char **out_path) {
    const char *dir = getenv("TMPDIR");
    char *path;
    size_t dir_len, prefix_len;
    int fd, saved_errno;

    if (!out_path || !prefix || !prefix[0] || strchr(prefix, '/')) {
        errno = EINVAL;
        return -1;
    }
    *out_path = NULL;
    if (!dir || !dir[0])
        dir = "/tmp";
    dir_len = strlen(dir);
    prefix_len = strlen(prefix);
    if (dir_len > SIZE_MAX - prefix_len - 8) {
        errno = ENAMETOOLONG;
        return -1;
    }
    path = malloc(dir_len + prefix_len + 8);
    if (!path)
        return -1;
    snprintf(path, dir_len + prefix_len + 8, "%s/%sXXXXXX", dir, prefix);
    fd = mkstemp(path);
    if (fd < 0) {
        saved_errno = errno;
        free(path);
        errno = saved_errno;
        return -1;
    }
    *out_path = path;
    return fd;
}

FILE *lr_platform_tmpfile(void) {
    char *path = NULL;
    FILE *stream;
    int fd = lr_platform_mkstemp("liric_stream_", &path);
    int saved_errno;

    if (fd < 0)
        return NULL;
    if (unlink(path) != 0) {
        saved_errno = errno;
        close(fd);
        free(path);
        errno = saved_errno;
        return NULL;
    }
    free(path);
    stream = fdopen(fd, "w+b");
    if (!stream) {
        saved_errno = errno;
        close(fd);
        errno = saved_errno;
    }
    return stream;
}

void *lr_platform_alloc_jit_code(size_t len, bool *out_map_jit_enabled) {
    void *map = MAP_FAILED;

    if (out_map_jit_enabled)
        *out_map_jit_enabled = false;

#if LR_PLATFORM_CAN_USE_MAP_JIT
    int prot = PROT_READ | PROT_WRITE;
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
    prot |= PROT_EXEC;
    flags |= MAP_JIT;
    map = mmap(NULL, len, prot, flags, -1, 0);
    if (map != MAP_FAILED) {
        pthread_jit_write_protect_np(0);
        if (out_map_jit_enabled)
            *out_map_jit_enabled = true;
        return map;
    }
#endif

    map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (map == MAP_FAILED)
        return NULL;
    return map;
}

void *lr_platform_alloc_rw(size_t len) {
    void *map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (map == MAP_FAILED)
        return NULL;
    return map;
}

int lr_platform_free_pages(void *ptr, size_t len) {
    if (!ptr || len == 0)
        return -1;
    return munmap(ptr, len);
}

int lr_platform_jit_make_writable(void *code, size_t len, bool map_jit_enabled) {
    if (!code || len == 0)
        return -1;
    if (map_jit_enabled) {
#if LR_PLATFORM_CAN_USE_MAP_JIT
        pthread_jit_write_protect_np(0);
        return 0;
#else
        return -1;
#endif
    }
    return mprotect(code, len, PROT_READ | PROT_WRITE);
}

int lr_platform_jit_make_executable(void *code, size_t len, bool map_jit_enabled,
                                    const void *clear_begin, const void *clear_end) {
    if (!code || len == 0)
        return -1;
    if (clear_begin && clear_end && clear_begin < clear_end) {
        __builtin___clear_cache((char *)clear_begin, (char *)clear_end);
    }
    if (map_jit_enabled) {
#if LR_PLATFORM_CAN_USE_MAP_JIT
        pthread_jit_write_protect_np(1);
        return 0;
#else
        return -1;
#endif
    }
    return mprotect(code, len, PROT_READ | PROT_EXEC);
}

uint64_t lr_platform_time_ns(void) {
#if defined(__APPLE__)
    static mach_timebase_info_data_t info = {0, 0};
    if (info.denom == 0)
        mach_timebase_info(&info);
    uint64_t t = mach_absolute_time();
    return (uint64_t)((__uint128_t)t * info.numer / info.denom);
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
#endif
}

void *lr_platform_dlopen(const char *path) {
    if (!path || !path[0])
        return NULL;
    return dlopen(path, RTLD_NOW | RTLD_GLOBAL);
}

int lr_platform_dlclose(void *handle) {
    if (!handle)
        return -1;
    return dlclose(handle);
}

void *lr_platform_dlsym(void *handle, const char *name) {
    if (!handle || !name || !name[0])
        return NULL;
    return dlsym(handle, name);
}

void *lr_platform_dlsym_default(const char *name) {
    if (!name || !name[0])
        return NULL;
#if defined(RTLD_DEFAULT)
    return dlsym(RTLD_DEFAULT, name);
#else
    void *handle = dlopen(NULL, RTLD_NOW | RTLD_GLOBAL);
    void *sym = NULL;
    if (!handle)
        return NULL;
    sym = dlsym(handle, name);
    (void)dlclose(handle);
    return sym;
#endif
}

int lr_platform_run_process(char *const argv[], bool quiet, int *out_status) {
    if (!argv || !argv[0])
        return -1;

    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        if (quiet) {
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                (void)dup2(devnull, STDOUT_FILENO);
                (void)dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
        }
        execvp(argv[0], argv);
        _exit(127);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            return -1;
    }

    if (out_status) {
        if (WIFEXITED(status)) {
            *out_status = WEXITSTATUS(status);
        } else if (WIFSIGNALED(status)) {
            *out_status = 128 + WTERMSIG(status);
        } else {
            *out_status = -1;
        }
    }
    return 0;
}

#else

int lr_platform_mkstemp(const char *prefix, char **out_path) {
    (void)prefix;
    if (out_path)
        *out_path = NULL;
    return -1;
}

FILE *lr_platform_tmpfile(void) {
    return NULL;
}

void *lr_platform_alloc_jit_code(size_t len, bool *out_map_jit_enabled) {
    (void)len;
    if (out_map_jit_enabled)
        *out_map_jit_enabled = false;
    return NULL;
}

void *lr_platform_alloc_rw(size_t len) {
    (void)len;
    return NULL;
}

int lr_platform_free_pages(void *ptr, size_t len) {
    (void)ptr;
    (void)len;
    return -1;
}

int lr_platform_jit_make_writable(void *code, size_t len, bool map_jit_enabled) {
    (void)code;
    (void)len;
    (void)map_jit_enabled;
    return -1;
}

int lr_platform_jit_make_executable(void *code, size_t len, bool map_jit_enabled,
                                    const void *clear_begin, const void *clear_end) {
    (void)code;
    (void)len;
    (void)map_jit_enabled;
    (void)clear_begin;
    (void)clear_end;
    return -1;
}

uint64_t lr_platform_time_ns(void) {
    return 0;
}

void *lr_platform_dlopen(const char *path) {
    (void)path;
    return NULL;
}

int lr_platform_dlclose(void *handle) {
    (void)handle;
    return -1;
}

void *lr_platform_dlsym(void *handle, const char *name) {
    (void)handle;
    (void)name;
    return NULL;
}

void *lr_platform_dlsym_default(const char *name) {
    (void)name;
    return NULL;
}

int lr_platform_run_process(char *const argv[], bool quiet, int *out_status) {
    (void)argv;
    (void)quiet;
    if (out_status)
        *out_status = -1;
    return -1;
}

#endif

int lr_platform_read_file(const char *path, uint8_t **out_data, size_t *out_len) {
    FILE *f = NULL;
    long len = 0;
    uint8_t *buf = NULL;
    size_t nread = 0;
    if (!path || !path[0] || !out_data || !out_len)
        return -1;
    f = fopen(path, "rb");
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    len = ftell(f);
    if (len <= 0) {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    buf = (uint8_t *)malloc((size_t)len);
    if (!buf) {
        fclose(f);
        return -1;
    }
    nread = fread(buf, 1, (size_t)len, f);
    fclose(f);
    if (nread != (size_t)len) {
        free(buf);
        return -1;
    }
    *out_data = buf;
    *out_len = nread;
    return 0;
}

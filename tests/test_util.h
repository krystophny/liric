#ifndef LIRIC_TEST_UTIL_H
#define LIRIC_TEST_UTIL_H

#include <stdio.h>
#include <stdlib.h>

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "  FAIL: %s (line %d)\n", msg, __LINE__); \
        return 1; \
    } \
} while (0)

#define TEST_ASSERT_EQ(a, b, msg) do { \
    long long _a = (long long)(a), _b = (long long)(b); \
    if (_a != _b) { \
        fprintf(stderr, "  FAIL: %s: got %lld, expected %lld (line %d)\n", \
                msg, _a, _b, __LINE__); \
        return 1; \
    } \
} while (0)

/* Scratch files live under TMPDIR so that sandboxes with a read-only /tmp
   work and concurrent runs from separate TMPDIRs do not collide. */
static inline const char *test_tmp_dir(void) {
    const char *dir = getenv("TMPDIR");
    return (dir && dir[0]) ? dir : "/tmp";
}

/* Writes TMPDIR/name into buf, which may then serve as a mkstemp template. */
static inline char *test_tmp_path_into(char *buf, size_t cap, const char *name) {
    snprintf(buf, cap, "%s/%s", test_tmp_dir(), name);
    return buf;
}

/* Returns TMPDIR/name from a small ring of buffers, enough for the paths one
   test holds at a time. */
static inline const char *test_tmp_path(const char *name) {
    static char bufs[8][4096];
    static unsigned next;
    char *buf = bufs[next++ % 8];
    return test_tmp_path_into(buf, sizeof(bufs[0]), name);
}

#endif

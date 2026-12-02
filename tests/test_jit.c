#include "../src/arena.h"
#include "../src/ir.h"
#include "../src/ll_parser.h"
#include "../src/jit.h"
#include "../src/objfile.h"
#include "../src/llvm_backend.h"
#include "../src/platform/platform.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdarg.h>

#if defined(_WIN32)
static int lr_test_setenv(const char *name, const char *value, int overwrite) {
    if (!name || !name[0] || strchr(name, '='))
        return -1;
    if (!overwrite && getenv(name))
        return 0;
    return _putenv_s(name, value ? value : "");
}

static int lr_test_unsetenv(const char *name) {
    if (!name || !name[0] || strchr(name, '='))
        return -1;
    return _putenv_s(name, "");
}
#else
static int lr_test_setenv(const char *name, const char *value, int overwrite) {
    return setenv(name, value, overwrite);
}

static int lr_test_unsetenv(const char *name) {
    return unsetenv(name);
}
#endif

#include "test_util.h"

static lr_module_t *parse(const char *src, lr_arena_t *arena) {
    char err[256] = {0};
    lr_module_t *m = lr_parse_ll_text(src, strlen(src), arena, err, sizeof(err));
    if (!m) fprintf(stderr, "  parse error: %s\n", err);
    return m;
}

static char g_vararg_capture_a0;
static char g_vararg_capture_a3;
static char g_vararg_capture_a4;
static char g_vararg_capture_v0;
static char g_vararg_capture_v1;
static char g_vararg_capture_v2;
static int64_t g_vararg_capture_result_size;

static uintptr_t lr_test_capture_complex_vararg(
    const void *a0, const void *a1, int64_t a2,
    const void *a3, const void *a4, int32_t a5, int32_t a6, ...) {
    va_list ap;
    const void *v0;
    const void *v1;
    const void *v2;

    va_start(ap, a6);
    v0 = va_arg(ap, const void *);
    v1 = va_arg(ap, const void *);
    v2 = va_arg(ap, const void *);
    va_end(ap);

    if (a0 != &g_vararg_capture_a0 || a1 != NULL || a2 != 11 ||
        a3 != &g_vararg_capture_a3 || a4 != &g_vararg_capture_a4 ||
        a5 != 22 || a6 != 33 || v0 != &g_vararg_capture_v0 ||
        v1 != &g_vararg_capture_v1 || v2 != &g_vararg_capture_v2)
        return 0;
    return (uintptr_t)a0;
}

static int require_intrinsic_blob(const char *name) {
    lr_platform_intrinsic_info_t info;
    if (lr_platform_intrinsic_lookup(name, &info) != 0 && info.has_blob)
        return 1;
    fprintf(stderr, "  note: skipping intrinsic test (unsupported on this platform): %s\n", name);
    return 0;
}

static int set_parallel_prefetch_env(const char *value, char **old_value, int *had_old_value) {
    const char *prev = getenv("LIRIC_JIT_MAT_THREADS");
    *had_old_value = (prev != NULL);
    *old_value = NULL;
    if (prev) {
        *old_value = strdup(prev);
        if (!*old_value)
            return -1;
    }
    if (lr_test_setenv("LIRIC_JIT_MAT_THREADS", value, 1) != 0) {
        free(*old_value);
        *old_value = NULL;
        *had_old_value = 0;
        return -1;
    }
    return 0;
}

static void restore_parallel_prefetch_env(char *old_value, int had_old_value) {
    if (had_old_value) {
        (void)lr_test_setenv("LIRIC_JIT_MAT_THREADS",
                             old_value ? old_value : "1", 1);
    } else {
        (void)lr_test_unsetenv("LIRIC_JIT_MAT_THREADS");
    }
    free(old_value);
}

static int set_lazy_materialization_env(const char *value, char **old_value, int *had_old_value) {
    const char *prev = getenv("LIRIC_JIT_LAZY");
    *had_old_value = (prev != NULL);
    *old_value = NULL;
    if (prev) {
        *old_value = strdup(prev);
        if (!*old_value)
            return -1;
    }
    if (lr_test_setenv("LIRIC_JIT_LAZY", value, 1) != 0) {
        free(*old_value);
        *old_value = NULL;
        *had_old_value = 0;
        return -1;
    }
    return 0;
}

static void restore_lazy_materialization_env(char *old_value, int had_old_value) {
    if (had_old_value) {
        (void)lr_test_setenv("LIRIC_JIT_LAZY",
                             old_value ? old_value : "0", 1);
    } else {
        (void)lr_test_unsetenv("LIRIC_JIT_LAZY");
    }
    free(old_value);
}

static int set_compile_mode_env(const char *value, char **old_value, int *had_old_value) {
    const char *prev = getenv("LIRIC_COMPILE_MODE");
    *had_old_value = (prev != NULL);
    *old_value = NULL;
    if (prev) {
        *old_value = strdup(prev);
        if (!*old_value)
            return -1;
    }
    if (value) {
        if (lr_test_setenv("LIRIC_COMPILE_MODE", value, 1) != 0) {
            free(*old_value);
            *old_value = NULL;
            *had_old_value = 0;
            return -1;
        }
    } else if (lr_test_unsetenv("LIRIC_COMPILE_MODE") != 0) {
        free(*old_value);
        *old_value = NULL;
        *had_old_value = 0;
        return -1;
    }
    return 0;
}

static void restore_compile_mode_env(char *old_value, int had_old_value) {
    if (had_old_value) {
        (void)lr_test_setenv("LIRIC_COMPILE_MODE",
                             old_value ? old_value : "isel", 1);
    } else {
        (void)lr_test_unsetenv("LIRIC_COMPILE_MODE");
    }
    free(old_value);
}

static int append_ir(char *buf, size_t cap, size_t *pos, const char *fmt, ...) {
    if (*pos >= cap)
        return -1;

    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + *pos, cap - *pos, fmt, ap);
    va_end(ap);

    if (n < 0)
        return -1;
    if ((size_t)n >= cap - *pos)
        return -1;

    *pos += (size_t)n;
    return 0;
}

static int prefetch_mid1_stub(void) {
    return 41;
}

static int cache_override_symbol_one(void) {
    return 1;
}

static int cache_override_symbol_nine(void) {
    return 9;
}

static int check_vararg_double_no_decl(const char *tag, ...) {
    va_list ap;
    double x;
    (void)tag;
    va_start(ap, tag);
    x = va_arg(ap, double);
    va_end(ap);
    return x == 1.5 ? 1234 : -1;
}

static int check_vararg_stack_after_named7(void *a, void *b, void *c,
                                           void *d, void *e, void *f,
                                           int64_t tag, ...) {
    va_list ap;
    const char *s;
    int64_t len;
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)tag;
    va_start(ap, tag);
    s = va_arg(ap, const char *);
    len = va_arg(ap, int64_t);
    va_end(ap);
    if (!s || len != 3)
        return -1;
    return (s[0] == 'H' && s[1] == 'H' && s[2] == 'H') ? 777 : -1;
}

static int64_t check_vararg_formatter_shape(const void *a0, const void *a1,
                                            int64_t a2, const void *a3,
                                            int64_t *a4, int32_t a5,
                                            int32_t a6, ...) {
    va_list ap;
    int64_t sum = 0;
    int expected = 1;

    if (a0 != &g_vararg_capture_a0 || a1 != NULL || a2 != 0 ||
        a3 != &g_vararg_capture_a3 || a4 == NULL ||
        a5 != 0 || a6 != 0) {
        return -1;
    }

    va_start(ap, a6);
    for (expected = 1; expected <= 10; expected++) {
        const int32_t *p = va_arg(ap, const int32_t *);
        if (!p || *p != expected) {
            va_end(ap);
            return -1;
        }
        sum += *p;
    }
    va_end(ap);

    *a4 = 123;
    return sum;
}

int test_jit_add_symbol_updates_cached_lookup(void) {
    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    lr_jit_add_symbol(jit, "cached_override", (void *)(uintptr_t)&cache_override_symbol_one);

    typedef int (*fn_t)(void);
    fn_t fn = NULL;
    LR_JIT_GET_FN(fn, jit, "cached_override");
    TEST_ASSERT(fn != NULL, "first lookup resolves symbol");
    TEST_ASSERT_EQ(fn(), 1, "first symbol implementation is called");

    lr_jit_add_symbol(jit, "cached_override", (void *)(uintptr_t)&cache_override_symbol_nine);

    fn = NULL;
    LR_JIT_GET_FN(fn, jit, "cached_override");
    TEST_ASSERT(fn != NULL, "second lookup resolves symbol");
    TEST_ASSERT_EQ(fn(), 9, "updated symbol implementation is called");

    lr_jit_destroy(jit);
    return 0;
}

int test_jit_ret_42(void) {
    const char *src = "define i32 @f() {\nentry:\n  ret i32 42\n}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "f");
    TEST_ASSERT(fn != NULL, "function lookup");

    int result = fn();
    TEST_ASSERT_EQ(result, 42, "f() returns 42");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_mode_llvm_contract(void) {
    const char *src = "define i32 @f() {\nentry:\n  ret i32 42\n}\n";
    char *old_mode = NULL;
    int had_old_mode = 0;
    int status = 1;
    lr_arena_t *arena = NULL;
    lr_module_t *m = NULL;
    lr_jit_t *jit = NULL;

    if (set_compile_mode_env("llvm", &old_mode, &had_old_mode) != 0) {
        fprintf(stderr, "  FAIL: set compile mode env (line %d)\n", __LINE__);
        return 1;
    }

    arena = lr_arena_create(0);
    if (!arena) {
        fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
        goto done;
    }
    m = parse(src, arena);
    if (!m) {
        fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
        goto done;
    }
    jit = lr_jit_create();
    if (!jit) {
        fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
        goto done;
    }

    int rc = lr_jit_add_module(jit, m);
#if defined(LIRIC_HAVE_REAL_LLVM_BACKEND) && LIRIC_HAVE_REAL_LLVM_BACKEND
    if (lr_llvm_jit_is_available()) {
        if (rc != 0) {
            fprintf(stderr, "  FAIL: llvm mode jit expected success (line %d)\n", __LINE__);
            goto done;
        }
        typedef int (*fn_t)(void);
        fn_t fn = NULL;
        LR_JIT_GET_FN(fn, jit, "f");
        if (!fn) {
            fprintf(stderr, "  FAIL: llvm mode function lookup (line %d)\n", __LINE__);
            goto done;
        }
        if (fn() != 42) {
            fprintf(stderr, "  FAIL: llvm mode execution result (line %d)\n", __LINE__);
            goto done;
        }
    } else if (rc == 0) {
        fprintf(stderr, "  FAIL: llvm mode jit expected failure without LLJIT API (line %d)\n",
                __LINE__);
        goto done;
    }
#else
    if (rc == 0) {
        fprintf(stderr, "  FAIL: llvm mode jit expected failure when backend disabled (line %d)\n",
                __LINE__);
        goto done;
    }
#endif

    status = 0;

done:
    if (jit)
        lr_jit_destroy(jit);
    if (arena)
        lr_arena_destroy(arena);
    restore_compile_mode_env(old_mode, had_old_mode);
    return status;
}

int test_jit_lazy_repeated_lookup_returns_ready_symbol(void) {
    const char *src = "define i32 @f() {\nentry:\n  ret i32 42\n}\n";
    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena = lr_arena_create(0);
    lr_jit_t *jit = NULL;
    if (!arena) {
        fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
        goto done;
    }

    lr_module_t *m = parse(src, arena);
    if (!m) {
        fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
        goto done;
    }

    jit = lr_jit_create();
    if (!jit) {
        fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
        goto done;
    }

    if (lr_jit_add_module(jit, m) != 0) {
        fprintf(stderr, "  FAIL: jit add module (line %d)\n", __LINE__);
        goto done;
    }

    typedef int (*fn_t)(void);
    fn_t first = NULL;
    LR_JIT_GET_FN(first, jit, "f");
    if (!first) {
        fprintf(stderr, "  FAIL: first lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (first() != 42) {
        fprintf(stderr, "  FAIL: first call result (line %d)\n", __LINE__);
        goto done;
    }

    fn_t second = NULL;
    LR_JIT_GET_FN(second, jit, "f");
    if (!second) {
        fprintf(stderr, "  FAIL: second lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (second != first) {
        fprintf(stderr, "  FAIL: repeated lookup returns same address (line %d)\n", __LINE__);
        goto done;
    }
    if (second() != 42) {
        fprintf(stderr, "  FAIL: second call result (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit)
        lr_jit_destroy(jit);
    if (arena)
        lr_arena_destroy(arena);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_add_args(void) {
    const char *src =
        "define i32 @add(i32 %a, i32 %b) {\n"
        "entry:\n"
        "  %c = add i32 %a, %b\n"
        "  ret i32 %c\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int, int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "add");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(10, 32), 42, "add(10, 32) == 42");
    TEST_ASSERT_EQ(fn(-5, 5), 0, "add(-5, 5) == 0");
    TEST_ASSERT_EQ(fn(0, 0), 0, "add(0, 0) == 0");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_arithmetic(void) {
    const char *src =
        "define i32 @arith(i32 %a, i32 %b) {\n"
        "entry:\n"
        "  %sum = add i32 %a, %b\n"
        "  %prod = mul i32 %sum, %b\n"
        "  %diff = sub i32 %prod, %a\n"
        "  ret i32 %diff\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int, int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "arith");
    TEST_ASSERT(fn != NULL, "function lookup");

    /* arith(3, 4) = (3+4)*4 - 3 = 28 - 3 = 25 */
    TEST_ASSERT_EQ(fn(3, 4), 25, "arith(3,4) == 25");
    /* arith(10, 2) = (10+2)*2 - 10 = 24 - 10 = 14 */
    TEST_ASSERT_EQ(fn(10, 2), 14, "arith(10,2) == 14");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_icmp(void) {
    const char *src =
        "define i32 @max(i32 %a, i32 %b) {\n"
        "entry:\n"
        "  %cmp = icmp sgt i32 %a, %b\n"
        "  %r = select i1 %cmp, i32 %a, i32 %b\n"
        "  ret i32 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int, int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "max");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(5, 3), 5, "max(5,3) == 5");
    TEST_ASSERT_EQ(fn(3, 5), 5, "max(3,5) == 5");
    TEST_ASSERT_EQ(fn(7, 7), 7, "max(7,7) == 7");
    TEST_ASSERT_EQ(fn(-1, -5), -1, "max(-1,-5) == -1");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_select_immediate_zero(void) {
    const char *src =
        "define i64 @pick(i64 %x) {\n"
        "entry:\n"
        "  %cond = icmp ne i64 %x, 0\n"
        "  %r = select i1 %cond, i64 7, i64 0\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef long long (*fn_t)(long long);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "pick");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(0), 0, "pick(0) == 0");
    TEST_ASSERT_EQ(fn(1), 7, "pick(1) == 7");
    TEST_ASSERT_EQ(fn(-3), 7, "pick(-3) == 7");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_branch(void) {
    const char *src =
        "define i32 @abs(i32 %x) {\n"
        "entry:\n"
        "  %cmp = icmp slt i32 %x, 0\n"
        "  br i1 %cmp, label %neg, label %pos\n"
        "neg:\n"
        "  %negx = sub i32 0, %x\n"
        "  br label %done\n"
        "pos:\n"
        "  br label %done\n"
        "done:\n"
        "  %r = phi i32 [%negx, %neg], [%x, %pos]\n"
        "  ret i32 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "abs");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(5), 5, "abs(5) == 5");
    TEST_ASSERT_EQ(fn(-5), 5, "abs(-5) == 5");
    TEST_ASSERT_EQ(fn(0), 0, "abs(0) == 0");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_loop(void) {
    const char *src =
        "define i32 @sum(i32 %n) {\n"
        "entry:\n"
        "  br label %loop\n"
        "loop:\n"
        "  %i = phi i32 [0, %entry], [%i_next, %loop]\n"
        "  %acc = phi i32 [0, %entry], [%acc_next, %loop]\n"
        "  %i_next = add i32 %i, 1\n"
        "  %acc_next = add i32 %acc, %i_next\n"
        "  %done = icmp eq i32 %i_next, %n\n"
        "  br i1 %done, label %exit, label %loop\n"
        "exit:\n"
        "  ret i32 %acc_next\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "sum");
    TEST_ASSERT(fn != NULL, "function lookup");

    /* sum(10) = 1+2+...+10 = 55 */
    TEST_ASSERT_EQ(fn(10), 55, "sum(10) == 55");
    TEST_ASSERT_EQ(fn(1), 1, "sum(1) == 1");
    TEST_ASSERT_EQ(fn(100), 5050, "sum(100) == 5050");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_alloca_load_store(void) {
    const char *src =
        "define i32 @swap_add(i32 %a, i32 %b) {\n"
        "entry:\n"
        "  %pa = alloca i32\n"
        "  %pb = alloca i32\n"
        "  store i32 %a, ptr %pa\n"
        "  store i32 %b, ptr %pb\n"
        "  %va = load i32, ptr %pa\n"
        "  %vb = load i32, ptr %pb\n"
        "  %sum = add i32 %va, %vb\n"
        "  ret i32 %sum\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int, int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "swap_add");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(10, 20), 30, "swap_add(10,20) == 30");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_typeless_load_defaults_to_ptr_width(void) {
    const char *src =
        "define i64 @load42() {\n"
        "entry:\n"
        "  %p = alloca i64\n"
        "  store i64 42, ptr %p\n"
        "  %v = load i64, ptr %p\n"
        "  ret i64 %v\n"
        "}\n";
    int patched = 0;
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    for (lr_func_t *f = m->first_func; f && !patched; f = f->next) {
        for (lr_block_t *b = f->first_block; b && !patched; b = b->next) {
            for (lr_inst_t *inst = b->first; inst; inst = inst->next) {
                if (inst->op == LR_OP_LOAD) {
                    inst->type = NULL;
                    patched = 1;
                    break;
                }
            }
        }
    }
    TEST_ASSERT_EQ(patched, 1, "patched one load to typeless");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef long long (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "load42");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 42, "typeless load defaults to pointer width");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_alloca_many_static_slots(void) {
    enum { NUM_ALLOCA = 256 };
    char src[65536];
    size_t pos = 0;

    TEST_ASSERT(append_ir(src, sizeof(src), &pos,
                          "define i32 @many_static_alloca() {\n"
                          "entry:\n") == 0, "emit test header");

    for (int i = 0; i < NUM_ALLOCA; i++) {
        TEST_ASSERT(append_ir(src, sizeof(src), &pos,
                              "  %%p%d = alloca i32\n", i) == 0, "emit alloca");
    }

    for (int i = 0; i < NUM_ALLOCA; i++) {
        TEST_ASSERT(append_ir(src, sizeof(src), &pos,
                              "  store i32 %d, ptr %%p%d\n", i, i) == 0, "emit store");
    }

    TEST_ASSERT(append_ir(src, sizeof(src), &pos,
                          "  %%v0 = load i32, ptr %%p0\n"
                          "  %%v1 = load i32, ptr %%p127\n"
                          "  %%v2 = load i32, ptr %%p255\n"
                          "  %%sum01 = add i32 %%v0, %%v1\n"
                          "  %%sum = add i32 %%sum01, %%v2\n"
                          "  ret i32 %%sum\n"
                          "}\n") == 0, "emit test body");

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "many_static_alloca");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 382, "many static allocas keep distinct slots");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_forward_typed_call(void) {
    const char *src =
        "define i32 @f() {\n"
        ".entry:\n"
        "  %0 = call i32 () @g()\n"
        "  %1 = add i32 %0, 2\n"
        "  ret i32 %1\n"
        "}\n"
        "define i32 @g() {\n"
        ".entry:\n"
        "  ret i32 40\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "f");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 42, "forward typed call returns 42");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_forward_call_chain(void) {
    enum { CHAIN_LEN = 64 };
    char src[32768];
    size_t pos = 0;

    for (int i = 0; i < CHAIN_LEN; i++) {
        TEST_ASSERT(append_ir(src, sizeof(src), &pos,
                              "define i32 @chain_%d() {\n"
                              "entry:\n"
                              "  %%v = call i32 @chain_%d()\n"
                              "  %%r = add i32 %%v, 1\n"
                              "  ret i32 %%r\n"
                              "}\n",
                              i, i + 1) == 0,
                    "emit forward chain function");
    }
    TEST_ASSERT(append_ir(src, sizeof(src), &pos,
                          "define i32 @chain_%d() {\n"
                          "entry:\n"
                          "  ret i32 0\n"
                          "}\n",
                          CHAIN_LEN) == 0,
                "emit chain leaf");

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "chain_0");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), CHAIN_LEN, "forward chain computes expected depth");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_batched_module_updates(void) {
    const char *decl_src = "declare i32 @inc(i32)\n";
    const char *inc_src =
        "define i32 @inc(i32 %x) {\n"
        "entry:\n"
        "  %y = add i32 %x, 1\n"
        "  ret i32 %y\n"
        "}\n";
    const char *use_src =
        "declare i32 @inc(i32)\n"
        "define i32 @use_inc(i32 %x) {\n"
        "entry:\n"
        "  %a = call i32 @inc(i32 %x)\n"
        "  %b = call i32 @inc(i32 %a)\n"
        "  ret i32 %b\n"
        "}\n";

    lr_arena_t *decl_arena = lr_arena_create(0);
    lr_arena_t *inc_arena = lr_arena_create(0);
    lr_arena_t *use_arena = lr_arena_create(0);
    lr_module_t *decl_mod = parse(decl_src, decl_arena);
    lr_module_t *inc_mod = parse(inc_src, inc_arena);
    lr_module_t *use_mod = parse(use_src, use_arena);
    TEST_ASSERT(decl_mod != NULL, "parse declaration-only module");
    TEST_ASSERT(inc_mod != NULL, "parse definition module");
    TEST_ASSERT(use_mod != NULL, "parse use module");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    lr_jit_begin_update(jit);
    int rc = lr_jit_add_module(jit, decl_mod);
    TEST_ASSERT_EQ(rc, 0, "add declaration-only module in batch");
    rc = lr_jit_add_module(jit, inc_mod);
    TEST_ASSERT_EQ(rc, 0, "add definition module in batch");
    rc = lr_jit_add_module(jit, use_mod);
    TEST_ASSERT_EQ(rc, 0, "add use module in batch");
    lr_jit_end_update(jit);

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "use_inc");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(40), 42, "batched module updates resolve cross-module calls");

    lr_jit_destroy(jit);
    lr_arena_destroy(use_arena);
    lr_arena_destroy(inc_arena);
    lr_arena_destroy(decl_arena);
    return 0;
}

int test_jit_self_recursive_call(void) {
    const char *src =
        "define i32 @sum_to_n(i32 %n) {\n"
        "entry:\n"
        "  %is_zero = icmp eq i32 %n, 0\n"
        "  br i1 %is_zero, label %base, label %rec\n"
        "base:\n"
        "  ret i32 0\n"
        "rec:\n"
        "  %n1 = sub i32 %n, 1\n"
        "  %tail = call i32 @sum_to_n(i32 %n1)\n"
        "  %sum = add i32 %n, %tail\n"
        "  ret i32 %sum\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "sum_to_n");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(0), 0, "sum_to_n(0) == 0");
    TEST_ASSERT_EQ(fn(1), 1, "sum_to_n(1) == 1");
    TEST_ASSERT_EQ(fn(5), 15, "sum_to_n(5) == 15");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

static int shadowed_sum_to_n_host(int n) {
    return 100000 + n;
}

int test_jit_self_recursive_call_ignores_prebound_symbol(void) {
    const char *src =
        "define i32 @shadowed_sum_to_n(i32 %n) {\n"
        "entry:\n"
        "  %is_zero = icmp eq i32 %n, 0\n"
        "  br i1 %is_zero, label %base, label %rec\n"
        "base:\n"
        "  ret i32 0\n"
        "rec:\n"
        "  %n1 = sub i32 %n, 1\n"
        "  %tail = call i32 @shadowed_sum_to_n(i32 %n1)\n"
        "  %sum = add i32 %n, %tail\n"
        "  ret i32 %sum\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    lr_jit_add_symbol(jit, "shadowed_sum_to_n",
                      (void *)(uintptr_t)&shadowed_sum_to_n_host);
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "shadowed_sum_to_n");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(0), 0, "shadowed_sum_to_n(0) == 0");
    TEST_ASSERT_EQ(fn(1), 1, "shadowed_sum_to_n(1) == 1");
    TEST_ASSERT_EQ(fn(5), 15, "shadowed_sum_to_n(5) == 15");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

static int lazy_shadowed_host(void) {
    return 1234;
}

int test_jit_lazy_function_ignores_prebound_symbol(void) {
    const char *src =
        "define i32 @lazy_shadowed() {\n"
        "entry:\n"
        "  ret i32 7\n"
        "}\n";
    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena = NULL;
    lr_jit_t *jit = NULL;

    arena = lr_arena_create(0);
    if (!arena) {
        fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m = parse(src, arena);
    if (!m) {
        fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
        goto done;
    }

    jit = lr_jit_create();
    if (!jit) {
        fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
        goto done;
    }
    lr_jit_add_symbol(jit, "lazy_shadowed", (void *)(uintptr_t)&lazy_shadowed_host);

    if (lr_jit_add_module(jit, m) != 0) {
        fprintf(stderr, "  FAIL: jit add module (line %d)\n", __LINE__);
        goto done;
    }

    typedef int (*fn_t)(void);
    fn_t fn = NULL;
    LR_JIT_GET_FN(fn, jit, "lazy_shadowed");
    if (!fn) {
        fprintf(stderr, "  FAIL: function lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (fn() != 7) {
        fprintf(stderr, "  FAIL: lazy function overrides prebound symbol (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit)
        lr_jit_destroy(jit);
    if (arena)
        lr_arena_destroy(arena);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_unresolved_symbol_fails(void) {
    const char *src =
        "define i32 @f() {\n"
        "entry:\n"
        "  %0 = call i32 @missing()\n"
        "  ret i32 %0\n"
        "}\n";
    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena = NULL;
    lr_jit_t *jit = NULL;

    arena = lr_arena_create(0);
    if (!arena) {
        fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m = parse(src, arena);
    if (!m) {
        fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
        goto done;
    }

    jit = lr_jit_create();
    if (!jit) {
        fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
        goto done;
    }
    int rc = lr_jit_add_module(jit, m);
    if (rc != 0) {
        fprintf(stderr, "  FAIL: jit add module succeeds before lazy materialization (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_get_function(jit, "f") != NULL) {
        fprintf(stderr, "  FAIL: function materialization fails for unresolved symbol (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit)
        lr_jit_destroy(jit);
    if (arena)
        lr_arena_destroy(arena);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_lazy_materializes_reachable_functions_only(void) {
    const char *src =
        "define i32 @ok() {\n"
        "entry:\n"
        "  ret i32 42\n"
        "}\n"
        "define i32 @bad() {\n"
        "entry:\n"
        "  %v = call i32 @missing()\n"
        "  ret i32 %v\n"
        "}\n";
    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena = NULL;
    lr_jit_t *jit = NULL;

    arena = lr_arena_create(0);
    if (!arena) {
        fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m = parse(src, arena);
    if (!m) {
        fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
        goto done;
    }

    jit = lr_jit_create();
    if (!jit) {
        fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
        goto done;
    }
    int rc = lr_jit_add_module(jit, m);
    if (rc != 0) {
        fprintf(stderr, "  FAIL: jit add module (line %d)\n", __LINE__);
        goto done;
    }

    typedef int (*fn_t)(void);
    fn_t ok_fn = NULL;
    LR_JIT_GET_FN(ok_fn, jit, "ok");
    if (!ok_fn) {
        fprintf(stderr, "  FAIL: ok materializes (line %d)\n", __LINE__);
        goto done;
    }
    if (ok_fn() != 42) {
        fprintf(stderr, "  FAIL: ok() returns 42 (line %d)\n", __LINE__);
        goto done;
    }

    if (lr_jit_get_function(jit, "bad") != NULL) {
        fprintf(stderr, "  FAIL: bad materialization fails without breaking ok (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit)
        lr_jit_destroy(jit);
    if (arena)
        lr_arena_destroy(arena);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_parallel_prefetch_replays_pending_functions(void) {
    const char *src =
        "define i32 @g() {\n"
        "entry:\n"
        "  ret i32 40\n"
        "}\n"
        "define i32 @h() {\n"
        "entry:\n"
        "  ret i32 2\n"
        "}\n"
        "define i32 @unused() {\n"
        "entry:\n"
        "  ret i32 7\n"
        "}\n"
        "define i32 @f() {\n"
        "entry:\n"
        "  %a = call i32 @g()\n"
        "  %b = call i32 @h()\n"
        "  %r = add i32 %a, %b\n"
        "  ret i32 %r\n"
        "}\n";

    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    char *old_env = NULL;
    int had_old_env = 0;
    if (set_parallel_prefetch_env("4", &old_env, &had_old_env) != 0) {
        fprintf(stderr, "  FAIL: set parallel prefetch env (line %d)\n", __LINE__);
        restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena = NULL;
    lr_jit_t *jit = NULL;

    lr_jit_materialize_cache_invalidate_all();
    lr_jit_materialize_cache_reset_stats();

    arena = lr_arena_create(0);
    if (!arena) {
        fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m = parse(src, arena);
    if (!m) {
        fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
        goto done;
    }

    jit = lr_jit_create();
    if (!jit) {
        fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_add_module(jit, m) != 0) {
        fprintf(stderr, "  FAIL: jit add module (line %d)\n", __LINE__);
        goto done;
    }

    typedef int (*fn_t)(void);
    fn_t f_fn = NULL;
    LR_JIT_GET_FN(f_fn, jit, "f");
    if (!f_fn) {
        fprintf(stderr, "  FAIL: function f lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (f_fn() != 42) {
        fprintf(stderr, "  FAIL: f() result (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_hits() != 0) {
        fprintf(stderr, "  FAIL: internal prefetch hits are not counted (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_misses() < 1) {
        fprintf(stderr, "  FAIL: top-level materialization records miss (line %d)\n", __LINE__);
        goto done;
    }

    if (lr_jit_materialize_cache_entries() < 2) {
        fprintf(stderr, "  FAIL: prefetched dependencies populate cache (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit)
        lr_jit_destroy(jit);
    if (arena)
        lr_arena_destroy(arena);
    restore_parallel_prefetch_env(old_env, had_old_env);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_parallel_prefetch_caches_transitive_chain(void) {
    const char *src =
        "define i32 @leaf() {\n"
        "entry:\n"
        "  ret i32 39\n"
        "}\n"
        "define i32 @mid2() {\n"
        "entry:\n"
        "  %v = call i32 @leaf()\n"
        "  %r = add i32 %v, 1\n"
        "  ret i32 %r\n"
        "}\n"
        "define i32 @mid1() {\n"
        "entry:\n"
        "  %v = call i32 @mid2()\n"
        "  %r = add i32 %v, 1\n"
        "  ret i32 %r\n"
        "}\n"
        "define i32 @root() {\n"
        "entry:\n"
        "  %v = call i32 @mid1()\n"
        "  %r = add i32 %v, 1\n"
        "  ret i32 %r\n"
        "}\n"
        "define i32 @unused() {\n"
        "entry:\n"
        "  ret i32 7\n"
        "}\n";

    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    char *old_env = NULL;
    int had_old_env = 0;
    if (set_parallel_prefetch_env("4", &old_env, &had_old_env) != 0) {
        fprintf(stderr, "  FAIL: set parallel prefetch env (line %d)\n", __LINE__);
        restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena = NULL;
    lr_jit_t *jit = NULL;

    lr_jit_materialize_cache_invalidate_all();
    lr_jit_materialize_cache_reset_stats();

    arena = lr_arena_create(0);
    if (!arena) {
        fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m = parse(src, arena);
    if (!m) {
        fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
        goto done;
    }

    jit = lr_jit_create();
    if (!jit) {
        fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
        goto done;
    }

    /* Keep root materialization from recursively compiling mid1 so cache
       growth reflects prefetch reachability through mid1->mid2->leaf. */
    lr_jit_add_symbol(jit, "mid1", (void *)(uintptr_t)&prefetch_mid1_stub);

    if (lr_jit_add_module(jit, m) != 0) {
        fprintf(stderr, "  FAIL: jit add module (line %d)\n", __LINE__);
        goto done;
    }

    typedef int (*fn_t)(void);
    fn_t root_fn = NULL;
    LR_JIT_GET_FN(root_fn, jit, "root");
    if (!root_fn) {
        fprintf(stderr, "  FAIL: function root lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (root_fn() != 42) {
        fprintf(stderr, "  FAIL: root() result (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_hits() != 0) {
        fprintf(stderr, "  FAIL: internal prefetch hits are not counted (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_misses() < 1) {
        fprintf(stderr, "  FAIL: top-level materialization records miss (line %d)\n", __LINE__);
        goto done;
    }

    if (lr_jit_materialize_cache_entries() < 4) {
        fprintf(stderr, "  FAIL: transitive reachable chain populates cache (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit)
        lr_jit_destroy(jit);
    if (arena)
        lr_arena_destroy(arena);
    restore_parallel_prefetch_env(old_env, had_old_env);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_parallel_prefetch_stress_repeatable(void) {
    const char *src =
        "define i32 @g() {\n"
        "entry:\n"
        "  ret i32 40\n"
        "}\n"
        "define i32 @h() {\n"
        "entry:\n"
        "  ret i32 2\n"
        "}\n"
        "define i32 @u0() {\n"
        "entry:\n"
        "  ret i32 0\n"
        "}\n"
        "define i32 @u1() {\n"
        "entry:\n"
        "  ret i32 1\n"
        "}\n"
        "define i32 @u2() {\n"
        "entry:\n"
        "  ret i32 2\n"
        "}\n"
        "define i32 @u3() {\n"
        "entry:\n"
        "  ret i32 3\n"
        "}\n"
        "define i32 @f() {\n"
        "entry:\n"
        "  %a = call i32 @g()\n"
        "  %b = call i32 @h()\n"
        "  %r = add i32 %a, %b\n"
        "  ret i32 %r\n"
        "}\n";

    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    char *old_env = NULL;
    int had_old_env = 0;
    if (set_parallel_prefetch_env("4", &old_env, &had_old_env) != 0) {
        fprintf(stderr, "  FAIL: set parallel prefetch env (line %d)\n", __LINE__);
        restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
        return 1;
    }

    int status = 1;
    for (int iter = 0; iter < 12; iter++) {
        lr_jit_materialize_cache_invalidate_all();
        lr_jit_materialize_cache_reset_stats();

        lr_arena_t *arena = lr_arena_create(0);
        if (!arena) {
            fprintf(stderr, "  FAIL: arena create (line %d)\n", __LINE__);
            goto done;
        }
        lr_module_t *m = parse(src, arena);
        if (!m) {
            fprintf(stderr, "  FAIL: parse (line %d)\n", __LINE__);
            lr_arena_destroy(arena);
            goto done;
        }
        lr_jit_t *jit = lr_jit_create();
        if (!jit) {
            fprintf(stderr, "  FAIL: jit create (line %d)\n", __LINE__);
            lr_arena_destroy(arena);
            goto done;
        }

        if (lr_jit_add_module(jit, m) != 0) {
            fprintf(stderr, "  FAIL: jit add module (line %d)\n", __LINE__);
            lr_jit_destroy(jit);
            lr_arena_destroy(arena);
            goto done;
        }

        typedef int (*fn_t)(void);
        fn_t f_fn = NULL;
        LR_JIT_GET_FN(f_fn, jit, "f");
        if (!f_fn || f_fn() != 42) {
            fprintf(stderr, "  FAIL: f() execution (line %d)\n", __LINE__);
            lr_jit_destroy(jit);
            lr_arena_destroy(arena);
            goto done;
        }
        if (lr_jit_materialize_cache_hits() != 0) {
            fprintf(stderr, "  FAIL: internal prefetch hits are hidden (line %d)\n", __LINE__);
            lr_jit_destroy(jit);
            lr_arena_destroy(arena);
            goto done;
        }

        if (lr_jit_materialize_cache_entries() < 2) {
            fprintf(stderr, "  FAIL: prefetched dependencies populate cache (line %d)\n", __LINE__);
            lr_jit_destroy(jit);
            lr_arena_destroy(arena);
            goto done;
        }

        lr_jit_destroy(jit);
        lr_arena_destroy(arena);
    }

    status = 0;

done:
    restore_parallel_prefetch_env(old_env, had_old_env);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_materialization_cache_reuse_across_jits(void) {
    const char *src =
        "define i32 @g() {\n"
        "entry:\n"
        "  ret i32 40\n"
        "}\n"
        "define i32 @f() {\n"
        "entry:\n"
        "  %v = call i32 @g()\n"
        "  %r = add i32 %v, 2\n"
        "  ret i32 %r\n"
        "}\n";

    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena1 = NULL;
    lr_jit_t *jit1 = NULL;
    lr_arena_t *arena2 = NULL;
    lr_jit_t *jit2 = NULL;
    uint32_t epoch_before = 0;
    typedef int (*fn_t)(void);

    lr_jit_materialize_cache_invalidate_all();
    lr_jit_materialize_cache_reset_stats();
    epoch_before = lr_jit_materialize_cache_epoch();

    arena1 = lr_arena_create(0);
    if (!arena1) {
        fprintf(stderr, "  FAIL: arena1 create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m1 = parse(src, arena1);
    if (!m1) {
        fprintf(stderr, "  FAIL: parse first module (line %d)\n", __LINE__);
        goto done;
    }
    jit1 = lr_jit_create();
    if (!jit1) {
        fprintf(stderr, "  FAIL: first jit create (line %d)\n", __LINE__);
        goto done;
    }
    int rc = lr_jit_add_module(jit1, m1);
    if (rc != 0) {
        fprintf(stderr, "  FAIL: first jit add module (line %d)\n", __LINE__);
        goto done;
    }
    fn_t f1 = NULL;
    LR_JIT_GET_FN(f1, jit1, "f");
    if (!f1) {
        fprintf(stderr, "  FAIL: first function lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (f1() != 42) {
        fprintf(stderr, "  FAIL: first f() returns 42 (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_misses() < 1) {
        fprintf(stderr, "  FAIL: first materialization has cache miss (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_hits() != 0) {
        fprintf(stderr, "  FAIL: no cache hits on first materialization (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_entries() < 1) {
        fprintf(stderr, "  FAIL: cache stores first materialized function (line %d)\n", __LINE__);
        goto done;
    }
    lr_jit_destroy(jit1);
    jit1 = NULL;
    lr_arena_destroy(arena1);
    arena1 = NULL;

    arena2 = lr_arena_create(0);
    if (!arena2) {
        fprintf(stderr, "  FAIL: arena2 create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m2 = parse(src, arena2);
    if (!m2) {
        fprintf(stderr, "  FAIL: parse second module (line %d)\n", __LINE__);
        goto done;
    }
    jit2 = lr_jit_create();
    if (!jit2) {
        fprintf(stderr, "  FAIL: second jit create (line %d)\n", __LINE__);
        goto done;
    }
    rc = lr_jit_add_module(jit2, m2);
    if (rc != 0) {
        fprintf(stderr, "  FAIL: second jit add module (line %d)\n", __LINE__);
        goto done;
    }
    fn_t f2 = NULL;
    LR_JIT_GET_FN(f2, jit2, "f");
    if (!f2) {
        fprintf(stderr, "  FAIL: second function lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (f2() != 42) {
        fprintf(stderr, "  FAIL: second f() returns 42 (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_hits() < 1) {
        fprintf(stderr, "  FAIL: second materialization reuses cache (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_epoch() != epoch_before) {
        fprintf(stderr, "  FAIL: cache epoch unchanged without explicit invalidation (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit2)
        lr_jit_destroy(jit2);
    if (arena2)
        lr_arena_destroy(arena2);
    if (jit1)
        lr_jit_destroy(jit1);
    if (arena1)
        lr_arena_destroy(arena1);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_materialization_cache_invalidation_epoch(void) {
    const char *src =
        "define i32 @f() {\n"
        "entry:\n"
        "  ret i32 7\n"
        "}\n";

    char *old_lazy_env = NULL;
    int had_old_lazy_env = 0;
    if (set_lazy_materialization_env("1", &old_lazy_env, &had_old_lazy_env) != 0) {
        fprintf(stderr, "  FAIL: set lazy materialization env (line %d)\n", __LINE__);
        return 1;
    }

    int status = 1;
    lr_arena_t *arena1 = NULL;
    lr_jit_t *jit1 = NULL;
    lr_arena_t *arena2 = NULL;
    lr_jit_t *jit2 = NULL;
    uint32_t epoch_before = 0;
    typedef int (*fn_t)(void);

    lr_jit_materialize_cache_invalidate_all();
    lr_jit_materialize_cache_reset_stats();
    epoch_before = lr_jit_materialize_cache_epoch();

    arena1 = lr_arena_create(0);
    if (!arena1) {
        fprintf(stderr, "  FAIL: arena1 create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m1 = parse(src, arena1);
    if (!m1) {
        fprintf(stderr, "  FAIL: parse first module (line %d)\n", __LINE__);
        goto done;
    }
    jit1 = lr_jit_create();
    if (!jit1) {
        fprintf(stderr, "  FAIL: first jit create (line %d)\n", __LINE__);
        goto done;
    }
    int rc = lr_jit_add_module(jit1, m1);
    if (rc != 0) {
        fprintf(stderr, "  FAIL: first jit add module (line %d)\n", __LINE__);
        goto done;
    }
    fn_t f1 = NULL;
    LR_JIT_GET_FN(f1, jit1, "f");
    if (!f1) {
        fprintf(stderr, "  FAIL: first function lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (f1() != 7) {
        fprintf(stderr, "  FAIL: first f() returns 7 (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_entries() < 1) {
        fprintf(stderr, "  FAIL: cache contains entry before invalidate (line %d)\n", __LINE__);
        goto done;
    }
    lr_jit_destroy(jit1);
    jit1 = NULL;
    lr_arena_destroy(arena1);
    arena1 = NULL;

    lr_jit_materialize_cache_invalidate_all();
    uint32_t epoch_after = lr_jit_materialize_cache_epoch();
    if (epoch_after == epoch_before) {
        fprintf(stderr, "  FAIL: explicit invalidation bumps cache epoch (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_entries() != 0) {
        fprintf(stderr, "  FAIL: explicit invalidation clears cache entries (line %d)\n", __LINE__);
        goto done;
    }

    lr_jit_materialize_cache_reset_stats();
    arena2 = lr_arena_create(0);
    if (!arena2) {
        fprintf(stderr, "  FAIL: arena2 create (line %d)\n", __LINE__);
        goto done;
    }
    lr_module_t *m2 = parse(src, arena2);
    if (!m2) {
        fprintf(stderr, "  FAIL: parse second module (line %d)\n", __LINE__);
        goto done;
    }
    jit2 = lr_jit_create();
    if (!jit2) {
        fprintf(stderr, "  FAIL: second jit create (line %d)\n", __LINE__);
        goto done;
    }
    rc = lr_jit_add_module(jit2, m2);
    if (rc != 0) {
        fprintf(stderr, "  FAIL: second jit add module (line %d)\n", __LINE__);
        goto done;
    }
    fn_t f2 = NULL;
    LR_JIT_GET_FN(f2, jit2, "f");
    if (!f2) {
        fprintf(stderr, "  FAIL: second function lookup (line %d)\n", __LINE__);
        goto done;
    }
    if (f2() != 7) {
        fprintf(stderr, "  FAIL: second f() returns 7 (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_hits() != 0) {
        fprintf(stderr, "  FAIL: no cache hit immediately after explicit invalidation (line %d)\n", __LINE__);
        goto done;
    }
    if (lr_jit_materialize_cache_misses() < 1) {
        fprintf(stderr, "  FAIL: cache miss occurs after explicit invalidation (line %d)\n", __LINE__);
        goto done;
    }

    status = 0;

done:
    if (jit2)
        lr_jit_destroy(jit2);
    if (arena2)
        lr_arena_destroy(arena2);
    if (jit1)
        lr_jit_destroy(jit1);
    if (arena1)
        lr_arena_destroy(arena1);
    restore_lazy_materialization_env(old_lazy_env, had_old_lazy_env);
    return status;
}

int test_jit_fadd_double_bits(void) {
    const char *src =
        "define double @fadd64(double %a, double %b) {\n"
        "entry:\n"
        "  %c = fadd double %a, %b\n"
        "  ret double %c\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef double (*fn_t)(double, double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "fadd64");
    TEST_ASSERT(fn != NULL, "function lookup");

    double out = fn(1.25, 2.5);
    TEST_ASSERT(out > 3.74 && out < 3.76, "fadd64 result is 3.75");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fmul_float_bits(void) {
    const char *src =
        "define float @fmul32(float %a, float %b) {\n"
        "entry:\n"
        "  %c = fmul float %a, %b\n"
        "  ret float %c\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef float (*fn_t)(float, float);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "fmul32");
    TEST_ASSERT(fn != NULL, "function lookup");

    float out = fn(3.5f, 2.0f);
    TEST_ASSERT(out > 6.99f && out < 7.01f, "fmul32 result is 7.0");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_phi_select_nested(void) {
    const char *src =
        "define i32 @score(i32 %x, i32 %y) {\n"
        "entry:\n"
        "  %cmpx = icmp sgt i32 %x, 0\n"
        "  br i1 %cmpx, label %pos, label %neg\n"
        "pos:\n"
        "  %a = add i32 %x, %y\n"
        "  br label %merge\n"
        "neg:\n"
        "  %a2 = sub i32 %y, %x\n"
        "  br label %merge\n"
        "merge:\n"
        "  %p = phi i32 [%a, %pos], [%a2, %neg]\n"
        "  %cmp2 = icmp sgt i32 %p, 10\n"
        "  %s = select i1 %cmp2, i32 %p, i32 10\n"
        "  ret i32 %s\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int, int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "score");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(4, 3), 10, "score(4,3) == 10");
    TEST_ASSERT_EQ(fn(8, 5), 13, "score(8,5) == 13");
    TEST_ASSERT_EQ(fn(-2, 5), 10, "score(-2,5) == 10");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_phi_select_loop_carried(void) {
    const char *src =
        "define i32 @clamp_sum(i32 %n) {\n"
        "entry:\n"
        "  br label %loop\n"
        "loop:\n"
        "  %i = phi i32 [0, %entry], [%i1, %loop]\n"
        "  %acc = phi i32 [0, %entry], [%acc1, %loop]\n"
        "  %i1 = add i32 %i, 1\n"
        "  %raw = sub i32 %i1, 5\n"
        "  %is_neg = icmp slt i32 %raw, 0\n"
        "  %term = select i1 %is_neg, i32 0, i32 %raw\n"
        "  %acc1 = add i32 %acc, %term\n"
        "  %done = icmp eq i32 %i1, %n\n"
        "  br i1 %done, label %exit, label %loop\n"
        "exit:\n"
        "  ret i32 %acc1\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "clamp_sum");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(4), 0, "clamp_sum(4) == 0");
    TEST_ASSERT_EQ(fn(7), 3, "clamp_sum(7) == 3");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_internal_global_load_store(void) {
    const char *src =
        "@g = global i32 zeroinitializer\n"
        "define i32 @setget() {\n"
        "entry:\n"
        "  store i32 42, ptr @g\n"
        "  %v = load i32, ptr @g\n"
        "  ret i32 %v\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "setget");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 42, "internal global load/store");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_internal_global_address_relocation(void) {
    const char *src =
        "@buf = global [8 x i8] zeroinitializer\n"
        "define i64 @addr() {\n"
        "entry:\n"
        "  %p = ptrtoint ptr @buf to i64\n"
        "  ret i64 %p\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef uint64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "addr");
    TEST_ASSERT(fn != NULL, "function lookup");
    uint64_t addr = fn();
    TEST_ASSERT(addr != 0, "internal global address is non-zero");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_internal_global_address_via_helper_call(void) {
    const char *src =
        "@buf = internal global [8 x i8] zeroinitializer\n"
        "define ptr @get_buf() {\n"
        "entry:\n"
        "  ret ptr @buf\n"
        "}\n"
        "define i64 @call_get_buf() {\n"
        "entry:\n"
        "  %p = call ptr @get_buf()\n"
        "  %i = ptrtoint ptr %p to i64\n"
        "  ret i64 %i\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef uint64_t (*call_fn_t)(void);
    typedef void *(*get_fn_t)(void);
    call_fn_t call_fn;
    get_fn_t get_fn;
    void *buf_addr;
    LR_JIT_GET_FN(get_fn, jit, "get_buf");
    LR_JIT_GET_FN(call_fn, jit, "call_get_buf");
    TEST_ASSERT(get_fn != NULL, "get_buf lookup");
    TEST_ASSERT(call_fn != NULL, "call_get_buf lookup");
    buf_addr = get_fn();
    TEST_ASSERT(buf_addr != NULL, "get_buf returns global");
    TEST_ASSERT_EQ((uintptr_t)call_fn(), (uintptr_t)buf_addr,
                   "helper-call path preserves internal global address");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_internal_global_struct_helper_dispatch(void) {
    const char *src =
        "define i64 @alloc_fn(ptr %ctx, i64 %n) {\n"
        "entry:\n"
        "  %r = add i64 %n, 122\n"
        "  ret i64 %r\n"
        "}\n"
        "@alloc = internal global { ptr, ptr, ptr, ptr } "
        "{ ptr @alloc_fn, ptr null, ptr null, ptr null }\n"
        "define ptr @get_alloc() {\n"
        "entry:\n"
        "  ret ptr @alloc\n"
        "}\n"
        "define i64 @call_alloc() {\n"
        "entry:\n"
        "  %a = call ptr @get_alloc()\n"
        "  %fp.slot = getelementptr { ptr, ptr, ptr, ptr }, ptr %a, i32 0, i32 0\n"
        "  %fp = load ptr, ptr %fp.slot\n"
        "  %r = call i64 %fp(ptr null, i64 1)\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    typedef void *(*get_fn_t)(void);
    fn_t call_fn = NULL;
    get_fn_t get_fn = NULL;
    void *alloc_addr = NULL;
    LR_JIT_GET_FN(get_fn, jit, "get_alloc");
    LR_JIT_GET_FN(call_fn, jit, "call_alloc");
    TEST_ASSERT(get_fn != NULL, "get_alloc lookup");
    TEST_ASSERT(call_fn != NULL, "call_alloc lookup");
    alloc_addr = get_fn();
    TEST_ASSERT(alloc_addr != NULL, "getter returns internal global address");
    TEST_ASSERT_EQ(call_fn(), 123,
                   "helper-dispatch through internal global struct works");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_patch_relocs_from_skips_prior_entries(void) {
#if !defined(__x86_64__) && !defined(_M_X64) && !defined(__aarch64__)
    return 0;
#else
    lr_jit_t *jit = lr_jit_create();
    lr_objfile_ctx_t ctx;
    int rc;
    uint32_t missing_idx;
    uint32_t live_idx;
    /* Use a fixed non-zero page offset so ARM64 PAGEOFF12 relocation
       assertions are deterministic across hosts/toolchains. */
    void *live_addr = (void *)(uintptr_t)0x12345678u;
    TEST_ASSERT(jit != NULL, "jit create");

    memset(&ctx, 0, sizeof(ctx));
    missing_idx = lr_obj_ensure_symbol(&ctx, "reloc_missing_symbol", false, 0, 0);
    live_idx = lr_obj_ensure_symbol(&ctx, "reloc_live_symbol", false, 0, 0);
    TEST_ASSERT(missing_idx != UINT32_MAX, "missing symbol added");
    TEST_ASSERT(live_idx != UINT32_MAX, "live symbol added");

#if defined(__x86_64__) || defined(_M_X64)
    lr_obj_add_reloc(&ctx, 0, missing_idx, LR_RELOC_X86_64_64);
    lr_obj_add_reloc(&ctx, 8, live_idx, LR_RELOC_X86_64_64);
    jit->code_size = 16;
#else
    lr_obj_add_reloc(&ctx, 0, missing_idx, LR_RELOC_ARM64_PAGEOFF12);
    lr_obj_add_reloc(&ctx, 4, live_idx, LR_RELOC_ARM64_PAGEOFF12);
    jit->code_size = 8;
#endif
    TEST_ASSERT_EQ(ctx.num_relocs, 2, "two relocs registered");

    lr_jit_add_symbol(jit, "reloc_live_symbol", live_addr);
    lr_jit_begin_update(jit);
    TEST_ASSERT(jit->update_active, "jit update is active");
    memset(jit->code_buf, 0, jit->code_size);

    rc = lr_jit_patch_relocs_from(jit, &ctx, 1);
    TEST_ASSERT_EQ(rc, 0, "patch from second reloc succeeds");
#if defined(__x86_64__) || defined(_M_X64)
    uint64_t patched_addr = 0;
    memcpy(&patched_addr, jit->code_buf + 8, sizeof(patched_addr));
    TEST_ASSERT_EQ((uintptr_t)patched_addr, (uintptr_t)live_addr,
                   "second reloc patched expected address");
#else
    uint32_t patched_insn = 0;
    uint32_t patched_imm12 = 0;
    uint32_t expected_imm12 = 0;
    memcpy(&patched_insn, jit->code_buf + 4, sizeof(patched_insn));
    patched_imm12 = (patched_insn >> 10) & 0xFFFu;
    expected_imm12 = ((uint32_t)(uintptr_t)live_addr) & 0xFFFu;
    TEST_ASSERT_EQ(patched_imm12, expected_imm12,
                   "second reloc patched PAGEOFF12 immediate");
#endif

    rc = lr_jit_patch_relocs_from(jit, &ctx, 0);
    TEST_ASSERT_EQ(rc, -1, "patch from first reloc fails on unresolved symbol");

    if (jit->update_active) {
        jit->update_dirty = true;
        lr_jit_end_update(jit);
    }
    lr_objfile_ctx_destroy(&ctx);
    lr_jit_destroy(jit);
    return 0;
#endif
}

int test_jit_external_call_abs(void) {
    const char *src =
        "declare i32 @abs(i32)\n"
        "define i32 @call_abs() {\n"
        "entry:\n"
        "  %r = call i32 @abs(i32 -5)\n"
        "  ret i32 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int (*abs_fn)(int) = abs;
    void *abs_addr = NULL;
    memcpy(&abs_addr, &abs_fn, sizeof(abs_addr));
    lr_jit_add_symbol(jit, "abs", abs_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_abs");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 5, "external abs call returns 5");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_external_call_abs_twice(void) {
    const char *src =
        "declare i32 @abs(i32)\n"
        "define i32 @call_abs_twice(i32 %x) {\n"
        "entry:\n"
        "  %a = call i32 @abs(i32 %x)\n"
        "  %b = call i32 @abs(i32 -7)\n"
        "  %sum = add i32 %a, %b\n"
        "  ret i32 %sum\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");
    int (*abs_fn)(int) = abs;
    void *abs_addr = NULL;
    memcpy(&abs_addr, &abs_fn, sizeof(abs_addr));
    lr_jit_add_symbol(jit, "abs", abs_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_abs_twice");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(-5), 12, "external abs call reused across relocations");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_varargs_printf_call(void) {
    const char *src =
        "declare i32 @printf(ptr, ...)\n"
        "define i32 @call_printf() {\n"
        "entry:\n"
        "  %r = call i32 (ptr, ...) @printf(ptr @fmt, i32 7)\n"
        "  ret i32 %r\n"
        "}\n";
    static const char fmt[] = "v=%d\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int (*printf_fn)(const char *, ...) = printf;
    void *printf_addr = NULL;
    memcpy(&printf_addr, &printf_fn, sizeof(printf_addr));
    lr_jit_add_symbol(jit, "printf", printf_addr);
    lr_jit_add_symbol(jit, "fmt", (void *)fmt);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_printf");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT(fn() > 0, "printf-style varargs call returns positive count");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_varargs_external_gp_stack_mix(void) {
    const char *src =
        "declare i64 @capture(ptr, ptr, i64, ptr, ptr, i32, i32, ...)\n"
        "define i64 @call_capture_mix() {\n"
        "entry:\n"
        "  %r = call i64 (ptr, ptr, i64, ptr, ptr, i32, i32, ...) @capture("
        "ptr @cap_a0, ptr null, i64 11, ptr @cap_a3, ptr @cap_a4, i32 22, i32 33, "
        "ptr @cap_v0, ptr @cap_v1, ptr @cap_v2)\n"
        "  ret i64 %r\n"
        "}\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    void *capture_addr = NULL;
    memcpy(&capture_addr, &(uintptr_t){(uintptr_t)lr_test_capture_complex_vararg},
           sizeof(capture_addr));
    lr_jit_add_symbol(jit, "capture", capture_addr);
    lr_jit_add_symbol(jit, "cap_a0", &g_vararg_capture_a0);
    lr_jit_add_symbol(jit, "cap_a3", &g_vararg_capture_a3);
    lr_jit_add_symbol(jit, "cap_a4", &g_vararg_capture_a4);
    lr_jit_add_symbol(jit, "cap_v0", &g_vararg_capture_v0);
    lr_jit_add_symbol(jit, "cap_v1", &g_vararg_capture_v1);
    lr_jit_add_symbol(jit, "cap_v2", &g_vararg_capture_v2);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef uint64_t (*fn_t)(void);
    fn_t fn;
    LR_JIT_GET_FN(fn, jit, "call_capture_mix");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ((uintptr_t)fn(), (uintptr_t)&g_vararg_capture_a0,
                   "mixed gp/stack varargs preserve argument order");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_varargs_printf_double_call(void) {
    const char *src =
        "declare i32 @printf(ptr, ...)\n"
        "define i32 @call_printf_double() {\n"
        "entry:\n"
        "  %r = call i32 (ptr, ...) @printf(ptr @fmtf, double 1.5)\n"
        "  ret i32 %r\n"
        "}\n";
    static const char fmt[] = "vf=%f\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int (*printf_fn)(const char *, ...) = printf;
    void *printf_addr = NULL;
    memcpy(&printf_addr, &printf_fn, sizeof(printf_addr));
    lr_jit_add_symbol(jit, "printf", printf_addr);
    lr_jit_add_symbol(jit, "fmtf", (void *)fmt);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_printf_double");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT(fn() > 0, "printf-style double varargs call returns positive count");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_varargs_declared_signature_call(void) {
    const char *src =
        "declare i32 @check_vararg_double_no_decl(ptr, ...)\n"
        "define i32 @call_vararg_declared() {\n"
        "entry:\n"
        "  %r = call i32 (ptr, ...) @check_vararg_double_no_decl(ptr null, double 1.5)\n"
        "  ret i32 %r\n"
        "}\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int (*check_fn)(const char *, ...) = check_vararg_double_no_decl;
    void *check_addr = NULL;
    memcpy(&check_addr, &check_fn, sizeof(check_addr));
    lr_jit_add_symbol(jit, "check_vararg_double_no_decl", check_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_vararg_declared");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 1234, "declared vararg call receives correct double");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_varargs_undeclared_signature_call(void) {
    const char *src =
        "define i32 @call_vararg_undeclared() {\n"
        "entry:\n"
        "  %r = call i32 (ptr, ...) @check_vararg_double_no_decl(ptr null, double 1.5)\n"
        "  ret i32 %r\n"
        "}\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int (*check_fn)(const char *, ...) = check_vararg_double_no_decl;
    void *check_addr = NULL;
    memcpy(&check_addr, &check_fn, sizeof(check_addr));
    lr_jit_add_symbol(jit, "check_vararg_double_no_decl", check_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_vararg_undeclared");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 1234, "undeclared vararg call receives correct double");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_varargs_overflow_stack_call(void) {
    const char *src =
        "@hhh = private constant [3 x i8] c\"HHH\"\n"
        "declare i32 @check_vararg_stack_after_named7(ptr, ptr, ptr, ptr, ptr, ptr, i64, ...)\n"
        "define i32 @call_vararg_stack_overflow() {\n"
        "entry:\n"
        "  %p = getelementptr [3 x i8], ptr @hhh, i32 0, i32 0\n"
        "  %r = call i32 (ptr, ptr, ptr, ptr, ptr, ptr, i64, ...) "
        "@check_vararg_stack_after_named7(ptr null, ptr null, ptr null, ptr null, ptr null, ptr null, i64 0, ptr %p, i64 3)\n"
        "  ret i32 %r\n"
        "}\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int (*check_fn)(void *, void *, void *, void *, void *, void *, int64_t, ...) =
        check_vararg_stack_after_named7;
    void *check_addr = NULL;
    memcpy(&check_addr, &check_fn, sizeof(check_addr));
    lr_jit_add_symbol(jit, "check_vararg_stack_after_named7", check_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_vararg_stack_overflow");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 777, "stack-backed varargs after 7 named args survive");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_varargs_formatter_shape_call(void) {
    const char *src =
        "declare i64 @capture_many(ptr, ptr, i64, ptr, ptr, i32, i32, ...)\n"
        "define i64 @call_capture_many() {\n"
        "entry:\n"
        "  %rs = alloca i64\n"
        "  %v1 = alloca i32\n"
        "  %v2 = alloca i32\n"
        "  %v3 = alloca i32\n"
        "  %v4 = alloca i32\n"
        "  %v5 = alloca i32\n"
        "  %v6 = alloca i32\n"
        "  %v7 = alloca i32\n"
        "  %v8 = alloca i32\n"
        "  %v9 = alloca i32\n"
        "  %v10 = alloca i32\n"
        "  store i32 1, ptr %v1\n"
        "  store i32 2, ptr %v2\n"
        "  store i32 3, ptr %v3\n"
        "  store i32 4, ptr %v4\n"
        "  store i32 5, ptr %v5\n"
        "  store i32 6, ptr %v6\n"
        "  store i32 7, ptr %v7\n"
        "  store i32 8, ptr %v8\n"
        "  store i32 9, ptr %v9\n"
        "  store i32 10, ptr %v10\n"
        "  %r = call i64 (ptr, ptr, i64, ptr, ptr, i32, i32, ...) @capture_many("
        "ptr @cap_a0, ptr null, i64 0, ptr @cap_a3, ptr %rs, i32 0, i32 0, "
        "ptr %v1, ptr %v2, ptr %v3, ptr %v4, ptr %v5, ptr %v6, ptr %v7, ptr %v8, ptr %v9, ptr %v10)\n"
        "  ret i64 %r\n"
        "}\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int64_t (*capture_fn)(const void *, const void *, int64_t, const void *,
                          int64_t *, int32_t, int32_t, ...) =
        check_vararg_formatter_shape;
    void *capture_addr = NULL;
    memcpy(&capture_addr, &capture_fn, sizeof(capture_addr));
    lr_jit_add_symbol(jit, "capture_many", capture_addr);
    lr_jit_add_symbol(jit, "cap_a0", &g_vararg_capture_a0);
    lr_jit_add_symbol(jit, "cap_a3", &g_vararg_capture_a3);
    lr_jit_add_symbol(jit, "cap_result_size", &g_vararg_capture_result_size);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_capture_many");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 55, "formatter-shaped varargs call preserves fixed and stack args");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_const_gep_vtable_function_ptr(void) {
    const char *src =
        "@vt = private unnamed_addr constant { [3 x ptr] } { [3 x ptr] [ptr null, ptr bitcast (i32 (ptr)* @f to ptr), ptr bitcast (i32 (ptr)* @g to ptr)] }, align 8\n"
        "define i32 @f(ptr %this) {\n"
        "entry:\n"
        "  ret i32 7\n"
        "}\n"
        "define i32 @g(ptr %this) {\n"
        "entry:\n"
        "  ret i32 42\n"
        "}\n"
        "define i32 @call_vmethod() {\n"
        "entry:\n"
        "  %obj = alloca { ptr }, align 8\n"
        "  %slot = getelementptr { ptr }, ptr %obj, i32 0, i32 0\n"
        "  store ptr getelementptr inbounds ({ [3 x ptr] }, ptr @vt, i32 0, i32 0, i32 1), ptr %slot, align 8\n"
        "  %vptr = load ptr, ptr %slot, align 8\n"
        "  %meth_slot = getelementptr ptr, ptr %vptr, i32 1\n"
        "  %meth = load ptr, ptr %meth_slot, align 8\n"
        "  %r = call i32 %meth(ptr %obj)\n"
        "  ret i32 %r\n"
        "}\n";

    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_vmethod");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 42, "const-gep vtable call resolves to g()");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_llvm_intrinsic_fabs_f32(void) {
    const char *src =
        "declare float @llvm.fabs.f32(float)\n"
        "define i32 @call_fabs_bits() {\n"
        "entry:\n"
        "  %r = call float @llvm.fabs.f32(float -3.5)\n"
        "  %bits = bitcast float %r to i32\n"
        "  ret i32 %bits\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_fabs_bits");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 0x40600000, "fabs(-3.5f) bits");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_llvm_intrinsic_extended_blob_coverage(void) {
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    static const char *names[] = {
        "llvm.sin.f32", "llvm.sin.f64",
        "llvm.cos.f32", "llvm.cos.f64",
        "llvm.log.f32", "llvm.log.f64",
        "llvm.log2.f32", "llvm.log2.f64",
        "llvm.log10.f32", "llvm.log10.f64",
        "llvm.exp2.f32", "llvm.exp2.f64",
        "llvm.floor.f32", "llvm.floor.f64",
        "llvm.ceil.f32", "llvm.ceil.f64",
        "llvm.trunc.f32", "llvm.trunc.f64",
        "llvm.round.f32", "llvm.round.f64",
        "llvm.rint.f32", "llvm.rint.f64",
        "llvm.nearbyint.f32", "llvm.nearbyint.f64",
        "llvm.fma.f32", "llvm.fma.f64",
        "llvm.fmuladd.f32", "llvm.fmuladd.f64",
        "llvm.fmuladd.v2f32", "llvm.fmuladd.v4f32",
        "llvm.fmuladd.v2f64",
        "llvm.minnum.f32", "llvm.minnum.f64",
        "llvm.maxnum.f32", "llvm.maxnum.f64",
        "llvm.abs.i32", "llvm.abs.i64",
        "llvm.is.fpclass.f32", "llvm.is.fpclass.f64",
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        lr_platform_intrinsic_info_t info;
        TEST_ASSERT(lr_platform_intrinsic_lookup(names[i], &info) != 0 &&
                        info.has_blob,
                    names[i]);
    }
#endif
    return 0;
}

/* The C fallbacks serve hosts without a stub blob. */
int test_jit_llvm_intrinsic_funnel_shift_fallback(void) {
    typedef uint8_t (*f8_t)(uint8_t, uint8_t, uint8_t);
    typedef uint16_t (*f16_t)(uint16_t, uint16_t, uint16_t);
    typedef uint32_t (*f32_t)(uint32_t, uint32_t, uint32_t);
    typedef uint64_t (*f64_t)(uint64_t, uint64_t, uint64_t);
    f8_t l8 = (f8_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshl.i8", NULL);
    f8_t r8 = (f8_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshr.i8", NULL);
    f16_t l16 = (f16_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshl.i16", NULL);
    f16_t r16 = (f16_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshr.i16", NULL);
    f32_t l32 = (f32_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshl.i32", NULL);
    f32_t r32 = (f32_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshr.i32", NULL);
    f64_t l64 = (f64_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshl.i64", NULL);
    f64_t r64 = (f64_t)(uintptr_t)lr_platform_intrinsic_resolve_addr("llvm.fshr.i64", NULL);
    TEST_ASSERT(l8 && r8 && l16 && r16 && l32 && r32 && l64 && r64, "resolve");

    TEST_ASSERT_EQ(l8(0x5a, 0xc3, 0), 0x5a, "fshl.i8 shift 0");
    TEST_ASSERT_EQ(l8(0x5a, 0xc3, 11), 0xd6, "fshl.i8 shift 11");
    TEST_ASSERT_EQ(r8(0x5a, 0xc3, 0), 0xc3, "fshr.i8 shift 0");
    TEST_ASSERT_EQ(r8(0x5a, 0xc3, 3), 0x58, "fshr.i8 shift 3");
    TEST_ASSERT_EQ(l16(0x1234, 0xabcd, 3), 0x91a5, "fshl.i16 shift 3");
    TEST_ASSERT_EQ(r16(0x1234, 0xabcd, 0), 0xabcd, "fshr.i16 shift 0");
    TEST_ASSERT_EQ(r16(0x1234, 0xabcd, 3), 0x9579, "fshr.i16 shift 3");
    TEST_ASSERT(l32(0x12345678u, 0x9abcdef0u, 0) == 0x12345678u, "fshl.i32 shift 0");
    TEST_ASSERT(l32(0x12345678u, 0x9abcdef0u, 8) == 0x3456789au, "fshl.i32 shift 8");
    TEST_ASSERT(r32(0x12345678u, 0x9abcdef0u, 0) == 0x9abcdef0u, "fshr.i32 shift 0");
    TEST_ASSERT(r32(0x12345678u, 0x9abcdef0u, 8) == 0x789abcdeu, "fshr.i32 shift 8");
    TEST_ASSERT(r32(0x12345678u, 0x9abcdef0u, 40) == 0x789abcdeu, "fshr.i32 shift 40");
    TEST_ASSERT(l64(0x0123456789abcdefull, 0xfedcba9876543210ull, 8) ==
                    0x23456789abcdeffeull, "fshl.i64 shift 8");
    TEST_ASSERT(r64(0x0123456789abcdefull, 0xfedcba9876543210ull, 0) ==
                    0xfedcba9876543210ull, "fshr.i64 shift 0");
    TEST_ASSERT(r64(0x0123456789abcdefull, 0xfedcba9876543210ull, 8) ==
                    0xeffedcba98765432ull, "fshr.i64 shift 8");
    return 0;
}

int test_jit_llvm_intrinsic_powi_f32_i32(void) {
    if (!require_intrinsic_blob("llvm.powi.f32.i32"))
        return 0;

    const char *src =
        "declare float @llvm.powi.f32.i32(float, i32)\n"
        "define i32 @call_powi_bits() {\n"
        "entry:\n"
        "  %r = call float @llvm.powi.f32.i32(float 2.0, i32 3)\n"
        "  %bits = bitcast float %r to i32\n"
        "  ret i32 %bits\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_powi_bits");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 0x41000000, "powi(2.0f, 3) bits");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_llvm_intrinsic_memcpy_memset(void) {
    if (!require_intrinsic_blob("llvm.memset.p0i8.i32") ||
        !require_intrinsic_blob("llvm.memcpy.p0i8.p0i8.i32"))
        return 0;

    const char *src =
        "declare void @llvm.memset.p0i8.i32(ptr, i8, i32, i1)\n"
        "declare void @llvm.memcpy.p0i8.p0i8.i32(ptr, ptr, i32, i1)\n"
        "define i32 @copy_fill() {\n"
        "entry:\n"
        "  %dst = alloca i32, align 4\n"
        "  %src = alloca i32, align 4\n"
        "  call void @llvm.memset.p0i8.i32(ptr %src, i8 65, i32 4, i1 false)\n"
        "  call void @llvm.memcpy.p0i8.p0i8.i32(ptr %dst, ptr %src, i32 4, i1 false)\n"
        "  %v = load i8, ptr %dst\n"
        "  %z = zext i8 %v to i32\n"
        "  ret i32 %z\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "copy_fill");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 65, "memset/memcpy wrappers set byte to 'A'");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_llvm_intrinsic_memmove(void) {
    if (!require_intrinsic_blob("llvm.memset.p0i8.i32") ||
        !require_intrinsic_blob("llvm.memmove.p0i8.p0i8.i32"))
        return 0;

    const char *src =
        "declare void @llvm.memset.p0i8.i32(ptr, i8, i32, i1)\n"
        "declare void @llvm.memmove.p0i8.p0i8.i32(ptr, ptr, i32, i1)\n"
        "define i32 @move_fill() {\n"
        "entry:\n"
        "  %dst = alloca i32, align 4\n"
        "  %src = alloca i32, align 4\n"
        "  call void @llvm.memset.p0i8.i32(ptr %src, i8 90, i32 4, i1 false)\n"
        "  call void @llvm.memmove.p0i8.p0i8.i32(ptr %dst, ptr %src, i32 4, i1 false)\n"
        "  %v = load i8, ptr %dst\n"
        "  %z = zext i8 %v to i32\n"
        "  ret i32 %z\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "move_fill");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 90, "memmove wrapper copies byte value");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_gep_struct_field(void) {
    const char *src =
        "%my_struct = type <{ i32, i64 }>\n"
        "define i64 @gep_struct() {\n"
        "entry:\n"
        "  %s = alloca %my_struct, align 8\n"
        "  %p0 = getelementptr %my_struct, %my_struct* %s, i32 0, i32 0\n"
        "  store i32 10, i32* %p0, align 4\n"
        "  %p1 = getelementptr %my_struct, %my_struct* %s, i32 0, i32 1\n"
        "  store i64 32, i64* %p1, align 8\n"
        "  %v0 = load i32, i32* %p0, align 4\n"
        "  %v1 = load i64, i64* %p1, align 8\n"
        "  %ext = sext i32 %v0 to i64\n"
        "  %sum = add i64 %ext, %v1\n"
        "  ret i64 %sum\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "gep_struct");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 42, "struct field GEP: 10 + 32 = 42");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_gep_array_index(void) {
    const char *src =
        "define i64 @gep_array() {\n"
        "entry:\n"
        "  %arr = alloca [3 x i64], align 8\n"
        "  %p0 = getelementptr [3 x i64], [3 x i64]* %arr, i32 0, i32 0\n"
        "  store i64 10, i64* %p0, align 8\n"
        "  %p1 = getelementptr [3 x i64], [3 x i64]* %arr, i32 0, i32 1\n"
        "  store i64 20, i64* %p1, align 8\n"
        "  %p2 = getelementptr [3 x i64], [3 x i64]* %arr, i32 0, i32 2\n"
        "  store i64 12, i64* %p2, align 8\n"
        "  %v0 = load i64, i64* %p0, align 8\n"
        "  %v2 = load i64, i64* %p2, align 8\n"
        "  %sum = add i64 %v0, %v2\n"
        "  ret i64 %sum\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "gep_array");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 22, "array GEP: arr[0] + arr[2] = 10 + 12 = 22");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_gep_negative_i32_index(void) {
    const char *src =
        "define i64 @gep_negative_i32() {\n"
        "entry:\n"
        "  %arr = alloca [3 x i64], align 8\n"
        "  %p0 = getelementptr [3 x i64], [3 x i64]* %arr, i32 0, i32 0\n"
        "  %p1 = getelementptr [3 x i64], [3 x i64]* %arr, i32 0, i32 1\n"
        "  store i64 40, i64* %p0, align 8\n"
        "  store i64 2, i64* %p1, align 8\n"
        "  %idx = add i32 0, -1\n"
        "  %back = getelementptr i64, i64* %p1, i32 %idx\n"
        "  %v = load i64, i64* %back, align 8\n"
        "  ret i64 %v\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "gep_negative_i32");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 40, "GEP i32 index -1 must sign-extend");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_cast_i1_sign_and_zero_extend(void) {
    const char *src =
        "define i64 @cast_i1(i64 %x) {\n"
        "entry:\n"
        "  %b = trunc i64 %x to i1\n"
        "  %sx = sext i1 %b to i64\n"
        "  %zx = zext i1 %b to i64\n"
        "  %zs = shl i64 %zx, 8\n"
        "  %out = add i64 %zs, %sx\n"
        "  ret i64 %out\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(int64_t);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "cast_i1");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(2), 0, "i1=0 -> sext=0 zext=0");
    TEST_ASSERT_EQ(fn(3), 255, "i1=1 -> sext=-1 zext=1");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_trunc_i64_to_i16_then_zext(void) {
    const char *src =
        "define i32 @trunc_i16(i64 %x) {\n"
        "entry:\n"
        "  %t = trunc i64 %x to i16\n"
        "  %z = zext i16 %t to i32\n"
        "  ret i32 %z\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int64_t);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "trunc_i16");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(74565), 9029, "trunc keeps low 16 bits before zext");
    TEST_ASSERT_EQ(fn(-1), 65535, "trunc i64 -1 to i16 then zext");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_sext_i8_to_i64(void) {
    const char *src =
        "define i64 @sext_i8(i8 %x) {\n"
        "entry:\n"
        "  %s = sext i8 %x to i64\n"
        "  ret i64 %s\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(int8_t);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "sext_i8");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn((int8_t)-5), -5, "sext i8 preserves negative sign");
    TEST_ASSERT_EQ(fn((int8_t)120), 120, "sext i8 preserves positive value");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_global_string_constant(void) {
    const char *src =
        "@hello = private unnamed_addr constant [5 x i8] c\"Hello\", align 1\n"
        "define i32 @read_char() {\n"
        "entry:\n"
        "  %p = getelementptr [5 x i8], [5 x i8]* @hello, i32 0, i32 0\n"
        "  %c = load i8, i8* %p, align 1\n"
        "  %v = zext i8 %c to i32\n"
        "  ret i32 %v\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "read_char");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 72, "global string constant: 'H' = 72");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_global_struct_ptr_relocation(void) {
    /*
     * Exercises the string_descriptor pattern from lfortran:
     * a packed struct whose first field is a pointer (GEP) to another global,
     * and whose second field is the string length.
     * The function loads the pointer from the descriptor and reads the first byte.
     */
    const char *src =
        "%sd = type <{ ptr, i64 }>\n"
        "@str_data = private constant [5 x i8] c\"Hello\", align 1\n"
        "@str_desc = private global %sd <{ ptr getelementptr inbounds "
        "([5 x i8], [5 x i8]* @str_data, i32 0, i32 0), i64 5 }>, align 8\n"
        "define i64 @read_desc() {\n"
        "entry:\n"
        "  %pp = getelementptr %sd, %sd* @str_desc, i32 0, i32 0\n"
        "  %p = load ptr, ptr %pp, align 8\n"
        "  %c = load i8, i8* %p, align 1\n"
        "  %cv = zext i8 %c to i64\n"
        "  %lp = getelementptr %sd, %sd* @str_desc, i32 0, i32 1\n"
        "  %len = load i64, i64* %lp, align 8\n"
        "  %r = add i64 %cv, %len\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "read_desc");
    TEST_ASSERT(fn != NULL, "function lookup");
    /* 'H' (72) + length (5) = 77 */
    TEST_ASSERT_EQ(fn(), 77, "string descriptor: 'H' + len = 72 + 5 = 77");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_global_struct_integer_init(void) {
    /*
     * Exercises parsing integer fields in a struct initializer.
     * A packed struct with two i32 fields initialized to known values.
     */
    const char *src =
        "%pair = type <{ i32, i32 }>\n"
        "@vals = private global %pair <{ i32 10, i32 32 }>, align 4\n"
        "define i32 @read_pair() {\n"
        "entry:\n"
        "  %p0 = getelementptr %pair, %pair* @vals, i32 0, i32 0\n"
        "  %v0 = load i32, i32* %p0, align 4\n"
        "  %p1 = getelementptr %pair, %pair* @vals, i32 0, i32 1\n"
        "  %v1 = load i32, i32* %p1, align 4\n"
        "  %r = add i32 %v0, %v1\n"
        "  ret i32 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "read_pair");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 42, "packed struct init: 10 + 32 = 42");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_large_global_array(void) {
    const char *src =
        "@big = global [20971520 x i8] zeroinitializer\n"
        "define i32 @read_big() {\n"
        "entry:\n"
        "  %p0 = getelementptr [20971520 x i8], ptr @big, i32 0, i32 0\n"
        "  store i8 42, ptr %p0, align 1\n"
        "  %p1 = getelementptr [20971520 x i8], ptr @big, i32 0, i32 20971519\n"
        "  store i8 7, ptr %p1, align 1\n"
        "  %a = load i8, ptr %p0, align 1\n"
        "  %b = load i8, ptr %p1, align 1\n"
        "  %az = zext i8 %a to i32\n"
        "  %bz = zext i8 %b to i32\n"
        "  %r = add i32 %az, %bz\n"
        "  ret i32 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "read_big");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 49, "large global array survives materialization");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_global_struct_inttoptr_immediate_init(void) {
    /*
     * Regression: aggregate global initializers must preserve inttoptr
     * immediate values instead of zeroing pointer fields.
     */
    const char *src =
        "%type_info = type <{ ptr, ptr }>\n"
        "@ti = private constant %type_info <{ ptr inttoptr (i64 4 to ptr), "
        "ptr inttoptr (i32 8 to ptr) }>, align 8\n"
        "define i64 @read_ti() {\n"
        "entry:\n"
        "  %p0 = getelementptr %type_info, ptr @ti, i32 0, i32 0\n"
        "  %v0p = load ptr, ptr %p0, align 8\n"
        "  %v0 = ptrtoint ptr %v0p to i64\n"
        "  %p1 = getelementptr %type_info, ptr @ti, i32 0, i32 1\n"
        "  %v1p = load ptr, ptr %p1, align 8\n"
        "  %v1 = ptrtoint ptr %v1p to i64\n"
        "  %r = add i64 %v0, %v1\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "read_ti");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 12, "inttoptr immediates preserved in global struct");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_aggregate_load_store_copy(void) {
    /*
     * Regression: aggregate values (>8 bytes) must not be truncated when
     * loaded into a vreg and stored back.
     */
    const char *src =
        "%pair = type <{ i64, i64 }>\n"
        "@vals = private global %pair <{ i64 10, i64 32 }>, align 8\n"
        "define i64 @copy_pair() {\n"
        "entry:\n"
        "  %v = load %pair, ptr @vals, align 1\n"
        "  %tmp = alloca %pair, align 8\n"
        "  store %pair %v, ptr %tmp, align 1\n"
        "  %p0 = getelementptr %pair, ptr %tmp, i32 0, i32 0\n"
        "  %a = load i64, ptr %p0, align 8\n"
        "  %p1 = getelementptr %pair, ptr %tmp, i32 0, i32 1\n"
        "  %b = load i64, ptr %p1, align 8\n"
        "  %r = add i64 %a, %b\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "copy_pair");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 42, "aggregate load/store copy preserves both fields");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_packed_struct_float_constant(void) {
    const char *src =
        "%complex_4 = type <{ float, float }>\n"
        "define i64 @test_complex() {\n"
        "entry:\n"
        "  %c = alloca %complex_4, align 4\n"
        "  store %complex_4 <{ float 3.0, float 4.0 }>, ptr %c, align 4\n"
        "  %p0 = getelementptr %complex_4, ptr %c, i32 0, i32 0\n"
        "  %re = load float, ptr %p0, align 4\n"
        "  %p1 = getelementptr %complex_4, ptr %c, i32 0, i32 1\n"
        "  %im = load float, ptr %p1, align 4\n"
        "  %re2 = fmul float %re, %re\n"
        "  %im2 = fmul float %im, %im\n"
        "  %sum = fadd float %re2, %im2\n"
        "  %res = fptosi float %sum to i64\n"
        "  ret i64 %res\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "test_complex");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 25, "3*3 + 4*4 = 25");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_packed_struct_double_constant(void) {
    const char *src =
        "%complex_8 = type <{ double, double }>\n"
        "define i64 @test_complex_d() {\n"
        "entry:\n"
        "  %c = alloca %complex_8, align 8\n"
        "  store %complex_8 <{ double 3.0, double 4.0 }>, ptr %c, align 8\n"
        "  %p0 = getelementptr %complex_8, ptr %c, i32 0, i32 0\n"
        "  %re = load double, ptr %p0, align 8\n"
        "  %p1 = getelementptr %complex_8, ptr %c, i32 0, i32 1\n"
        "  %im = load double, ptr %p1, align 8\n"
        "  %re2 = fmul double %re, %re\n"
        "  %im2 = fmul double %im, %im\n"
        "  %sum = fadd double %re2, %im2\n"
        "  %res = fptosi double %sum to i64\n"
        "  ret i64 %res\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "test_complex_d");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 25, "3*3 + 4*4 = 25 (double)");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

static int64_t sum8(int64_t a, int64_t b, int64_t c, int64_t d,
                    int64_t e, int64_t f, int64_t g, int64_t h) {
    return a + b + c + d + e + f + g + h;
}

int test_jit_call_stack_args(void) {
    const char *src =
        "declare i64 @sum8(i64, i64, i64, i64, i64, i64, i64, i64)\n"
        "define i64 @call_sum8() {\n"
        "entry:\n"
        "  %r = call i64 @sum8(i64 1, i64 2, i64 3, i64 4, i64 5, i64 6, i64 7, i64 8)\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int64_t (*sum8_fn)(int64_t, int64_t, int64_t, int64_t,
                       int64_t, int64_t, int64_t, int64_t) = sum8;
    void *sum8_addr = NULL;
    memcpy(&sum8_addr, &sum8_fn, sizeof(sum8_addr));
    lr_jit_add_symbol(jit, "sum8", sum8_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_sum8");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 36, "sum8(1..8) = 36 via stack args");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

static int64_t sum10(int64_t a, int64_t b, int64_t c, int64_t d,
                     int64_t e, int64_t f, int64_t g, int64_t h,
                     int64_t i, int64_t j) {
    return a + b + c + d + e + f + g + h + i + j;
}

int test_jit_call_many_stack_args(void) {
    const char *src =
        "declare i64 @sum10(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64)\n"
        "define i64 @call_sum10() {\n"
        "entry:\n"
        "  %r = call i64 @sum10(i64 1, i64 2, i64 3, i64 4, i64 5,"
        " i64 6, i64 7, i64 8, i64 9, i64 10)\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int64_t (*sum10_fn)(int64_t, int64_t, int64_t, int64_t, int64_t,
                        int64_t, int64_t, int64_t, int64_t, int64_t) = sum10;
    void *sum10_addr = NULL;
    memcpy(&sum10_addr, &sum10_fn, sizeof(sum10_addr));
    lr_jit_add_symbol(jit, "sum10", sum10_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_sum10");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 55, "sum10(1..10) = 55 via stack args");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

static int64_t sum17(int64_t a, int64_t b, int64_t c, int64_t d,
                     int64_t e, int64_t f, int64_t g, int64_t h,
                     int64_t i, int64_t j, int64_t k, int64_t l,
                     int64_t m, int64_t n, int64_t o, int64_t p,
                     int64_t q) {
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + p + q;
}

int test_jit_call_gt16_args(void) {
    const char *src =
        "declare i64 @sum17(i64, i64, i64, i64, i64, i64, i64, i64, i64, i64,"
        " i64, i64, i64, i64, i64, i64, i64)\n"
        "define i64 @call_sum17() {\n"
        "entry:\n"
        "  %r = call i64 @sum17(i64 1, i64 2, i64 3, i64 4, i64 5, i64 6, i64 7,"
        " i64 8, i64 9, i64 10, i64 11, i64 12, i64 13, i64 14, i64 15, i64 16,"
        " i64 17)\n"
        "  ret i64 %r\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    TEST_ASSERT(jit != NULL, "jit create");

    int64_t (*sum17_fn)(int64_t, int64_t, int64_t, int64_t, int64_t,
                        int64_t, int64_t, int64_t, int64_t, int64_t,
                        int64_t, int64_t, int64_t, int64_t, int64_t,
                        int64_t, int64_t) = sum17;
    void *sum17_addr = NULL;
    memcpy(&sum17_addr, &sum17_fn, sizeof(sum17_addr));
    lr_jit_add_symbol(jit, "sum17", sum17_addr);

    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(void);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "call_sum17");
    TEST_ASSERT(fn != NULL, "function lookup");
    TEST_ASSERT_EQ(fn(), 153, "sum17(1..17) = 153");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fsub_double(void) {
    const char *src =
        "define double @fsub64(double %a, double %b) {\n"
        "entry:\n"
        "  %c = fsub double %a, %b\n"
        "  ret double %c\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef double (*fn_t)(double, double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "fsub64");
    TEST_ASSERT(fn != NULL, "function lookup");

    double out = fn(10.5, 3.25);
    TEST_ASSERT(out > 7.24 && out < 7.26, "fsub64 result is 7.25");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fdiv_double(void) {
    const char *src =
        "define double @fdiv64(double %a, double %b) {\n"
        "entry:\n"
        "  %c = fdiv double %a, %b\n"
        "  ret double %c\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef double (*fn_t)(double, double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "fdiv64");
    TEST_ASSERT(fn != NULL, "function lookup");

    double out = fn(15.0, 4.0);
    TEST_ASSERT(out > 3.74 && out < 3.76, "fdiv64 result is 3.75");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fneg_double(void) {
    const char *src =
        "define double @fneg64(double %a) {\n"
        "entry:\n"
        "  %c = fneg double %a\n"
        "  ret double %c\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef double (*fn_t)(double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "fneg64");
    TEST_ASSERT(fn != NULL, "function lookup");

    double out = fn(42.5);
    TEST_ASSERT(out < -42.49 && out > -42.51, "fneg64 result is -42.5");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_sitofp_i64_f64(void) {
    const char *src =
        "define double @i2d(i64 %x) {\n"
        "entry:\n"
        "  %d = sitofp i64 %x to double\n"
        "  ret double %d\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef double (*fn_t)(int64_t);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "i2d");
    TEST_ASSERT(fn != NULL, "function lookup");

    double out = fn(42);
    TEST_ASSERT(out > 41.99 && out < 42.01, "sitofp 42 -> 42.0");

    out = fn(-7);
    TEST_ASSERT(out < -6.99 && out > -7.01, "sitofp -7 -> -7.0");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fptosi_f64_i64(void) {
    const char *src =
        "define i64 @d2i(double %x) {\n"
        "entry:\n"
        "  %i = fptosi double %x to i64\n"
        "  ret i64 %i\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "d2i");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(42.9), 42, "fptosi 42.9 -> 42");
    TEST_ASSERT_EQ(fn(-7.1), -7, "fptosi -7.1 -> -7");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fpext_f32_f64(void) {
    const char *src =
        "define double @ext(float %x) {\n"
        "entry:\n"
        "  %d = fpext float %x to double\n"
        "  ret double %d\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef double (*fn_t)(float);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "ext");
    TEST_ASSERT(fn != NULL, "function lookup");

    double out = fn(3.5f);
    TEST_ASSERT(out > 3.49 && out < 3.51, "fpext 3.5f -> 3.5");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fptrunc_f64_f32(void) {
    const char *src =
        "define float @trunc(double %x) {\n"
        "entry:\n"
        "  %f = fptrunc double %x to float\n"
        "  ret float %f\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef float (*fn_t)(double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "trunc");
    TEST_ASSERT(fn != NULL, "function lookup");

    float out = fn(2.75);
    TEST_ASSERT(out > 2.74f && out < 2.76f, "fptrunc 2.75 -> 2.75f");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fcmp_oeq(void) {
    const char *src =
        "define i1 @cmp_oeq(double %a, double %b) {\n"
        "entry:\n"
        "  %c = fcmp oeq double %a, %b\n"
        "  ret i1 %c\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef uint8_t (*fn_t)(double, double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "cmp_oeq");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(3.14, 3.14), 1, "3.14 oeq 3.14 = true");
    TEST_ASSERT_EQ(fn(3.14, 2.71), 0, "3.14 oeq 2.71 = false");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_fp_arithmetic_chain(void) {
    const char *src =
        "define double @chain(double %a, double %b) {\n"
        "entry:\n"
        "  %sum = fadd double %a, %b\n"
        "  %prod = fmul double %sum, %a\n"
        "  %diff = fsub double %prod, %b\n"
        "  ret double %diff\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef double (*fn_t)(double, double);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "chain");
    TEST_ASSERT(fn != NULL, "function lookup");

    /* (3+2)*3 - 2 = 15 - 2 = 13 */
    double out = fn(3.0, 2.0);
    TEST_ASSERT(out > 12.99 && out < 13.01, "chain(3,2) = 13.0");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_insert_extractvalue_struct_fields(void) {
    const char *src =
        "define i64 @ins_ext(i64 %x) {\n"
        "entry:\n"
        "  %ins0 = insertvalue { i64, i64 } undef, i64 11, 0\n"
        "  %ins1 = insertvalue { i64, i64 } %ins0, i64 %x, 1\n"
        "  %a = extractvalue { i64, i64 } %ins1, 0\n"
        "  %b = extractvalue { i64, i64 } %ins1, 1\n"
        "  %sum = add i64 %a, %b\n"
        "  ret i64 %sum\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int64_t (*fn_t)(int64_t);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "ins_ext");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(31), 42, "insert/extract keeps both fields");
    TEST_ASSERT_EQ(fn(-11), 0, "insert/extract signed value");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

int test_jit_late_frame_patch_and_phi_slots(void) {
    const char *src =
        "define i32 @frame_phi(i32 %flag) {\n"
        "entry:\n"
        "  %is_zero = icmp eq i32 %flag, 0\n"
        "  br i1 %is_zero, label %fast, label %slow\n"
        "fast:\n"
        "  ret i32 7\n"
        "slow:\n"
        "  %is_one = icmp eq i32 %flag, 1\n"
        "  br i1 %is_one, label %s1, label %s2\n"
        "s1:\n"
        "  br label %join\n"
        "join:\n"
        "  %base = phi i64 [10, %s1], [20, %s2]\n"
        "  %p = alloca i64\n"
        "  store i64 %base, ptr %p\n"
        "  %v = load i64, ptr %p\n"
        "  %sum = add i64 %v, 32\n"
        "  %ret = trunc i64 %sum to i32\n"
        "  ret i32 %ret\n"
        "s2:\n"
        "  br label %join\n"
        "}\n";
    lr_arena_t *arena = lr_arena_create(0);
    lr_module_t *m = parse(src, arena);
    TEST_ASSERT(m != NULL, "parse");

    lr_jit_t *jit = lr_jit_create();
    int rc = lr_jit_add_module(jit, m);
    TEST_ASSERT_EQ(rc, 0, "jit add module");

    typedef int (*fn_t)(int);
    fn_t fn; LR_JIT_GET_FN(fn, jit, "frame_phi");
    TEST_ASSERT(fn != NULL, "function lookup");

    TEST_ASSERT_EQ(fn(0), 7, "fast return path");
    TEST_ASSERT_EQ(fn(1), 42, "phi path via s1");
    TEST_ASSERT_EQ(fn(2), 52, "phi path via late predecessor s2");

    lr_jit_destroy(jit);
    lr_arena_destroy(arena);
    return 0;
}

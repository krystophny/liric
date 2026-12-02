#include "platform.h"
#include "platform_os.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Every target's stubs are compiled into every host so that object emission
   picks them by target, never by host. */
#include "platform_intrinsic_blobs_aarch64.h"
#include "platform_intrinsic_blobs_riscv64.h"
#include "platform_intrinsic_blobs_x86_64.h"

typedef struct {
    const char *name;
    const uint8_t *blob_begin;
    const uint8_t *blob_end;
} lr_platform_intrinsic_desc_t;

typedef struct {
    const lr_platform_intrinsic_desc_t *entries;
    size_t count;
} lr_platform_intrinsic_table_t;

/* X(intrinsic name, stub name) for stubs that every target provides. */
#define LR_STUBS_COMMON(X) \
    X("llvm.fabs.f32", llvm_fabs_f32) \
    X("llvm.fabs.f64", llvm_fabs_f64) \
    X("llvm.lifetime.start.p0", llvm_lifetime_start) \
    X("llvm.lifetime.end.p0", llvm_lifetime_end) \
    X("llvm.sqrt.f32", llvm_sqrt_f32) \
    X("llvm.sqrt.f64", llvm_sqrt_f64) \
    X("llvm.exp.f32", llvm_exp_f32) \
    X("llvm.exp.f64", llvm_exp_f64) \
    X("llvm.pow.f32", llvm_pow_f32) \
    X("llvm.pow.f64", llvm_pow_f64) \
    X("llvm.copysign.f32", llvm_copysign_f32) \
    X("llvm.copysign.f64", llvm_copysign_f64) \
    X("llvm.powi.f32", llvm_powi_f32_i32) \
    X("llvm.powi.f64", llvm_powi_f64_i32) \
    X("llvm.powi.f32.i32", llvm_powi_f32_i32) \
    X("llvm.powi.f64.i32", llvm_powi_f64_i32) \
    X("llvm.powi.f32.i64", llvm_powi_f32_i64) \
    X("llvm.powi.f64.i64", llvm_powi_f64_i64) \
    X("llvm.memset.p0i8.i32", llvm_memset_i32) \
    X("llvm.memset.p0i8.i64", llvm_memset_i64) \
    X("llvm.memset.p0.i32", llvm_memset_i32) \
    X("llvm.memset.p0.i64", llvm_memset_i64) \
    X("llvm.memcpy.p0i8.p0i8.i32", llvm_memcpy_i32) \
    X("llvm.memcpy.p0i8.p0i8.i64", llvm_memcpy_i64) \
    X("llvm.memcpy.p0.p0.i32", llvm_memcpy_i32) \
    X("llvm.memcpy.p0.p0.i64", llvm_memcpy_i64) \
    X("llvm.memmove.p0i8.p0i8.i32", llvm_memmove_i32) \
    X("llvm.memmove.p0i8.p0i8.i64", llvm_memmove_i64) \
    X("llvm.memmove.p0.p0.i32", llvm_memmove_i32) \
    X("llvm.memmove.p0.p0.i64", llvm_memmove_i64) \
    X("llvm.sin.f32", llvm_sin_f32) \
    X("llvm.sin.f64", llvm_sin_f64) \
    X("llvm.cos.f32", llvm_cos_f32) \
    X("llvm.cos.f64", llvm_cos_f64) \
    X("llvm.log.f32", llvm_log_f32) \
    X("llvm.log.f64", llvm_log_f64) \
    X("llvm.log2.f32", llvm_log2_f32) \
    X("llvm.log2.f64", llvm_log2_f64) \
    X("llvm.log10.f32", llvm_log10_f32) \
    X("llvm.log10.f64", llvm_log10_f64) \
    X("llvm.exp2.f32", llvm_exp2_f32) \
    X("llvm.exp2.f64", llvm_exp2_f64) \
    X("llvm.floor.f32", llvm_floor_f32) \
    X("llvm.floor.f64", llvm_floor_f64) \
    X("llvm.ceil.f32", llvm_ceil_f32) \
    X("llvm.ceil.f64", llvm_ceil_f64) \
    X("llvm.trunc.f32", llvm_trunc_f32) \
    X("llvm.trunc.f64", llvm_trunc_f64) \
    X("llvm.round.f32", llvm_round_f32) \
    X("llvm.round.f64", llvm_round_f64) \
    X("llvm.rint.f32", llvm_rint_f32) \
    X("llvm.rint.f64", llvm_rint_f64) \
    X("llvm.nearbyint.f32", llvm_nearbyint_f32) \
    X("llvm.nearbyint.f64", llvm_nearbyint_f64) \
    X("llvm.fma.f32", llvm_fma_f32) \
    X("llvm.fma.f64", llvm_fma_f64) \
    X("llvm.fmuladd.f32", llvm_fma_f32) \
    X("llvm.fmuladd.f64", llvm_fma_f64) \
    X("llvm.fmuladd.v2f32", llvm_fmuladd_v2f32) \
    X("llvm.fmuladd.v4f32", llvm_fmuladd_v4f32) \
    X("llvm.fmuladd.v2f64", llvm_fmuladd_v2f64) \
    X("llvm.minnum.f32", llvm_minnum_f32) \
    X("llvm.minnum.f64", llvm_minnum_f64) \
    X("llvm.maxnum.f32", llvm_maxnum_f32) \
    X("llvm.maxnum.f64", llvm_maxnum_f64) \
    X("llvm.abs.i8", llvm_abs_i8) \
    X("llvm.abs.i16", llvm_abs_i16) \
    X("llvm.abs.i32", llvm_abs_i32) \
    X("llvm.abs.i64", llvm_abs_i64) \
    X("llvm.ctpop.i8", llvm_ctpop_i8) \
    X("llvm.ctpop.i16", llvm_ctpop_i16) \
    X("llvm.ctpop.i32", llvm_ctpop_i32) \
    X("llvm.ctpop.i64", llvm_ctpop_i64) \
    X("llvm.cttz.i8", llvm_cttz_i8) \
    X("llvm.cttz.i16", llvm_cttz_i16) \
    X("llvm.cttz.i32", llvm_cttz_i32) \
    X("llvm.cttz.i64", llvm_cttz_i64) \
    X("llvm.ctlz.i8", llvm_ctlz_i8) \
    X("llvm.ctlz.i16", llvm_ctlz_i16) \
    X("llvm.ctlz.i32", llvm_ctlz_i32) \
    X("llvm.ctlz.i64", llvm_ctlz_i64) \
    X("llvm.objectsize.i32", llvm_objectsize_i32) \
    X("llvm.objectsize.i64", llvm_objectsize_i64) \
    X("llvm.assume", llvm_assume) \
    X("llvm.trap", llvm_trap) \
    X("llvm.is.fpclass.f32", llvm_is_fpclass_f32) \
    X("llvm.is.fpclass.f64", llvm_is_fpclass_f64)

/* Stubs that x86_64 and aarch64 provide beyond the common set. */
#define LR_STUBS_X86_64_AARCH64(X) \
    X("llvm.fabs.v2f32", llvm_fabs_v2f32) \
    X("llvm.fabs.v2f64", llvm_fabs_v2f64) \
    X("llvm.fshl.i8", llvm_fshl_i8) \
    X("llvm.fshl.i16", llvm_fshl_i16) \
    X("llvm.fshl.i32", llvm_fshl_i32) \
    X("llvm.fshl.i64", llvm_fshl_i64) \
    X("llvm.fshr.i8", llvm_fshr_i8) \
    X("llvm.fshr.i16", llvm_fshr_i16) \
    X("llvm.fshr.i32", llvm_fshr_i32) \
    X("llvm.fshr.i64", llvm_fshr_i64) \
    X("llvm.smax.i32", llvm_smax_i32) \
    X("llvm.smin.i32", llvm_smin_i32) \
    X("llvm.smax.i64", llvm_smax_i64) \
    X("llvm.smin.i64", llvm_smin_i64) \
    X("llvm.umax.i32", llvm_umax_i32) \
    X("llvm.umin.i32", llvm_umin_i32) \
    X("llvm.umax.i64", llvm_umax_i64) \
    X("llvm.umin.i64", llvm_umin_i64)

/* Stubs that only riscv64 provides. */
#define LR_STUBS_RISCV64(X) \
    X("llvm.exp10.f32", llvm_exp10_f32) \
    X("llvm.exp10.f64", llvm_exp10_f64)

#define LR_BLOB_ENTRY(prefix, intrinsic, stub) \
    { intrinsic, prefix##stub, prefix##stub + sizeof(prefix##stub) },
#define LR_X86_64_ENTRY(intrinsic, stub) LR_BLOB_ENTRY(lr_x64blob_, intrinsic, stub)
#define LR_AARCH64_ENTRY(intrinsic, stub) LR_BLOB_ENTRY(lr_a64blob_, intrinsic, stub)
#define LR_RISCV64_ENTRY(intrinsic, stub) LR_BLOB_ENTRY(lr_rvblob_, intrinsic, stub)

static const lr_platform_intrinsic_desc_t g_x86_64_intrinsics[] = {
    LR_STUBS_COMMON(LR_X86_64_ENTRY)
    LR_STUBS_X86_64_AARCH64(LR_X86_64_ENTRY)
};

static const lr_platform_intrinsic_desc_t g_aarch64_intrinsics[] = {
    LR_STUBS_COMMON(LR_AARCH64_ENTRY)
    LR_STUBS_X86_64_AARCH64(LR_AARCH64_ENTRY)
};

static const lr_platform_intrinsic_desc_t g_riscv64_intrinsics[] = {
    LR_STUBS_COMMON(LR_RISCV64_ENTRY)
    LR_STUBS_RISCV64(LR_RISCV64_ENTRY)
};

#define LR_TABLE(t) { t, sizeof(t) / sizeof(t[0]) }
static const lr_platform_intrinsic_table_t g_x86_64_table = LR_TABLE(g_x86_64_intrinsics);
static const lr_platform_intrinsic_table_t g_aarch64_table = LR_TABLE(g_aarch64_intrinsics);
static const lr_platform_intrinsic_table_t g_riscv64_table = LR_TABLE(g_riscv64_intrinsics);
static const lr_platform_intrinsic_table_t g_empty_table = { NULL, 0 };

/* The stubs follow the SysV/AAPCS64/LP64D calling conventions, so the JIT may
   use them only on hosts with that ABI. */
static const lr_platform_intrinsic_table_t *host_table(void) {
#if defined(__linux__) && defined(__x86_64__)
    return &g_x86_64_table;
#elif (defined(__linux__) || defined(__APPLE__)) && defined(__aarch64__)
    return &g_aarch64_table;
#elif defined(__linux__) && defined(__riscv) && __riscv_xlen == 64
    return &g_riscv64_table;
#else
    return &g_empty_table;
#endif
}

static const lr_platform_intrinsic_table_t *target_table(const char *target_name) {
    if (!target_name)
        return &g_empty_table;
    if (strcmp(target_name, "x86_64") == 0)
        return &g_x86_64_table;
    if (strcmp(target_name, "aarch64") == 0 || strcmp(target_name, "arm64") == 0)
        return &g_aarch64_table;
    if (strncmp(target_name, "riscv", 5) == 0 || strncmp(target_name, "rv64", 4) == 0)
        return &g_riscv64_table;
    return &g_empty_table;
}

static const char *normalize_intrinsic_name(const char *name) {
    if (!name)
        return NULL;
    while (*name == '\1' || *name == '_')
        name++;
    return name;
}

/* Overloads that differ only in the pointer-type suffix share one stub. */
static const char *blob_family_name(const char *name) {
    static const struct { const char *prefix; const char *canonical; } families[] = {
        { "llvm.lifetime.start.", "llvm.lifetime.start.p0" },
        { "llvm.lifetime.end.", "llvm.lifetime.end.p0" },
        { "llvm.objectsize.i32.", "llvm.objectsize.i32" },
        { "llvm.objectsize.i64.", "llvm.objectsize.i64" },
    };
    size_t i;
    for (i = 0; i < sizeof(families) / sizeof(families[0]); i++) {
        if (strncmp(name, families[i].prefix, strlen(families[i].prefix)) == 0)
            return families[i].canonical;
    }
    return name;
}

static const lr_platform_intrinsic_desc_t *
lookup_intrinsic(const lr_platform_intrinsic_table_t *table, const char *name) {
    size_t i;
    if (!name || !name[0])
        return NULL;
    name = blob_family_name(name);
    for (i = 0; i < table->count; i++) {
        if (strcmp(table->entries[i].name, name) == 0)
            return &table->entries[i];
    }
    return NULL;
}

static bool starts_with(const char *s, const char *prefix) {
    if (!s || !prefix)
        return false;
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static bool parse_int_suffix_bits(const char *name,
                                  const char *prefix,
                                  unsigned *out_bits) {
    const char *p;
    unsigned bits = 0;
    if (!name || !prefix || !out_bits)
        return false;
    if (!starts_with(name, prefix))
        return false;
    p = name + strlen(prefix);
    if (*p == '\0')
        return false;
    while (*p >= '0' && *p <= '9') {
        bits = bits * 10u + (unsigned)(*p - '0');
        p++;
    }
    if (*p != '\0')
        return false;
    *out_bits = bits;
    return true;
}

static uint64_t lr_intrin_umax_i64(uint64_t a, uint64_t b) { return (a > b) ? a : b; }
static uint64_t lr_intrin_umin_i64(uint64_t a, uint64_t b) { return (a < b) ? a : b; }
static int64_t lr_intrin_smax_i64(int64_t a, int64_t b) { return (a > b) ? a : b; }
static int64_t lr_intrin_smin_i64(int64_t a, int64_t b) { return (a < b) ? a : b; }
static uint32_t lr_intrin_umax_i32(uint32_t a, uint32_t b) { return (a > b) ? a : b; }
static uint32_t lr_intrin_umin_i32(uint32_t a, uint32_t b) { return (a < b) ? a : b; }
static int32_t lr_intrin_smax_i32(int32_t a, int32_t b) { return (a > b) ? a : b; }
static int32_t lr_intrin_smin_i32(int32_t a, int32_t b) { return (a < b) ? a : b; }

static int8_t lr_intrin_abs_i8(int8_t x, uint8_t poison) { (void)poison; return x < 0 ? (int8_t)-x : x; }
static int16_t lr_intrin_abs_i16(int16_t x, uint8_t poison) { (void)poison; return x < 0 ? (int16_t)-x : x; }
static int32_t lr_intrin_abs_i32_fallback(int32_t x, uint8_t poison) { (void)poison; return x < 0 ? -x : x; }
static int64_t lr_intrin_abs_i64_fallback(int64_t x, uint8_t poison) { (void)poison; return x < 0 ? -x : x; }

static void lr_intrin_noop(void) { }
static void lr_intrin_assume_i1(uint8_t cond) { (void)cond; }
static void lr_intrin_trap(void) { abort(); }

/* Unknown object size sentinel for llvm.objectsize.* intrinsics.
   Returning all-ones matches "unknown size" semantics used by fortified libc
   lowering paths and avoids rejecting host-clang generated IR in no-link mode. */
static uint64_t lr_intrin_objectsize_i64_unknown(const void *ptr, ...) {
    (void)ptr;
    return UINT64_MAX;
}

static uint32_t lr_intrin_objectsize_i32_unknown(const void *ptr, ...) {
    (void)ptr;
    return UINT32_MAX;
}

static double lr_intrin_exp10_f64(double x) { return pow(10.0, x); }
static float lr_intrin_exp10_f32(float x) { return powf(10.0f, x); }

static uint8_t lr_intrin_ctpop_i8(uint8_t x) {
    uint8_t c = 0;
    while (x) {
        x &= (uint8_t)(x - 1u);
        c++;
    }
    return c;
}

static uint16_t lr_intrin_ctpop_i16(uint16_t x) {
    uint16_t c = 0;
    while (x) {
        x &= (uint16_t)(x - 1u);
        c++;
    }
    return c;
}

static uint32_t lr_intrin_ctpop_i32(uint32_t x) {
    uint32_t c = 0;
    while (x) {
        x &= (x - 1u);
        c++;
    }
    return c;
}

static uint64_t lr_intrin_ctpop_i64(uint64_t x) {
    uint64_t c = 0;
    while (x) {
        x &= (x - 1u);
        c++;
    }
    return c;
}

static uint8_t lr_intrin_ctlz_i8(uint8_t x, uint8_t is_zero_undef) {
    uint8_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 8;
    while ((x & 0x80u) == 0u) {
        n++;
        x <<= 1;
    }
    return n;
}

static uint16_t lr_intrin_ctlz_i16(uint16_t x, uint8_t is_zero_undef) {
    uint16_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 16;
    while ((x & 0x8000u) == 0u) {
        n++;
        x <<= 1;
    }
    return n;
}

static uint32_t lr_intrin_ctlz_i32(uint32_t x, uint8_t is_zero_undef) {
    uint32_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 32;
    while ((x & 0x80000000u) == 0u) {
        n++;
        x <<= 1;
    }
    return n;
}

static uint64_t lr_intrin_ctlz_i64(uint64_t x, uint8_t is_zero_undef) {
    uint64_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 64;
    while ((x & 0x8000000000000000ULL) == 0ULL) {
        n++;
        x <<= 1;
    }
    return n;
}

static uint8_t lr_intrin_cttz_i8(uint8_t x, uint8_t is_zero_undef) {
    uint8_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 8;
    while ((x & 1u) == 0u) {
        n++;
        x >>= 1;
    }
    return n;
}

static uint16_t lr_intrin_cttz_i16(uint16_t x, uint8_t is_zero_undef) {
    uint16_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 16;
    while ((x & 1u) == 0u) {
        n++;
        x >>= 1;
    }
    return n;
}

static uint32_t lr_intrin_cttz_i32(uint32_t x, uint8_t is_zero_undef) {
    uint32_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 32;
    while ((x & 1u) == 0u) {
        n++;
        x >>= 1;
    }
    return n;
}

static uint64_t lr_intrin_cttz_i64(uint64_t x, uint8_t is_zero_undef) {
    uint64_t n = 0;
    if (x == 0)
        return is_zero_undef ? 0 : 64;
    while ((x & 1u) == 0u) {
        n++;
        x >>= 1;
    }
    return n;
}

static uint8_t lr_intrin_fshl_i8(uint8_t a, uint8_t b, uint8_t s) {
    unsigned sh = (unsigned)s & 7u;
    if (sh == 0u)
        return a;
    return (uint8_t)((uint8_t)(a << sh) | (uint8_t)(b >> (8u - sh)));
}

static uint16_t lr_intrin_fshl_i16(uint16_t a, uint16_t b, uint16_t s) {
    unsigned sh = (unsigned)s & 15u;
    if (sh == 0u)
        return a;
    return (uint16_t)((uint16_t)(a << sh) | (uint16_t)(b >> (16u - sh)));
}

static uint32_t lr_intrin_fshl_i32(uint32_t a, uint32_t b, uint32_t s) {
    unsigned sh = s & 31u;
    if (sh == 0u)
        return a;
    return (a << sh) | (b >> (32u - sh));
}

static uint64_t lr_intrin_fshl_i64(uint64_t a, uint64_t b, uint64_t s) {
    unsigned sh = (unsigned)(s & 63u);
    if (sh == 0u)
        return a;
    return (a << sh) | (b >> (64u - sh));
}

static uint8_t lr_intrin_fshr_i8(uint8_t a, uint8_t b, uint8_t s) {
    unsigned sh = (unsigned)s & 7u;
    if (sh == 0u)
        return b;
    return (uint8_t)((uint8_t)(b >> sh) | (uint8_t)(a << (8u - sh)));
}

static uint16_t lr_intrin_fshr_i16(uint16_t a, uint16_t b, uint16_t s) {
    unsigned sh = (unsigned)s & 15u;
    if (sh == 0u)
        return b;
    return (uint16_t)((uint16_t)(b >> sh) | (uint16_t)(a << (16u - sh)));
}

static uint32_t lr_intrin_fshr_i32(uint32_t a, uint32_t b, uint32_t s) {
    unsigned sh = s & 31u;
    if (sh == 0u)
        return b;
    return (b >> sh) | (a << (32u - sh));
}

static uint64_t lr_intrin_fshr_i64(uint64_t a, uint64_t b, uint64_t s) {
    unsigned sh = (unsigned)(s & 63u);
    if (sh == 0u)
        return b;
    return (b >> sh) | (a << (64u - sh));
}

static const char *intrinsic_libc_name_impl(const char *name) {
    if (!name || strncmp(name, "llvm.", 5) != 0)
        return NULL;

    if (strcmp(name, "llvm.fabs.f32") == 0) return "fabsf";
    if (strcmp(name, "llvm.fabs.f64") == 0) return "fabs";
    if (strcmp(name, "llvm.sqrt.f32") == 0) return "sqrtf";
    if (strcmp(name, "llvm.sqrt.f64") == 0) return "sqrt";
    if (strcmp(name, "llvm.pow.f32") == 0) return "powf";
    if (strcmp(name, "llvm.pow.f64") == 0) return "pow";
    if (strcmp(name, "llvm.copysign.f32") == 0) return "copysignf";
    if (strcmp(name, "llvm.copysign.f64") == 0) return "copysign";
    if (strcmp(name, "llvm.sin.f32") == 0) return "sinf";
    if (strcmp(name, "llvm.sin.f64") == 0) return "sin";
    if (strcmp(name, "llvm.asin.f32") == 0) return "asinf";
    if (strcmp(name, "llvm.asin.f64") == 0) return "asin";
    if (strcmp(name, "llvm.acos.f32") == 0) return "acosf";
    if (strcmp(name, "llvm.acos.f64") == 0) return "acos";
    if (strcmp(name, "llvm.atan.f32") == 0) return "atanf";
    if (strcmp(name, "llvm.atan.f64") == 0) return "atan";
    if (strcmp(name, "llvm.atan2.f32") == 0) return "atan2f";
    if (strcmp(name, "llvm.atan2.f64") == 0) return "atan2";
    if (strcmp(name, "llvm.cos.f32") == 0) return "cosf";
    if (strcmp(name, "llvm.cos.f64") == 0) return "cos";
    if (strcmp(name, "llvm.tan.f32") == 0) return "tanf";
    if (strcmp(name, "llvm.tan.f64") == 0) return "tan";
    if (strcmp(name, "llvm.exp.f32") == 0) return "expf";
    if (strcmp(name, "llvm.exp.f64") == 0) return "exp";
    if (strcmp(name, "llvm.exp10.f32") == 0) {
#if defined(__APPLE__)
        return "__exp10f";
#else
        return "exp10f";
#endif
    }
    if (strcmp(name, "llvm.exp10.f64") == 0) {
#if defined(__APPLE__)
        return "__exp10";
#else
        return "exp10";
#endif
    }
    if (strcmp(name, "llvm.exp2.f32") == 0) return "exp2f";
    if (strcmp(name, "llvm.exp2.f64") == 0) return "exp2";
    if (strcmp(name, "llvm.log.f32") == 0) return "logf";
    if (strcmp(name, "llvm.log.f64") == 0) return "log";
    if (strcmp(name, "llvm.log2.f32") == 0) return "log2f";
    if (strcmp(name, "llvm.log2.f64") == 0) return "log2";
    if (strcmp(name, "llvm.log10.f32") == 0) return "log10f";
    if (strcmp(name, "llvm.log10.f64") == 0) return "log10";
    if (strcmp(name, "llvm.sinh.f32") == 0) return "sinhf";
    if (strcmp(name, "llvm.sinh.f64") == 0) return "sinh";
    if (strcmp(name, "llvm.cosh.f32") == 0) return "coshf";
    if (strcmp(name, "llvm.cosh.f64") == 0) return "cosh";
    if (strcmp(name, "llvm.tanh.f32") == 0) return "tanhf";
    if (strcmp(name, "llvm.tanh.f64") == 0) return "tanh";
    if (strcmp(name, "llvm.floor.f32") == 0) return "floorf";
    if (strcmp(name, "llvm.floor.f64") == 0) return "floor";
    if (strcmp(name, "llvm.ceil.f32") == 0) return "ceilf";
    if (strcmp(name, "llvm.ceil.f64") == 0) return "ceil";
    if (strcmp(name, "llvm.trunc.f32") == 0) return "truncf";
    if (strcmp(name, "llvm.trunc.f64") == 0) return "trunc";
    if (strcmp(name, "llvm.round.f32") == 0) return "roundf";
    if (strcmp(name, "llvm.round.f64") == 0) return "round";
    if (strcmp(name, "llvm.rint.f32") == 0) return "rintf";
    if (strcmp(name, "llvm.rint.f64") == 0) return "rint";
    if (strcmp(name, "llvm.nearbyint.f32") == 0) return "nearbyintf";
    if (strcmp(name, "llvm.nearbyint.f64") == 0) return "nearbyint";
    if (strcmp(name, "llvm.fma.f32") == 0) return "fmaf";
    if (strcmp(name, "llvm.fma.f64") == 0) return "fma";
    if (strcmp(name, "llvm.fmuladd.f32") == 0) return "fmaf";
    if (strcmp(name, "llvm.fmuladd.f64") == 0) return "fma";
    if (strcmp(name, "llvm.maximum.f32") == 0) return "fmaxf";
    if (strcmp(name, "llvm.maximum.f64") == 0) return "fmax";
    if (strcmp(name, "llvm.maxnum.f32") == 0) return "fmaxf";
    if (strcmp(name, "llvm.maxnum.f64") == 0) return "fmax";
    if (strcmp(name, "llvm.minimum.f32") == 0) return "fminf";
    if (strcmp(name, "llvm.minimum.f64") == 0) return "fmin";
    if (strcmp(name, "llvm.minnum.f32") == 0) return "fminf";
    if (strcmp(name, "llvm.minnum.f64") == 0) return "fmin";
    if (strcmp(name, "llvm.abs.i32") == 0) return "abs";
    if (strcmp(name, "llvm.abs.i64") == 0) return "llabs";

    if (starts_with(name, "llvm.memcpy.")) return "memcpy";
    if (starts_with(name, "llvm.memmove.")) return "memmove";
    if (starts_with(name, "llvm.memset.")) return "memset";

    return NULL;
}

static void *resolve_builtin_intrinsic_addr(const char *name) {
    unsigned bits = 0;
    if (!name || !name[0])
        return NULL;

    if (strcmp(name, "llvm.umax.i64") == 0) return (void *)(uintptr_t)lr_intrin_umax_i64;
    if (strcmp(name, "llvm.umin.i64") == 0) return (void *)(uintptr_t)lr_intrin_umin_i64;
    if (strcmp(name, "llvm.smax.i64") == 0) return (void *)(uintptr_t)lr_intrin_smax_i64;
    if (strcmp(name, "llvm.smin.i64") == 0) return (void *)(uintptr_t)lr_intrin_smin_i64;
    if (strcmp(name, "llvm.umax.i32") == 0) return (void *)(uintptr_t)lr_intrin_umax_i32;
    if (strcmp(name, "llvm.umin.i32") == 0) return (void *)(uintptr_t)lr_intrin_umin_i32;
    if (strcmp(name, "llvm.smax.i32") == 0) return (void *)(uintptr_t)lr_intrin_smax_i32;
    if (strcmp(name, "llvm.smin.i32") == 0) return (void *)(uintptr_t)lr_intrin_smin_i32;

    if (strcmp(name, "llvm.abs.i8") == 0) return (void *)(uintptr_t)lr_intrin_abs_i8;
    if (strcmp(name, "llvm.abs.i16") == 0) return (void *)(uintptr_t)lr_intrin_abs_i16;
    if (strcmp(name, "llvm.abs.i32") == 0) return (void *)(uintptr_t)lr_intrin_abs_i32_fallback;
    if (strcmp(name, "llvm.abs.i64") == 0) return (void *)(uintptr_t)lr_intrin_abs_i64_fallback;

    if (starts_with(name, "llvm.assume")) return (void *)(uintptr_t)lr_intrin_assume_i1;
    if (starts_with(name, "llvm.lifetime.start")) return (void *)(uintptr_t)lr_intrin_noop;
    if (starts_with(name, "llvm.lifetime.end")) return (void *)(uintptr_t)lr_intrin_noop;
    if (starts_with(name, "llvm.dbg.declare")) return (void *)(uintptr_t)lr_intrin_noop;
    if (starts_with(name, "llvm.dbg.value")) return (void *)(uintptr_t)lr_intrin_noop;
    if (strcmp(name, "llvm.trap") == 0) return (void *)(uintptr_t)lr_intrin_trap;

    if (strcmp(name, "llvm.exp10.f64") == 0 || strcmp(name, "exp10") == 0)
        return (void *)(uintptr_t)lr_intrin_exp10_f64;
    if (strcmp(name, "llvm.exp10.f32") == 0 || strcmp(name, "exp10f") == 0)
        return (void *)(uintptr_t)lr_intrin_exp10_f32;

    if (strcmp(name, "llvm.objectsize.i64") == 0 ||
        starts_with(name, "llvm.objectsize.i64.")) {
        return (void *)(uintptr_t)lr_intrin_objectsize_i64_unknown;
    }
    if (strcmp(name, "llvm.objectsize.i32") == 0 ||
        starts_with(name, "llvm.objectsize.i32.")) {
        return (void *)(uintptr_t)lr_intrin_objectsize_i32_unknown;
    }

    if (parse_int_suffix_bits(name, "llvm.ctpop.i", &bits)) {
        if (bits == 8) return (void *)(uintptr_t)lr_intrin_ctpop_i8;
        if (bits == 16) return (void *)(uintptr_t)lr_intrin_ctpop_i16;
        if (bits == 32) return (void *)(uintptr_t)lr_intrin_ctpop_i32;
        if (bits == 64) return (void *)(uintptr_t)lr_intrin_ctpop_i64;
        return NULL;
    }
    if (parse_int_suffix_bits(name, "llvm.ctlz.i", &bits)) {
        if (bits == 8) return (void *)(uintptr_t)lr_intrin_ctlz_i8;
        if (bits == 16) return (void *)(uintptr_t)lr_intrin_ctlz_i16;
        if (bits == 32) return (void *)(uintptr_t)lr_intrin_ctlz_i32;
        if (bits == 64) return (void *)(uintptr_t)lr_intrin_ctlz_i64;
        return NULL;
    }
    if (parse_int_suffix_bits(name, "llvm.cttz.i", &bits)) {
        if (bits == 8) return (void *)(uintptr_t)lr_intrin_cttz_i8;
        if (bits == 16) return (void *)(uintptr_t)lr_intrin_cttz_i16;
        if (bits == 32) return (void *)(uintptr_t)lr_intrin_cttz_i32;
        if (bits == 64) return (void *)(uintptr_t)lr_intrin_cttz_i64;
        return NULL;
    }
    if (parse_int_suffix_bits(name, "llvm.fshl.i", &bits)) {
        if (bits == 8) return (void *)(uintptr_t)lr_intrin_fshl_i8;
        if (bits == 16) return (void *)(uintptr_t)lr_intrin_fshl_i16;
        if (bits == 32) return (void *)(uintptr_t)lr_intrin_fshl_i32;
        if (bits == 64) return (void *)(uintptr_t)lr_intrin_fshl_i64;
        return NULL;
    }
    if (parse_int_suffix_bits(name, "llvm.fshr.i", &bits)) {
        if (bits == 8) return (void *)(uintptr_t)lr_intrin_fshr_i8;
        if (bits == 16) return (void *)(uintptr_t)lr_intrin_fshr_i16;
        if (bits == 32) return (void *)(uintptr_t)lr_intrin_fshr_i32;
        if (bits == 64) return (void *)(uintptr_t)lr_intrin_fshr_i64;
        return NULL;
    }

    return NULL;
}

static bool is_target_lowered_intrinsic(const char *name) {
    return starts_with(name, "llvm.va_start") ||
           starts_with(name, "llvm.va_end") ||
           starts_with(name, "llvm.va_copy");
}

int lr_platform_intrinsic_lookup(const char *name,
                                 lr_platform_intrinsic_info_t *out_info) {
    const char *canonical = normalize_intrinsic_name(name);
    const lr_platform_intrinsic_desc_t *d = NULL;
    const char *libc_name = NULL;
    void *builtin_addr = NULL;
    bool known = false;
    lr_platform_intrinsic_strategy_t preferred = LR_PLATFORM_INTRINSIC_UNSUPPORTED;

    if (!canonical || !canonical[0]) {
        if (out_info)
            memset(out_info, 0, sizeof(*out_info));
        return 0;
    }

    d = lookup_intrinsic(host_table(), canonical);
    libc_name = intrinsic_libc_name_impl(canonical);
    builtin_addr = resolve_builtin_intrinsic_addr(canonical);

    if (d && d->blob_begin && d->blob_end && d->blob_end > d->blob_begin) {
        known = true;
        preferred = LR_PLATFORM_INTRINSIC_BLOB;
    } else if (libc_name) {
        known = true;
        preferred = LR_PLATFORM_INTRINSIC_EXTERN_SYMBOL;
    } else if (builtin_addr) {
        known = true;
        preferred = LR_PLATFORM_INTRINSIC_BUILTIN;
    } else if (is_target_lowered_intrinsic(canonical)) {
        known = true;
        preferred = LR_PLATFORM_INTRINSIC_TARGET_LOWER;
    }

    if (out_info) {
        memset(out_info, 0, sizeof(*out_info));
        out_info->canonical_name = canonical;
        out_info->libc_name = libc_name;
        out_info->blob_begin = d ? d->blob_begin : NULL;
        out_info->blob_end = d ? d->blob_end : NULL;
        out_info->preferred_strategy = preferred;
        out_info->known = known;
        out_info->has_blob = d && d->blob_begin && d->blob_end && d->blob_end > d->blob_begin;
        out_info->has_builtin = builtin_addr != NULL;
    }

    return known ? 1 : 0;
}

static void *resolve_symbol_handle(void *handle, const char *name) {
    void *addr;
    if (!name || !name[0])
        return NULL;

    if (handle) {
        addr = lr_platform_dlsym(handle, name);
        if (addr)
            return addr;
        if (name[0] == '_')
            return lr_platform_dlsym(handle, name + 1);
        return NULL;
    }

    addr = lr_platform_dlsym_default(name);
    if (addr)
        return addr;
    if (name[0] == '_')
        return lr_platform_dlsym_default(name + 1);
    return NULL;
}

void *lr_platform_intrinsic_resolve_addr(const char *name, void *runtime_handle) {
    const char *canonical = normalize_intrinsic_name(name);
    void *addr;

    if (!canonical || !canonical[0])
        return NULL;

    /* No libc fallback. Resolve only from runtime handle or builtins. */
    if (runtime_handle) {
        const char *sym = intrinsic_libc_name_impl(canonical);
        if (sym) {
            addr = resolve_symbol_handle(runtime_handle, sym);
            if (addr)
                return addr;
        }
    }

    addr = resolve_builtin_intrinsic_addr(canonical);
    if (addr)
        return addr;

    return NULL;
}

size_t lr_platform_intrinsic_registry_count(void) {
    return host_table()->count;
}

const char *lr_platform_intrinsic_registry_name(size_t idx) {
    if (idx >= host_table()->count)
        return NULL;
    return host_table()->entries[idx].name;
}

const char *lr_platform_intrinsic_libc_name(const char *name) {
    const char *canonical = normalize_intrinsic_name(name);
    const char *mapped;
    if (!canonical || !canonical[0])
        return name;
    mapped = intrinsic_libc_name_impl(canonical);
    if (mapped)
        return mapped;
    return name;
}


bool lr_platform_intrinsic_supported_for_target(const char *name,
                                                 const char *target_name) {
    const uint8_t *begin, *end;
    return lr_platform_intrinsic_blob_lookup_for_target(name, target_name,
                                                        &begin, &end);
}

bool lr_platform_intrinsic_blob_lookup_for_target(const char *name,
                                                   const char *target_name,
                                                   const uint8_t **begin,
                                                   const uint8_t **end) {
    const lr_platform_intrinsic_desc_t *d =
        lookup_intrinsic(target_table(target_name), normalize_intrinsic_name(name));
    if (!begin || !end || !d)
        return false;
    *begin = d->blob_begin;
    *end = d->blob_end;
    return true;
}

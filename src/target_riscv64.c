#include "target_riscv64.h"

#include "ir.h"
#include "objfile.h"
#include "target_common.h"

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RV_OPCODE_OP     0x33u
#define RV_OPCODE_OPIMM  0x13u
#define RV_OPCODE_LUI    0x37u
#define RV_OPCODE_JAL    0x6Fu
#define RV_OPCODE_JALR   0x67u
#define RV_OPCODE_OPFP   0x53u
#define RV_OPCODE_LOAD   0x03u
#define RV_OPCODE_STORE  0x23u
#define RV_OPCODE_BRANCH 0x63u
#define RV_OPCODE_LOADFP  0x07u
#define RV_OPCODE_STOREFP 0x27u

#define RV_FUNCT3_ADD_SUB 0x0u
#define RV_FUNCT3_AND      0x7u
#define RV_FUNCT3_OR       0x6u
#define RV_FUNCT3_XOR      0x4u
#define RV_FUNCT3_SLL      0x1u
#define RV_FUNCT3_SRL_SRA  0x5u
#define RV_FUNCT3_DIV      0x4u
#define RV_FUNCT3_DIVU     0x5u
#define RV_FUNCT3_REM      0x6u
#define RV_FUNCT3_REMU     0x7u
#define RV_FUNCT3_D        0x3u

#define RV_FUNCT7_ADD     0x00u
#define RV_FUNCT7_SUB     0x20u
#define RV_FUNCT7_MULDIV  0x01u
#define RV_FUNCT7_SRL     0x00u
#define RV_FUNCT7_SRA     0x20u

typedef enum rv_reg_class {
    RV_REGCLS_GPR = 1,
    RV_REGCLS_FPR = 2,
} rv_reg_class_t;

typedef struct rv_emit_ctx {
    uint8_t *buf;
    size_t buflen;
    size_t pos;
} rv_emit_ctx_t;

typedef struct rv_vreg_map {
    uint8_t in_use;
    uint8_t cls;
    uint8_t reg;
} rv_vreg_map_t;

typedef struct rv_features {
    const char *name;
    bool ext_m;
    bool ext_f;
    bool ext_d;
} rv_features_t;

enum {
    RV_ERR_UNSUPPORTED_OP = -2,
};

static int rv_emit32(rv_emit_ctx_t *ec, uint32_t insn) {
    if (!ec || ec->pos + 4 > ec->buflen)
        return -1;
    ec->buf[ec->pos + 0] = (uint8_t)(insn);
    ec->buf[ec->pos + 1] = (uint8_t)(insn >> 8);
    ec->buf[ec->pos + 2] = (uint8_t)(insn >> 16);
    ec->buf[ec->pos + 3] = (uint8_t)(insn >> 24);
    ec->pos += 4;
    return 0;
}

static uint32_t rv_enc_r(uint8_t funct7, uint8_t rs2, uint8_t rs1,
                         uint8_t funct3, uint8_t rd, uint8_t opcode) {
    return ((uint32_t)(funct7 & 0x7Fu) << 25)
         | ((uint32_t)(rs2 & 0x1Fu) << 20)
         | ((uint32_t)(rs1 & 0x1Fu) << 15)
         | ((uint32_t)(funct3 & 0x7u) << 12)
         | ((uint32_t)(rd & 0x1Fu) << 7)
         | (uint32_t)(opcode & 0x7Fu);
}

static uint32_t rv_enc_i(int32_t imm, uint8_t rs1, uint8_t funct3,
                         uint8_t rd, uint8_t opcode) {
    uint32_t uimm = (uint32_t)imm & 0xFFFu;
    return (uimm << 20)
         | ((uint32_t)(rs1 & 0x1Fu) << 15)
         | ((uint32_t)(funct3 & 0x7u) << 12)
         | ((uint32_t)(rd & 0x1Fu) << 7)
         | (uint32_t)(opcode & 0x7Fu);
}

static uint32_t rv_enc_u(int32_t imm20, uint8_t rd, uint8_t opcode) {
    return ((uint32_t)imm20 & 0xFFFFF000u)
         | ((uint32_t)(rd & 0x1Fu) << 7)
         | (uint32_t)(opcode & 0x7Fu);
}

static uint32_t rv_enc_j(uint8_t rd, uint8_t opcode) {
    /* J-type with zero immediate -- offset filled by relocation patching */
    return ((uint32_t)(rd & 0x1Fu) << 7)
         | (uint32_t)(opcode & 0x7Fu);
}

static uint32_t rv_enc_s(int32_t imm, uint8_t rs2, uint8_t rs1,
                         uint8_t funct3, uint8_t opcode) {
    uint32_t uimm = (uint32_t)imm & 0xFFFu;
    return ((uimm >> 5) << 25)
         | ((uint32_t)(rs2 & 0x1Fu) << 20)
         | ((uint32_t)(rs1 & 0x1Fu) << 15)
         | ((uint32_t)(funct3 & 0x7u) << 12)
         | ((uimm & 0x1Fu) << 7)
         | (uint32_t)(opcode & 0x7Fu);
}

static int rv_type_is_fp(const lr_type_t *t) {
    return t && (t->kind == LR_TYPE_FLOAT || t->kind == LR_TYPE_DOUBLE);
}

static int rv_type_is_intlike(const lr_type_t *t) {
    if (!t)
        return 0;
    return t->kind == LR_TYPE_I1 || t->kind == LR_TYPE_I8 ||
           t->kind == LR_TYPE_I16 || t->kind == LR_TYPE_I32 ||
           t->kind == LR_TYPE_I64 || t->kind == LR_TYPE_PTR;
}

static int rv_emit_shift_imm(rv_emit_ctx_t *ec, uint8_t rd, uint8_t rs,
                             uint8_t funct3, uint8_t shamt) {
    return rv_emit32(ec, rv_enc_i((int32_t)(shamt & 0x3Fu), rs, funct3, rd, RV_OPCODE_OPIMM));
}

static int rv_emit_mv(rv_emit_ctx_t *ec, uint8_t rd, uint8_t rs) {
    return rv_emit32(ec, rv_enc_i(0, rs, RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OPIMM));
}

static int rv_emit_li32(rv_emit_ctx_t *ec, uint8_t rd, int32_t imm) {
    if (imm >= -2048 && imm <= 2047)
        return rv_emit32(ec, rv_enc_i(imm, RV_X0, RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OPIMM));

    int32_t hi20 = (imm + 0x800) & ~0xFFF;
    int32_t lo12 = imm - hi20;
    if (rv_emit32(ec, rv_enc_u(hi20, rd, RV_OPCODE_LUI)) != 0)
        return -1;
    return rv_emit32(ec, rv_enc_i(lo12, rd, RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OPIMM));
}

static int rv_emit_li64(rv_emit_ctx_t *ec, uint8_t rd, uint8_t scratch, int64_t imm) {
    if (imm >= INT32_MIN && imm <= INT32_MAX)
        return rv_emit_li32(ec, rd, (int32_t)imm);

    if (rd == scratch)
        return -1;

    uint64_t u = (uint64_t)imm;
    uint32_t hi = (uint32_t)(u >> 32);
    uint32_t lo = (uint32_t)u;

    if (rv_emit_li32(ec, rd, (int32_t)hi) != 0)
        return -1;
    if (rv_emit_shift_imm(ec, rd, rd, RV_FUNCT3_SLL, 32) != 0)
        return -1;

    if (rv_emit_li32(ec, scratch, (int32_t)lo) != 0)
        return -1;
    if (rv_emit_shift_imm(ec, scratch, scratch, RV_FUNCT3_SLL, 32) != 0)
        return -1;
    if (rv_emit_shift_imm(ec, scratch, scratch, RV_FUNCT3_SRL_SRA, 32) != 0)
        return -1;

    return rv_emit32(ec, rv_enc_r(RV_FUNCT7_ADD, scratch, rd,
                                  RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OP));
}

static int rv_emit_addi(rv_emit_ctx_t *ec, uint8_t rd, uint8_t rs, int32_t imm) {
    return rv_emit32(ec, rv_enc_i(imm, rs, RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OPIMM));
}

static int rv_emit_andi(rv_emit_ctx_t *ec, uint8_t rd, uint8_t rs, int32_t imm) {
    return rv_emit32(ec, rv_enc_i(imm, rs, RV_FUNCT3_AND, rd, RV_OPCODE_OPIMM));
}

/* beqz rs, +8: skips the single instruction that follows. */
static int rv_emit_beqz_skip1(rv_emit_ctx_t *ec, uint8_t rs) {
    return rv_emit32(ec, ((uint32_t)(rs & 0x1Fu) << 15) | (4u << 8) |
                             RV_OPCODE_BRANCH);
}

static int rv_emit_fp_move(rv_emit_ctx_t *ec, uint8_t rd, uint8_t rs, bool is_double) {
    uint8_t funct7 = is_double ? 0x11u : 0x10u;
    return rv_emit32(ec, rv_enc_r(funct7, rs, rs, 0x0u, rd, RV_OPCODE_OPFP));
}

static int rv_emit_fmv_w_x(rv_emit_ctx_t *ec, uint8_t fd, uint8_t rs) {
    return rv_emit32(ec, rv_enc_r(0x78u, 0u, rs, 0u, fd, RV_OPCODE_OPFP));
}

static int rv_emit_fmv_d_x(rv_emit_ctx_t *ec, uint8_t fd, uint8_t rs) {
    return rv_emit32(ec, rv_enc_r(0x79u, 0u, rs, 0u, fd, RV_OPCODE_OPFP));
}

static int rv_operand_gpr(rv_emit_ctx_t *ec,
                          const lr_operand_t *op,
                          const rv_vreg_map_t *vmap,
                          uint32_t vmap_n,
                          uint8_t scratch1,
                          uint8_t scratch2,
                          uint8_t *out_reg) {
    if (!ec || !op || !out_reg)
        return -1;

    if (op->kind == LR_VAL_VREG) {
        if (op->vreg >= vmap_n || !vmap[op->vreg].in_use || vmap[op->vreg].cls != RV_REGCLS_GPR)
            return -1;
        *out_reg = vmap[op->vreg].reg;
        return 0;
    }

    if (op->kind == LR_VAL_IMM_I64) {
        if (rv_emit_li64(ec, scratch1, scratch2, op->imm_i64) != 0)
            return -1;
        *out_reg = scratch1;
        return 0;
    }

    return -1;
}

static int rv_operand_fpr(rv_emit_ctx_t *ec,
                          const lr_operand_t *op,
                          const rv_vreg_map_t *vmap,
                          uint32_t vmap_n,
                          uint8_t gpr_s1,
                          uint8_t gpr_s2,
                          uint8_t fpr_s,
                          const rv_features_t *feat,
                          uint8_t *out_reg) {
    if (!ec || !op || !feat || !out_reg)
        return -1;

    if (!feat->ext_f)
        return -1;

    if (op->kind == LR_VAL_VREG) {
        if (op->vreg >= vmap_n || !vmap[op->vreg].in_use || vmap[op->vreg].cls != RV_REGCLS_FPR)
            return -1;
        *out_reg = vmap[op->vreg].reg;
        return 0;
    }

    if (op->kind == LR_VAL_IMM_F64) {
        if (!op->type)
            return -1;
        if (op->type->kind == LR_TYPE_FLOAT) {
            float f = (float)op->imm_f64;
            uint32_t bits = 0;
            memcpy(&bits, &f, sizeof(bits));
            if (rv_emit_li64(ec, gpr_s1, gpr_s2, (int64_t)(int32_t)bits) != 0)
                return -1;
            if (rv_emit_fmv_w_x(ec, fpr_s, gpr_s1) != 0)
                return -1;
            *out_reg = fpr_s;
            return 0;
        }
        if (op->type->kind == LR_TYPE_DOUBLE) {
            if (!feat->ext_d)
                return -1;
            uint64_t bits = 0;
            memcpy(&bits, &op->imm_f64, sizeof(bits));
            if (rv_emit_li64(ec, gpr_s1, gpr_s2, (int64_t)bits) != 0)
                return -1;
            if (rv_emit_fmv_d_x(ec, fpr_s, gpr_s1) != 0)
                return -1;
            *out_reg = fpr_s;
            return 0;
        }
        return -1;
    }

    return -1;
}

/* ---- Streaming direct-emission ISel ------------------------------------ */

typedef struct rv_direct_ctx {
    rv_emit_ctx_t ec;
    rv_vreg_map_t *vmap;
    uint32_t vmap_n;
    size_t gpr_next;
    size_t fpr_next;
    lr_module_t *mod;
    lr_arena_t *arena;
    const rv_features_t *feat;
    uint32_t current_block_id;
    bool has_current_block;
    bool has_call;
    bool has_frame;
    bool params_saved;
    bool ret_emitted;
    size_t ret_gpr_next;
    size_t ret_fpr_next;
    bool ret_has_call;
    bool ret_has_frame;
    uint32_t next_vreg;
} rv_direct_ctx_t;

static int rv_direct_ensure_vmap(rv_direct_ctx_t *ctx, uint32_t vreg) {
    if (vreg < ctx->vmap_n)
        return 0;
    uint32_t new_n = ctx->vmap_n == 0 ? 64u : ctx->vmap_n;
    while (new_n <= vreg)
        new_n *= 2u;
    rv_vreg_map_t *nv = lr_arena_array(ctx->arena, rv_vreg_map_t, new_n);
    if (!nv)
        return -1;
    if (ctx->vmap_n > 0)
        memcpy(nv, ctx->vmap, sizeof(rv_vreg_map_t) * ctx->vmap_n);
    ctx->vmap = nv;
    ctx->vmap_n = new_n;
    return 0;
}

/* Callee-saved registers come first, so values survive calls as long as a
   function stays within them. FT0/FT1 stay free as operand scratch. */
static const uint8_t rv_gpr_tmp_pool[] = {
    RV_S1, RV_S2, RV_S3, RV_S4, RV_S5, RV_S6, RV_S7, RV_S8, RV_S9, RV_S10, RV_S11,
    RV_T3, RV_T4, RV_T5, RV_T6,
};
static const uint8_t rv_fpr_tmp_pool[] = {
    RV_FS0, RV_FS1, RV_FS2, RV_FS3, RV_FS4, RV_FS5, RV_FS6, RV_FS7,
    RV_FS8, RV_FS9, RV_FS10, RV_FS11,
    RV_FT2, RV_FT3, RV_FT4, RV_FT5, RV_FT6, RV_FT7,
    RV_FT8, RV_FT9, RV_FT10, RV_FT11,
};
#define RV_GPR_SAVED 11u
#define RV_FPR_SAVED 12u

/* Frame: ra at 0, s0 at 8, the saved GPR pool from 16, the saved FPR pool
   from 104. compile_begin reserves the prologue, compile_end fills it. */
#define RV_FRAME_SIZE 208
#define RV_FRAME_GPR_OFF 16
#define RV_FRAME_FPR_OFF 104
#define RV_PROLOGUE_WORDS (4u + RV_GPR_SAVED + RV_FPR_SAVED)

static int rv_compile_begin_common(void **compile_ctx,
                                   const lr_compile_func_meta_t *func_meta,
                                   lr_module_t *mod,
                                   uint8_t *buf, size_t buflen,
                                   lr_arena_t *arena,
                                   const rv_features_t *feat) {
    rv_direct_ctx_t *ctx = NULL;
    if (!compile_ctx || !func_meta || !mod || !arena || !feat)
        return -1;

    ctx = lr_arena_new(arena, rv_direct_ctx_t);
    if (!ctx)
        return -1;
    memset(ctx, 0, sizeof(*ctx));
    ctx->ec.buf = buf;
    ctx->ec.buflen = buflen;
    ctx->ec.pos = 0;
    ctx->mod = mod;
    ctx->arena = arena;
    ctx->feat = feat;
    ctx->next_vreg = func_meta->next_vreg;

    uint32_t initial_vmap = ctx->next_vreg > 64 ? ctx->next_vreg : 64;
    ctx->vmap = lr_arena_array(arena, rv_vreg_map_t, initial_vmap);
    if (!ctx->vmap)
        return -1;
    ctx->vmap_n = initial_vmap;

    for (uint32_t i = 0; i < RV_PROLOGUE_WORDS; i++)
        if (rv_emit_addi(&ctx->ec, RV_X0, RV_X0, 0) != 0)
            return -1;

    uint32_t *param_vregs = NULL;
    uint32_t num_params = func_meta->num_params;

    if (func_meta->func && func_meta->func->param_vregs) {
        param_vregs = func_meta->func->param_vregs;
    } else if (num_params > 0) {
        param_vregs = lr_arena_array(arena, uint32_t, num_params);
        if (!param_vregs) return -1;
        for (uint32_t i = 0; i < num_params; i++) {
            param_vregs[i] = i + 1u;
            if (ctx->next_vreg <= i + 1u)
                ctx->next_vreg = i + 2u;
        }
    }

    uint8_t next_iarg = RV_A0;
    uint8_t next_farg = RV_FA0;
    for (uint32_t i = 0; i < num_params; i++) {
        uint32_t v = param_vregs[i];
        lr_type_t *pt = func_meta->param_types ? func_meta->param_types[i] : NULL;
        if (rv_direct_ensure_vmap(ctx, v) != 0)
            return -1;
        if (rv_type_is_fp(pt)) {
            if ((pt->kind == LR_TYPE_DOUBLE && !feat->ext_d) ||
                (pt->kind == LR_TYPE_FLOAT && !feat->ext_f) ||
                next_farg > RV_FA7)
                return -1;
            ctx->vmap[v].in_use = 1;
            ctx->vmap[v].cls = RV_REGCLS_FPR;
            ctx->vmap[v].reg = next_farg++;
        } else {
            if (!rv_type_is_intlike(pt) || next_iarg > RV_A7)
                return -1;
            ctx->vmap[v].in_use = 1;
            ctx->vmap[v].cls = RV_REGCLS_GPR;
            ctx->vmap[v].reg = next_iarg++;
        }
    }

    *compile_ctx = ctx;
    return 0;
}

static size_t rv_saved_gprs(const rv_direct_ctx_t *ctx) {
    return ctx->gpr_next < RV_GPR_SAVED ? ctx->gpr_next : RV_GPR_SAVED;
}

static size_t rv_saved_fprs(const rv_direct_ctx_t *ctx) {
    return ctx->fpr_next < RV_FPR_SAVED ? ctx->fpr_next : RV_FPR_SAVED;
}

static bool rv_needs_frame(const rv_direct_ctx_t *ctx) {
    return ctx->has_call || ctx->has_frame || ctx->gpr_next > 0 || ctx->fpr_next > 0;
}

/* Saves of ra, s0 (frame pointer for allocas) and the used callee-saved pool
   registers; returns the number of words written to out. */
static uint32_t rv_build_prologue(const rv_direct_ctx_t *ctx, uint32_t *out) {
    uint32_t n = 0;
    if (!rv_needs_frame(ctx))
        return 0;
    out[n++] = rv_enc_i(-RV_FRAME_SIZE, RV_SP, RV_FUNCT3_ADD_SUB, RV_SP, RV_OPCODE_OPIMM);
    if (ctx->has_call)
        out[n++] = rv_enc_s(0, RV_RA, RV_SP, RV_FUNCT3_D, RV_OPCODE_STORE);
    if (ctx->has_frame)
        out[n++] = rv_enc_s(8, RV_S0, RV_SP, RV_FUNCT3_D, RV_OPCODE_STORE);
    for (size_t i = 0; i < rv_saved_gprs(ctx); i++)
        out[n++] = rv_enc_s(RV_FRAME_GPR_OFF + 8 * (int32_t)i, rv_gpr_tmp_pool[i],
                            RV_SP, RV_FUNCT3_D, RV_OPCODE_STORE);
    for (size_t i = 0; i < rv_saved_fprs(ctx); i++)
        out[n++] = rv_enc_s(RV_FRAME_FPR_OFF + 8 * (int32_t)i, rv_fpr_tmp_pool[i],
                            RV_SP, RV_FUNCT3_D, RV_OPCODE_STOREFP);
    if (ctx->has_frame)
        out[n++] = rv_enc_i(0, RV_SP, RV_FUNCT3_ADD_SUB, RV_S0, RV_OPCODE_OPIMM);
    return n;
}

static int rv_emit_epilogue(rv_direct_ctx_t *ctx) {
    rv_emit_ctx_t *ec = &ctx->ec;
    ctx->ret_emitted = true;
    ctx->ret_gpr_next = ctx->gpr_next;
    ctx->ret_fpr_next = ctx->fpr_next;
    ctx->ret_has_call = ctx->has_call;
    ctx->ret_has_frame = ctx->has_frame;
    if (!rv_needs_frame(ctx))
        return 0;
    if (ctx->has_frame && rv_emit_mv(ec, RV_SP, RV_S0) != 0)
        return -1;
    for (size_t i = 0; i < rv_saved_gprs(ctx); i++)
        if (rv_emit32(ec, rv_enc_i(RV_FRAME_GPR_OFF + 8 * (int32_t)i, RV_SP, RV_FUNCT3_D,
                                   rv_gpr_tmp_pool[i], RV_OPCODE_LOAD)) != 0)
            return -1;
    for (size_t i = 0; i < rv_saved_fprs(ctx); i++)
        if (rv_emit32(ec, rv_enc_i(RV_FRAME_FPR_OFF + 8 * (int32_t)i, RV_SP, RV_FUNCT3_D,
                                   rv_fpr_tmp_pool[i], RV_OPCODE_LOADFP)) != 0)
            return -1;
    if (ctx->has_call &&
        rv_emit32(ec, rv_enc_i(0, RV_SP, RV_FUNCT3_D, RV_RA, RV_OPCODE_LOAD)) != 0)
        return -1;
    if (ctx->has_frame &&
        rv_emit32(ec, rv_enc_i(8, RV_SP, RV_FUNCT3_D, RV_S0, RV_OPCODE_LOAD)) != 0)
        return -1;
    return rv_emit_addi(ec, RV_SP, RV_SP, RV_FRAME_SIZE);
}

/* A call clobbers the argument registers, so parameters still living there
   move to the pool first. */
static int rv_save_params(rv_direct_ctx_t *ctx) {
    if (ctx->params_saved)
        return 0;
    for (uint32_t v = 0; v < ctx->vmap_n; v++) {
        rv_vreg_map_t *m = &ctx->vmap[v];
        if (!m->in_use)
            continue;
        if (m->cls == RV_REGCLS_GPR && m->reg >= RV_A0 && m->reg <= RV_A7) {
            if (ctx->gpr_next >= sizeof(rv_gpr_tmp_pool))
                return -1;
            uint8_t rd = rv_gpr_tmp_pool[ctx->gpr_next++];
            if (rv_emit_mv(&ctx->ec, rd, m->reg) != 0)
                return -1;
            m->reg = rd;
        } else if (m->cls == RV_REGCLS_FPR && m->reg >= RV_FA0 && m->reg <= RV_FA7) {
            if (ctx->fpr_next >= sizeof(rv_fpr_tmp_pool))
                return -1;
            uint8_t rd = rv_fpr_tmp_pool[ctx->fpr_next++];
            if (rv_emit_fp_move(&ctx->ec, rd, m->reg, true) != 0)
                return -1;
            m->reg = rd;
        }
    }
    ctx->params_saved = true;
    return 0;
}

static int rv_emit_alloca(rv_direct_ctx_t *ctx,
                          const lr_compile_inst_desc_t *desc,
                          const lr_operand_t *ops, uint32_t nops) {
    rv_emit_ctx_t *ec = &ctx->ec;
    size_t elem_sz = lr_type_size(desc->type);
    size_t align = desc->align ? (size_t)desc->align : lr_type_align(desc->type);
    if (elem_sz < 1)
        elem_sz = 1;
    if (align > 2048 || ctx->gpr_next >= sizeof(rv_gpr_tmp_pool))
        return -1;
    ctx->has_frame = true;

    if (nops == 0 || ops[0].kind == LR_VAL_IMM_I64) {
        int64_t count = nops > 0 ? ops[0].imm_i64 : 1;
        if (count < 1)
            count = 1;
        if ((uint64_t)count > (uint64_t)INT32_MAX / elem_sz)
            return -1;
        int64_t size = ((int64_t)elem_sz * count + 15) & ~(int64_t)15;
        if (size <= 2048) {
            if (rv_emit_addi(ec, RV_SP, RV_SP, (int32_t)-size) != 0)
                return -1;
        } else if (rv_emit_li32(ec, RV_T1, (int32_t)size) != 0 ||
                   rv_emit32(ec, rv_enc_r(RV_FUNCT7_SUB, RV_T1, RV_SP,
                                          RV_FUNCT3_ADD_SUB, RV_SP, RV_OPCODE_OP)) != 0) {
            return -1;
        }
    } else {
        uint8_t cnt = 0;
        unsigned bits = ops[0].type ? (unsigned)lr_type_size(ops[0].type) * 8u : 64u;
        if (!rv_type_is_intlike(ops[0].type) ||
            rv_operand_gpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, &cnt) != 0)
            return -1;
        /* The count is unsigned and may carry stale bits above its width. */
        if (bits < 64) {
            if (rv_emit_shift_imm(ec, RV_T1, cnt, RV_FUNCT3_SLL, (uint8_t)(64u - bits)) != 0 ||
                rv_emit_shift_imm(ec, RV_T1, RV_T1, RV_FUNCT3_SRL_SRA, (uint8_t)(64u - bits)) != 0)
                return -1;
            cnt = RV_T1;
        }
        if (elem_sz != 1) {
            if (!ctx->feat->ext_m ||
                rv_emit_li64(ec, RV_T2, RV_T0, (int64_t)elem_sz) != 0 ||
                rv_emit32(ec, rv_enc_r(RV_FUNCT7_MULDIV, RV_T2, cnt,
                                       RV_FUNCT3_ADD_SUB, RV_T1, RV_OPCODE_OP)) != 0)
                return -1;
            cnt = RV_T1;
        }
        if (rv_emit_addi(ec, RV_T1, cnt, 15) != 0 ||
            rv_emit_andi(ec, RV_T1, RV_T1, -16) != 0 ||
            rv_emit32(ec, rv_enc_r(RV_FUNCT7_SUB, RV_T1, RV_SP,
                                   RV_FUNCT3_ADD_SUB, RV_SP, RV_OPCODE_OP)) != 0)
            return -1;
    }
    if (align > 16 && rv_emit_andi(ec, RV_SP, RV_SP, -(int32_t)align) != 0)
        return -1;

    uint8_t rd = rv_gpr_tmp_pool[ctx->gpr_next++];
    if (rv_emit_mv(ec, rd, RV_SP) != 0)
        return -1;
    ctx->vmap[desc->dest].in_use = 1;
    ctx->vmap[desc->dest].cls = RV_REGCLS_GPR;
    ctx->vmap[desc->dest].reg = rd;
    return 0;
}

/* rd = false value, then the true value replaces it unless the condition's
   low bit is clear. */
static int rv_emit_select(rv_direct_ctx_t *ctx,
                          const lr_compile_inst_desc_t *desc,
                          const lr_operand_t *ops, uint32_t nops) {
    rv_emit_ctx_t *ec = &ctx->ec;
    const rv_features_t *feat = ctx->feat;
    uint8_t cond = 0, src = 0, rd = 0;
    if (nops != 3)
        return -1;
    if (rv_operand_gpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                       RV_T0, RV_T1, &cond) != 0 ||
        rv_emit_andi(ec, RV_T0, cond, 1) != 0)
        return -1;

    if (rv_type_is_fp(desc->type)) {
        bool is_double = desc->type->kind == LR_TYPE_DOUBLE;
        if ((is_double && !feat->ext_d) || ctx->fpr_next >= sizeof(rv_fpr_tmp_pool))
            return -1;
        rd = rv_fpr_tmp_pool[ctx->fpr_next++];
        if (rv_operand_fpr(ec, &ops[2], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, RV_FT0, feat, &src) != 0 ||
            rv_emit_fp_move(ec, rd, src, is_double) != 0 ||
            rv_operand_fpr(ec, &ops[1], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, RV_FT1, feat, &src) != 0 ||
            rv_emit_beqz_skip1(ec, RV_T0) != 0 ||
            rv_emit_fp_move(ec, rd, src, is_double) != 0)
            return -1;
        ctx->vmap[desc->dest].cls = RV_REGCLS_FPR;
    } else {
        if (!rv_type_is_intlike(desc->type) || ctx->gpr_next >= sizeof(rv_gpr_tmp_pool))
            return -1;
        rd = rv_gpr_tmp_pool[ctx->gpr_next++];
        if (rv_operand_gpr(ec, &ops[2], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, &src) != 0 ||
            rv_emit_mv(ec, rd, src) != 0 ||
            rv_operand_gpr(ec, &ops[1], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, &src) != 0 ||
            rv_emit_beqz_skip1(ec, RV_T0) != 0 ||
            rv_emit_mv(ec, rd, src) != 0)
            return -1;
        ctx->vmap[desc->dest].cls = RV_REGCLS_GPR;
    }
    ctx->vmap[desc->dest].in_use = 1;
    ctx->vmap[desc->dest].reg = rd;
    return 0;
}

static int rv_compile_emit(void *compile_ctx,
                           const lr_compile_inst_desc_t *desc) {
    rv_direct_ctx_t *ctx = (rv_direct_ctx_t *)compile_ctx;
    lr_operand_t ops[16];

    if (!ctx || !desc || !ctx->has_current_block)
        return -1;
    if (desc->num_operands > 0 && !desc->operands)
        return -1;

    lr_target_note_vregs(&ctx->next_vreg, desc);

    uint32_t nops = desc->num_operands;
    for (uint32_t i = 0; i < nops && i < 16; i++)
        ops[i] = lr_operand_from_desc(&desc->operands[i]);

    rv_emit_ctx_t *ec = &ctx->ec;
    const rv_features_t *feat = ctx->feat;

    if (rv_direct_ensure_vmap(ctx, desc->dest) != 0)
        return -1;

    switch (desc->op) {
    case LR_OP_BR:
    case LR_OP_CONDBR:
    case LR_OP_EXTRACTVALUE:
    case LR_OP_FCMP:
    case LR_OP_FPTOUI:
    case LR_OP_FREM:
    case LR_OP_GEP:
    case LR_OP_ICMP:
    case LR_OP_INSERTVALUE:
    case LR_OP_INTTOPTR:
    case LR_OP_LOAD:
    case LR_OP_PTRTOINT:
    case LR_OP_STORE:
    case LR_OP_UITOFP:
    case LR_OP_UNREACHABLE:
        return RV_ERR_UNSUPPORTED_OP;
    case LR_OP_ALLOCA:
        return rv_emit_alloca(ctx, desc, ops, nops);
    case LR_OP_SELECT:
        return rv_emit_select(ctx, desc, ops, nops);
    case LR_OP_CALL: {
        if (nops < 1 || ops[0].kind != LR_VAL_GLOBAL || !ctx->mod)
            return -1;

        const char *callee_name = lr_module_symbol_name(
            ctx->mod, ops[0].global_id);
        if (!callee_name)
            return -1;

        lr_objfile_ctx_t *oc = (lr_objfile_ctx_t *)ctx->mod->obj_ctx;
        if (!oc)
            return -1;

        ctx->has_call = true;
        if (rv_save_params(ctx) != 0)
            return -1;

        /* Move arguments into ABI registers */
        uint32_t nargs = nops - 1;
        uint8_t next_iarg = RV_A0;
        uint8_t next_farg = RV_FA0;
        for (uint32_t i = 0; i < nargs; i++) {
            const lr_type_t *at = ops[i + 1].type;
            if (rv_type_is_fp(at)) {
                if (next_farg > RV_FA7)
                    return -1;
                uint8_t src = 0;
                if (rv_operand_fpr(ec, &ops[i + 1], ctx->vmap,
                                   ctx->vmap_n, RV_T1, RV_T2,
                                   RV_FT0, feat, &src) != 0)
                    return -1;
                bool is_double = at->kind == LR_TYPE_DOUBLE;
                if (src != next_farg &&
                    rv_emit_fp_move(ec, next_farg, src, is_double) != 0)
                    return -1;
                next_farg++;
            } else {
                if (next_iarg > RV_A7)
                    return -1;
                uint8_t src = 0;
                if (rv_operand_gpr(ec, &ops[i + 1], ctx->vmap,
                                   ctx->vmap_n, RV_T1, RV_T0,
                                   &src) != 0)
                    return -1;
                if (src != next_iarg &&
                    rv_emit_mv(ec, next_iarg, src) != 0)
                    return -1;
                next_iarg++;
            }
        }

        /* Emit JAL ra, 0 (placeholder) and record relocation */
        uint32_t sym_idx = lr_obj_ensure_symbol(oc, callee_name,
                                                false, 0, 0);
        if (sym_idx == UINT32_MAX)
            return -1;
        uint32_t jal_off = (uint32_t)ec->pos;
        if (rv_emit32(ec, rv_enc_j(RV_RA, RV_OPCODE_JAL)) != 0)
            return -1;
        lr_obj_add_reloc(oc, jal_off, sym_idx, LR_RELOC_RISCV64_JAL);

        /* The result moves to the pool, where the next call cannot clobber it. */
        if (desc->type && desc->type->kind != LR_TYPE_VOID) {
            if (rv_direct_ensure_vmap(ctx, desc->dest) != 0)
                return -1;
            if (rv_type_is_fp(desc->type)) {
                if (ctx->fpr_next >= sizeof(rv_fpr_tmp_pool))
                    return -1;
                uint8_t rd = rv_fpr_tmp_pool[ctx->fpr_next++];
                if (rv_emit_fp_move(ec, rd, RV_FA0,
                                    desc->type->kind == LR_TYPE_DOUBLE) != 0)
                    return -1;
                ctx->vmap[desc->dest].in_use = 1;
                ctx->vmap[desc->dest].cls = RV_REGCLS_FPR;
                ctx->vmap[desc->dest].reg = rd;
            } else {
                if (ctx->gpr_next >= sizeof(rv_gpr_tmp_pool))
                    return -1;
                uint8_t rd = rv_gpr_tmp_pool[ctx->gpr_next++];
                if (rv_emit_mv(ec, rd, RV_A0) != 0)
                    return -1;
                ctx->vmap[desc->dest].in_use = 1;
                ctx->vmap[desc->dest].cls = RV_REGCLS_GPR;
                ctx->vmap[desc->dest].reg = rd;
            }
        }
        /* Caller-saved pool registers do not survive calls. */
        if (ctx->gpr_next > RV_GPR_SAVED || ctx->fpr_next > RV_FPR_SAVED)
            return -1;
        break;
    }
    case LR_OP_ADD: case LR_OP_SUB: case LR_OP_MUL:
    case LR_OP_SDIV: case LR_OP_SREM:
    case LR_OP_UDIV: case LR_OP_UREM:
    case LR_OP_AND: case LR_OP_OR: case LR_OP_XOR:
    case LR_OP_SHL: case LR_OP_LSHR: case LR_OP_ASHR: {
        if (!rv_type_is_intlike(desc->type) || nops != 2)
            return -1;
        if ((desc->op == LR_OP_MUL || desc->op == LR_OP_SDIV ||
             desc->op == LR_OP_SREM || desc->op == LR_OP_UDIV ||
             desc->op == LR_OP_UREM) && !feat->ext_m)
            return -1;
        if (ctx->gpr_next >= sizeof(rv_gpr_tmp_pool))
            return -1;

        uint8_t rd = rv_gpr_tmp_pool[ctx->gpr_next++];
        uint8_t rs1 = 0, rs2 = 0;
        if (rv_operand_gpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T0, &rs1) != 0 ||
            rv_operand_gpr(ec, &ops[1], ctx->vmap, ctx->vmap_n,
                           RV_T2, RV_T0, &rs2) != 0)
            return -1;

        uint32_t enc = 0;
        switch (desc->op) {
        case LR_OP_ADD: enc = rv_enc_r(RV_FUNCT7_ADD, rs2, rs1, RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OP); break;
        case LR_OP_SUB: enc = rv_enc_r(RV_FUNCT7_SUB, rs2, rs1, RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OP); break;
        case LR_OP_MUL: enc = rv_enc_r(RV_FUNCT7_MULDIV, rs2, rs1, RV_FUNCT3_ADD_SUB, rd, RV_OPCODE_OP); break;
        case LR_OP_SDIV: enc = rv_enc_r(RV_FUNCT7_MULDIV, rs2, rs1, RV_FUNCT3_DIV, rd, RV_OPCODE_OP); break;
        case LR_OP_SREM: enc = rv_enc_r(RV_FUNCT7_MULDIV, rs2, rs1, RV_FUNCT3_REM, rd, RV_OPCODE_OP); break;
        case LR_OP_UDIV: enc = rv_enc_r(RV_FUNCT7_MULDIV, rs2, rs1, RV_FUNCT3_DIVU, rd, RV_OPCODE_OP); break;
        case LR_OP_UREM: enc = rv_enc_r(RV_FUNCT7_MULDIV, rs2, rs1, RV_FUNCT3_REMU, rd, RV_OPCODE_OP); break;
        case LR_OP_AND: enc = rv_enc_r(RV_FUNCT7_ADD, rs2, rs1, RV_FUNCT3_AND, rd, RV_OPCODE_OP); break;
        case LR_OP_OR: enc = rv_enc_r(RV_FUNCT7_ADD, rs2, rs1, RV_FUNCT3_OR, rd, RV_OPCODE_OP); break;
        case LR_OP_XOR: enc = rv_enc_r(RV_FUNCT7_ADD, rs2, rs1, RV_FUNCT3_XOR, rd, RV_OPCODE_OP); break;
        case LR_OP_SHL: enc = rv_enc_r(RV_FUNCT7_ADD, rs2, rs1, RV_FUNCT3_SLL, rd, RV_OPCODE_OP); break;
        case LR_OP_LSHR: enc = rv_enc_r(RV_FUNCT7_SRL, rs2, rs1, RV_FUNCT3_SRL_SRA, rd, RV_OPCODE_OP); break;
        case LR_OP_ASHR: enc = rv_enc_r(RV_FUNCT7_SRA, rs2, rs1, RV_FUNCT3_SRL_SRA, rd, RV_OPCODE_OP); break;
        default: return -1;
        }
        if (rv_emit32(ec, enc) != 0)
            return -1;
        ctx->vmap[desc->dest].in_use = 1;
        ctx->vmap[desc->dest].cls = RV_REGCLS_GPR;
        ctx->vmap[desc->dest].reg = rd;
        break;
    }
    case LR_OP_FADD: case LR_OP_FSUB:
    case LR_OP_FMUL: case LR_OP_FDIV:
    case LR_OP_FNEG: {
        bool is_double = desc->type && desc->type->kind == LR_TYPE_DOUBLE;
        bool is_float = desc->type && desc->type->kind == LR_TYPE_FLOAT;
        if ((!is_float && !is_double) ||
            (is_double && !feat->ext_d) || (is_float && !feat->ext_f))
            return -1;
        if (ctx->fpr_next >= sizeof(rv_fpr_tmp_pool))
            return -1;

        uint8_t rd = rv_fpr_tmp_pool[ctx->fpr_next++];
        uint8_t rs1 = 0, rs2 = 0;
        uint8_t funct7 = 0, rm = 0;

        if (desc->op == LR_OP_FNEG) {
            if (nops != 1 ||
                rv_operand_fpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                               RV_T1, RV_T2, RV_FT0, feat, &rs1) != 0)
                return -1;
            funct7 = is_double ? 0x11u : 0x10u;
            rm = 0x1u;
            rs2 = rs1;
        } else {
            if (nops != 2 ||
                rv_operand_fpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                               RV_T1, RV_T2, RV_FT0, feat, &rs1) != 0 ||
                rv_operand_fpr(ec, &ops[1], ctx->vmap, ctx->vmap_n,
                               RV_T1, RV_T2, RV_FT1, feat, &rs2) != 0)
                return -1;
            uint8_t funct7_base = 0;
            switch (desc->op) {
            case LR_OP_FADD: funct7_base = 0x00u; break;
            case LR_OP_FSUB: funct7_base = 0x04u; break;
            case LR_OP_FMUL: funct7_base = 0x08u; break;
            case LR_OP_FDIV: funct7_base = 0x0Cu; break;
            default: return -1;
            }
            funct7 = funct7_base + (is_double ? 1u : 0u);
            rm = 0u;
        }

        if (rv_emit32(ec, rv_enc_r(funct7, rs2, rs1, rm, rd, RV_OPCODE_OPFP)) != 0)
            return -1;
        ctx->vmap[desc->dest].in_use = 1;
        ctx->vmap[desc->dest].cls = RV_REGCLS_FPR;
        ctx->vmap[desc->dest].reg = rd;
        break;
    }
    case LR_OP_SITOFP: {
        bool is_double = desc->type && desc->type->kind == LR_TYPE_DOUBLE;
        bool is_float = desc->type && desc->type->kind == LR_TYPE_FLOAT;
        if ((!is_float && !is_double) || nops != 1 ||
            (is_double && !feat->ext_d) || (is_float && !feat->ext_f) ||
            ctx->fpr_next >= sizeof(rv_fpr_tmp_pool))
            return -1;
        uint8_t rs1 = 0;
        if (rv_operand_gpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, &rs1) != 0)
            return -1;
        uint8_t rd = rv_fpr_tmp_pool[ctx->fpr_next++];
        uint8_t f7 = is_double ? 0x69u : 0x68u;
        if (rv_emit32(ec, rv_enc_r(f7, 0x2u, rs1, 0x0u, rd, RV_OPCODE_OPFP)) != 0)
            return -1;
        ctx->vmap[desc->dest].in_use = 1;
        ctx->vmap[desc->dest].cls = RV_REGCLS_FPR;
        ctx->vmap[desc->dest].reg = rd;
        break;
    }
    case LR_OP_FPTOSI: {
        if (!rv_type_is_intlike(desc->type) || nops != 1 ||
            ctx->gpr_next >= sizeof(rv_gpr_tmp_pool))
            return -1;
        bool src_double = ops[0].type && ops[0].type->kind == LR_TYPE_DOUBLE;
        bool src_float = ops[0].type && ops[0].type->kind == LR_TYPE_FLOAT;
        if ((!src_float && !src_double) ||
            (src_double && !feat->ext_d) || (src_float && !feat->ext_f))
            return -1;
        uint8_t frs = 0;
        if (rv_operand_fpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, RV_FT0, feat, &frs) != 0)
            return -1;
        uint8_t rd = rv_gpr_tmp_pool[ctx->gpr_next++];
        uint8_t f7 = src_double ? 0x61u : 0x60u;
        if (rv_emit32(ec, rv_enc_r(f7, 0x2u, frs, 0x1u, rd, RV_OPCODE_OPFP)) != 0)
            return -1;
        ctx->vmap[desc->dest].in_use = 1;
        ctx->vmap[desc->dest].cls = RV_REGCLS_GPR;
        ctx->vmap[desc->dest].reg = rd;
        break;
    }
    case LR_OP_FPEXT:
    case LR_OP_FPTRUNC: {
        bool to_double = desc->op == LR_OP_FPEXT;
        if (nops != 1 || ctx->fpr_next >= sizeof(rv_fpr_tmp_pool) || !feat->ext_d)
            return -1;
        if (!ops[0].type || !desc->type)
            return -1;
        if (to_double && !(ops[0].type->kind == LR_TYPE_FLOAT &&
                           desc->type->kind == LR_TYPE_DOUBLE))
            return -1;
        if (!to_double && !(ops[0].type->kind == LR_TYPE_DOUBLE &&
                            desc->type->kind == LR_TYPE_FLOAT))
            return -1;
        uint8_t frs = 0;
        if (rv_operand_fpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                           RV_T1, RV_T2, RV_FT0, feat, &frs) != 0)
            return -1;
        uint8_t rd = rv_fpr_tmp_pool[ctx->fpr_next++];
        uint8_t f7 = to_double ? 0x21u : 0x20u;
        uint8_t rs2_val = to_double ? 0u : 1u;
        if (rv_emit32(ec, rv_enc_r(f7, rs2_val, frs, 0x0u, rd, RV_OPCODE_OPFP)) != 0)
            return -1;
        ctx->vmap[desc->dest].in_use = 1;
        ctx->vmap[desc->dest].cls = RV_REGCLS_FPR;
        ctx->vmap[desc->dest].reg = rd;
        break;
    }
    case LR_OP_TRUNC: case LR_OP_ZEXT:
    case LR_OP_SEXT: case LR_OP_BITCAST: {
        if (nops != 1)
            return -1;
        if (rv_type_is_intlike(desc->type) && rv_type_is_intlike(ops[0].type)) {
            uint8_t rs = 0;
            if (rv_operand_gpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                               RV_T1, RV_T2, &rs) != 0)
                return -1;
            if (ctx->gpr_next >= sizeof(rv_gpr_tmp_pool))
                return -1;
            uint8_t rd = rv_gpr_tmp_pool[ctx->gpr_next++];
            if (rv_emit_mv(ec, rd, rs) != 0)
                return -1;
            ctx->vmap[desc->dest].in_use = 1;
            ctx->vmap[desc->dest].cls = RV_REGCLS_GPR;
            ctx->vmap[desc->dest].reg = rd;
            break;
        }
        return -1;
    }
    case LR_OP_RET: {
        if (nops != 1)
            return -1;
        if (rv_type_is_fp(ops[0].type)) {
            uint8_t src = 0;
            if (rv_operand_fpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                               RV_T1, RV_T2, RV_FT0, feat, &src) != 0)
                return -1;
            bool is_double = ops[0].type->kind == LR_TYPE_DOUBLE;
            if (src != RV_FA0 &&
                rv_emit_fp_move(ec, RV_FA0, src, is_double) != 0)
                return -1;
        } else {
            uint8_t src = 0;
            if (rv_operand_gpr(ec, &ops[0], ctx->vmap, ctx->vmap_n,
                               RV_T1, RV_T2, &src) != 0)
                return -1;
            if (src != RV_A0 && rv_emit_mv(ec, RV_A0, src) != 0)
                return -1;
        }
        if (rv_emit_epilogue(ctx) != 0)
            return -1;
        if (rv_emit32(ec, rv_enc_i(0, RV_RA, 0, RV_X0, RV_OPCODE_JALR)) != 0)
            return -1;
        break;
    }
    case LR_OP_RET_VOID:
        if (rv_emit_epilogue(ctx) != 0)
            return -1;
        if (rv_emit32(ec, rv_enc_i(0, RV_RA, 0, RV_X0, RV_OPCODE_JALR)) != 0)
            return -1;
        break;
    case LR_OP_PHI:
        break;
    default:
        return -1;
    }
    return 0;
}

static int rv_compile_set_block(void *compile_ctx, uint32_t block_id) {
    rv_direct_ctx_t *ctx = (rv_direct_ctx_t *)compile_ctx;
    if (!ctx)
        return -1;
    ctx->current_block_id = block_id;
    ctx->has_current_block = true;
    return 0;
}

static int rv_compile_end(void *compile_ctx, size_t *out_len) {
    rv_direct_ctx_t *ctx = (rv_direct_ctx_t *)compile_ctx;
    if (!ctx || !out_len)
        return -1;
    *out_len = ctx->ec.pos;
    if (ctx->ec.pos > ctx->ec.buflen)
        return -1;
    /* Returns restore what was in use when they were emitted. */
    if (ctx->ret_emitted &&
        (ctx->ret_gpr_next != ctx->gpr_next || ctx->ret_fpr_next != ctx->fpr_next ||
         ctx->ret_has_call != ctx->has_call || ctx->ret_has_frame != ctx->has_frame))
        return -1;

    uint32_t words[RV_PROLOGUE_WORDS];
    uint32_t n = rv_build_prologue(ctx, words);
    uint32_t skip = RV_PROLOGUE_WORDS - n;
    rv_emit_ctx_t pe = ctx->ec;
    pe.pos = (size_t)skip * 4u;
    for (uint32_t i = 0; i < n; i++)
        if (rv_emit32(&pe, words[i]) != 0)
            return -1;
    if (skip > 1) {
        /* jal x0, skip*4 over the unused part of the reserved prologue */
        uint32_t off = skip * 4u;
        pe.pos = 0;
        if (rv_emit32(&pe, ((off & 0x7FEu) << 20) | (((off >> 11) & 1u) << 20) |
                               (off & 0xFF000u) | RV_OPCODE_JAL) != 0)
            return -1;
    }
    return 0;
}

static int rv_compile_add_phi_copy(void *compile_ctx,
                                   uint32_t pred_block_id,
                                   uint32_t succ_block_id,
                                   uint32_t dest_vreg,
                                   const lr_operand_desc_t *src_op) {
    (void)compile_ctx;
    (void)pred_block_id;
    (void)succ_block_id;
    (void)dest_vreg;
    (void)src_op;
    return -1;
}

static const rv_features_t rv_feat_gc = {
    .name = "rv64gc",
    .ext_m = true,
    .ext_f = true,
    .ext_d = true,
};
static const rv_features_t rv_feat_im = {
    .name = "rv64im",
    .ext_m = true,
    .ext_f = false,
    .ext_d = false,
};

static int rv_compile_begin_rv64gc(void **compile_ctx,
                                   const lr_compile_func_meta_t *func_meta,
                                   lr_module_t *mod,
                                   uint8_t *buf, size_t buflen,
                                   lr_arena_t *arena) {
    return rv_compile_begin_common(compile_ctx, func_meta, mod, buf, buflen,
                                   arena, &rv_feat_gc);
}

static int rv_compile_begin_rv64im(void **compile_ctx,
                                   const lr_compile_func_meta_t *func_meta,
                                   lr_module_t *mod,
                                   uint8_t *buf, size_t buflen,
                                   lr_arena_t *arena) {
    return rv_compile_begin_common(compile_ctx, func_meta, mod, buf, buflen,
                                   arena, &rv_feat_im);
}

static const lr_target_t target_riscv64gc = {
    .name = "riscv64gc",
    .ptr_size = 8,
    .compile_begin = rv_compile_begin_rv64gc,
    .compile_emit = rv_compile_emit,
    .compile_set_block = rv_compile_set_block,
    .compile_end = rv_compile_end,
    .compile_add_phi_copy = rv_compile_add_phi_copy,
};

static const lr_target_t target_riscv64im = {
    .name = "riscv64im",
    .ptr_size = 8,
    .compile_begin = rv_compile_begin_rv64im,
    .compile_emit = rv_compile_emit,
    .compile_set_block = rv_compile_set_block,
    .compile_end = rv_compile_end,
    .compile_add_phi_copy = rv_compile_add_phi_copy,
};

const lr_target_t *lr_target_riscv64(void) {
    return &target_riscv64gc;
}

const lr_target_t *lr_target_riscv64gc(void) {
    return &target_riscv64gc;
}

const lr_target_t *lr_target_riscv64im(void) {
    return &target_riscv64im;
}

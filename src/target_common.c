#include "target_common.h"
#include <string.h>

bool lr_target_is_fp_abi_type(const lr_type_t *type) {
    return type &&
           (type->kind == LR_TYPE_FLOAT || type->kind == LR_TYPE_DOUBLE);
}

uint8_t lr_target_fp_abi_size(const lr_type_t *type) {
    return (type && type->kind == LR_TYPE_FLOAT) ? 4 : 8;
}

bool lr_target_module_defines_symbol(lr_module_t *mod, const char *name) {
    for (lr_func_t *f = mod->first_func; f; f = f->next) {
        if (f->first_block && strcmp(f->name, name) == 0)
            return true;
    }
    for (lr_global_t *g = mod->first_global; g; g = g->next) {
        if (!g->is_external && g->name && strcmp(g->name, name) == 0)
            return true;
    }
    return false;
}

/* Several declarations may share a name, so prefer the definition whose
   signature matches the call. */
lr_func_t *lr_target_find_call_target(lr_module_t *mod, const lr_inst_t *call,
                                      const char *name) {
    lr_func_t *best = NULL;
    int best_score = -1;
    if (!mod || !name)
        return NULL;
    for (lr_func_t *f = mod->first_func; f; f = f->next) {
        int score = 0;
        if (!f->name || strcmp(f->name, name) != 0)
            continue;
        if (!lr_call_matches_func(call, f))
            continue;
        if (f->first_block)
            score += 4;
        if (f->uses_llvm_abi)
            score += 2;
        if (!f->is_decl)
            score += 1;
        if (!best || score > best_score) {
            best = f;
            best_score = score;
        }
    }
    return best;
}

int32_t lr_target_lookup_static_alloca_offset(const int32_t *offsets,
                                              uint32_t num_offsets,
                                              uint32_t vreg) {
    if (!offsets || vreg >= num_offsets) {
        return 0;
    }
    return offsets[vreg];
}

void lr_target_set_static_alloca_offset(lr_arena_t *arena,
                                        int32_t **offsets,
                                        uint32_t *num_offsets,
                                        uint32_t vreg,
                                        int32_t offset) {
    int32_t *table;
    uint32_t cap;

    if (!arena || !offsets || !num_offsets) {
        return;
    }

    table = *offsets;
    cap = *num_offsets;
    while (vreg >= cap) {
        uint32_t old = cap;
        uint32_t new_cap = old == 0 ? 64 : old * 2;
        int32_t *next = lr_arena_array_uninit(arena, int32_t, new_cap);
        if (old > 0) {
            memcpy(next, table, old * sizeof(int32_t));
        }
        for (uint32_t i = old; i < new_cap; i++) {
            next[i] = 0;
        }
        table = next;
        cap = new_cap;
    }

    table[vreg] = offset;
    *offsets = table;
    *num_offsets = cap;
}

uint8_t lr_target_cc_from_icmp(lr_icmp_pred_t pred) {
    switch (pred) {
    case LR_ICMP_EQ:  return LR_CC_EQ;
    case LR_ICMP_NE:  return LR_CC_NE;
    case LR_ICMP_SGT: return LR_CC_SGT;
    case LR_ICMP_SGE: return LR_CC_SGE;
    case LR_ICMP_SLT: return LR_CC_SLT;
    case LR_ICMP_SLE: return LR_CC_SLE;
    case LR_ICMP_UGT: return LR_CC_UGT;
    case LR_ICMP_UGE: return LR_CC_UGE;
    case LR_ICMP_ULT: return LR_CC_ULT;
    case LR_ICMP_ULE: return LR_CC_ULE;
    default:          return LR_CC_EQ;
    }
}

uint8_t lr_target_cc_from_fcmp(lr_fcmp_pred_t pred) {
    switch (pred) {
    case LR_FCMP_OEQ: return LR_CC_FP_OEQ;
    case LR_FCMP_ONE: return LR_CC_FP_ONE;
    case LR_FCMP_OGT: return LR_CC_FP_OGT;
    case LR_FCMP_OGE: return LR_CC_FP_OGE;
    case LR_FCMP_OLT: return LR_CC_FP_OLT;
    case LR_FCMP_OLE: return LR_CC_FP_OLE;
    case LR_FCMP_ORD: return LR_CC_FP_ORD;
    case LR_FCMP_UNO: return LR_CC_FP_UNO;
    case LR_FCMP_UEQ: return LR_CC_FP_UEQ;
    case LR_FCMP_UNE: return LR_CC_FP_UNE;
    case LR_FCMP_UGT: return LR_CC_FP_UGT;
    case LR_FCMP_UGE: return LR_CC_FP_UGE;
    case LR_FCMP_ULT: return LR_CC_FP_ULT;
    case LR_FCMP_ULE: return LR_CC_FP_ULE;
    default:          return LR_CC_FP_OEQ;
    }
}

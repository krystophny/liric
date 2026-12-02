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

int32_t lr_target_alloc_slot(lr_target_frame_t *f, uint32_t vreg, size_t size,
                             size_t align) {
    while (vreg >= f->num_stack_slots) {
        uint32_t old = f->num_stack_slots;
        uint32_t new_cap = old == 0 ? 64 : old * 2;
        int32_t *ns = lr_arena_array_uninit(f->arena, int32_t, new_cap);
        uint32_t *ss = lr_arena_array_uninit(f->arena, uint32_t, new_cap);
        if (old > 0) memcpy(ns, f->stack_slots, old * sizeof(int32_t));
        if (old > 0) memcpy(ss, f->stack_slot_sizes, old * sizeof(uint32_t));
        for (uint32_t i = old; i < new_cap; i++) {
            ns[i] = 0;
            ss[i] = 0;
        }
        f->stack_slots = ns;
        f->stack_slot_sizes = ss;
        f->num_stack_slots = new_cap;
    }

    /* A slot that is too small is replaced by a larger one; the old one
       becomes dead. */
    if (f->stack_slots[vreg] != 0 &&
        (uint32_t)size <= f->stack_slot_sizes[vreg])
        return f->stack_slots[vreg];

    if (size < 8) size = 8;
    if (align < 8) align = 8;
    f->stack_size = (uint32_t)lr_target_align_up(f->stack_size, align);
    f->stack_size += (uint32_t)size;
    int32_t offset = -(int32_t)f->stack_size;
    f->stack_slots[vreg] = offset;
    f->stack_slot_sizes[vreg] = (uint32_t)size;
    return offset;
}

size_t lr_target_vreg_slot_size(const lr_target_frame_t *f, uint32_t vreg) {
    if (!f || vreg >= f->num_stack_slots || f->stack_slot_sizes[vreg] == 0)
        return 8;
    return (size_t)f->stack_slot_sizes[vreg];
}

/* Aggregates wider than 8 bytes without a static alloca live behind a
   pointer held in an 8-byte slot. */
bool lr_target_vreg_uses_indirect_aggregate_storage(const lr_target_frame_t *f,
                                                    uint32_t vreg,
                                                    size_t logical_size) {
    if (!f || logical_size <= 8)
        return false;
    if (lr_target_lookup_static_alloca_offset(
            f->static_alloca_offsets, f->num_static_alloca_offsets, vreg) != 0)
        return false;
    return lr_target_vreg_slot_size(f, vreg) == 8;
}

void lr_target_attach_obj_symbol_meta_cache(lr_target_frame_t *f) {
    if (!f || !f->obj_ctx)
        return;
    f->sym_defined = f->obj_ctx->module_sym_defined;
    f->sym_funcs = f->obj_ctx->module_sym_funcs;
    f->sym_count = f->obj_ctx->module_sym_count;
}

int lr_target_ensure_fixup_cap(lr_target_frame_t *f) {
    if (f->num_fixups < f->fixup_cap)
        return 0;
    uint32_t new_cap = f->fixup_cap == 0 ? 16u : f->fixup_cap * 2u;
    lr_target_fixup_t *nf =
        lr_arena_array_uninit(f->arena, lr_target_fixup_t, new_cap);
    if (!nf)
        return -1;
    if (f->fixup_cap > 0)
        memcpy(nf, f->fixups, sizeof(lr_target_fixup_t) * f->fixup_cap);
    f->fixups = nf;
    f->fixup_cap = new_cap;
    return 0;
}

int lr_target_ensure_block_offsets(lr_target_frame_t *f, uint32_t block_id) {
    if (block_id < f->num_block_offsets)
        return 0;
    uint32_t new_cap = f->num_block_offsets == 0 ? 8u : f->num_block_offsets;
    while (new_cap <= block_id)
        new_cap *= 2u;
    size_t *nb = lr_arena_array_uninit(f->arena, size_t, new_cap);
    size_t *ne = lr_arena_array_uninit(f->arena, size_t, new_cap);
    if (!nb || !ne)
        return -1;
    if (f->num_block_offsets > 0) {
        memcpy(nb, f->block_offsets, sizeof(size_t) * f->num_block_offsets);
        memcpy(ne, f->block_entry_offsets,
               sizeof(size_t) * f->num_block_offsets);
    }
    for (uint32_t i = f->num_block_offsets; i < new_cap; i++) {
        nb[i] = SIZE_MAX;
        ne[i] = SIZE_MAX;
    }
    f->block_offsets = nb;
    f->block_entry_offsets = ne;
    f->num_block_offsets = new_cap;
    return 0;
}

int lr_target_push_phi_copy(lr_arena_t *arena, lr_target_phi_copy_t **copies,
                            uint32_t *count, uint32_t *cap,
                            uint32_t pred_block_id, uint32_t succ_block_id,
                            uint32_t dest_vreg, const lr_operand_desc_t *src_op) {
    if (*count >= *cap) {
        uint32_t new_cap = *cap == 0 ? 8u : *cap * 2u;
        lr_target_phi_copy_t *np =
            lr_arena_array_uninit(arena, lr_target_phi_copy_t, new_cap);
        if (!np)
            return -1;
        if (*cap > 0)
            memcpy(np, *copies, sizeof(lr_target_phi_copy_t) * *cap);
        *copies = np;
        *cap = new_cap;
    }
    lr_target_phi_copy_t *entry = &(*copies)[(*count)++];
    entry->pred_block_id = pred_block_id;
    entry->succ_block_id = succ_block_id;
    entry->dest_vreg = dest_vreg;
    entry->src_op = lr_operand_from_desc(src_op);
    entry->emitted = false;
    return 0;
}

void lr_target_note_vregs(uint32_t *next_vreg,
                          const lr_compile_inst_desc_t *desc) {
    if (desc->dest != 0 && desc->dest >= *next_vreg)
        *next_vreg = desc->dest + 1u;
    for (uint32_t i = 0; i < desc->num_operands; i++) {
        if (desc->operands[i].kind == LR_OP_KIND_VREG &&
            desc->operands[i].vreg >= *next_vreg)
            *next_vreg = desc->operands[i].vreg + 1u;
    }
}

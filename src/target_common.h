#ifndef LIRIC_TARGET_COMMON_H
#define LIRIC_TARGET_COMMON_H

#include "objfile.h"
#include "target.h"

bool lr_target_is_fp_abi_type(const lr_type_t *type);
uint8_t lr_target_fp_abi_size(const lr_type_t *type);
bool lr_target_module_defines_symbol(lr_module_t *mod, const char *name);
lr_func_t *lr_target_find_call_target(lr_module_t *mod, const lr_inst_t *call,
                                      const char *name);

int32_t lr_target_lookup_static_alloca_offset(const int32_t *offsets,
                                              uint32_t num_offsets,
                                              uint32_t vreg);
void lr_target_set_static_alloca_offset(lr_arena_t *arena,
                                        int32_t **offsets,
                                        uint32_t *num_offsets,
                                        uint32_t vreg,
                                        int32_t offset);

uint8_t lr_target_cc_from_icmp(lr_icmp_pred_t pred);
uint8_t lr_target_cc_from_fcmp(lr_fcmp_pred_t pred);

/* Branch whose displacement is patched once the target block is placed. */
typedef struct lr_target_fixup {
    size_t pos; /* x86_64: rel32 field, aarch64: instruction */
    size_t target_pos_hint;
    uint32_t target;
    uint32_t source;
    uint8_t kind; /* aarch64: 0 = b, 1 = b.cond */
    uint8_t cond;
} lr_target_fixup_t;

/* Phi copy registered for the edge pred -> succ of a streamed function. */
typedef struct lr_target_phi_copy {
    uint32_t pred_block_id;
    uint32_t succ_block_id;
    uint32_t dest_vreg;
    lr_operand_t src_op;
    bool emitted;
} lr_target_phi_copy_t;

/* Stack frame, block layout and symbol state of the x86_64 and aarch64
   code generators. */
typedef struct lr_target_frame {
    lr_arena_t *arena;
    uint32_t stack_size;
    int32_t *stack_slots;
    uint32_t *stack_slot_sizes;
    uint32_t num_stack_slots;
    int32_t *static_alloca_offsets;
    uint32_t num_static_alloca_offsets;
    size_t *block_offsets;
    size_t *block_entry_offsets;
    uint32_t num_block_offsets;
    lr_target_fixup_t *fixups;
    uint32_t num_fixups;
    uint32_t fixup_cap;
    lr_objfile_ctx_t *obj_ctx;
    uint8_t *sym_defined;
    lr_func_t **sym_funcs;
    uint32_t sym_count;
} lr_target_frame_t;

static inline size_t lr_target_align_up(size_t value, size_t align) {
    if (align <= 1)
        return value;
    return ((value + align - 1) / align) * align;
}

/* Little-endian 32-bit store; the position advances even past the end so
   that the caller can detect overflow from the final length. */
static inline void lr_target_emit_u32(uint8_t *buf, size_t *pos, size_t len,
                                      uint32_t v) {
    if (*pos + 4 <= len) {
        buf[*pos + 0] = (uint8_t)(v >> 0);
        buf[*pos + 1] = (uint8_t)(v >> 8);
        buf[*pos + 2] = (uint8_t)(v >> 16);
        buf[*pos + 3] = (uint8_t)(v >> 24);
    }
    *pos += 4;
}

static inline void lr_target_patch_u32(uint8_t *buf, size_t len, size_t pos,
                                       uint32_t v) {
    if (pos + 4 > len)
        return;
    buf[pos + 0] = (uint8_t)(v >> 0);
    buf[pos + 1] = (uint8_t)(v >> 8);
    buf[pos + 2] = (uint8_t)(v >> 16);
    buf[pos + 3] = (uint8_t)(v >> 24);
}

int32_t lr_target_alloc_slot(lr_target_frame_t *f, uint32_t vreg, size_t size,
                             size_t align);
size_t lr_target_vreg_slot_size(const lr_target_frame_t *f, uint32_t vreg);
bool lr_target_vreg_uses_indirect_aggregate_storage(const lr_target_frame_t *f,
                                                    uint32_t vreg,
                                                    size_t logical_size);
void lr_target_attach_obj_symbol_meta_cache(lr_target_frame_t *f);
int lr_target_ensure_fixup_cap(lr_target_frame_t *f);
int lr_target_ensure_block_offsets(lr_target_frame_t *f, uint32_t block_id);
int lr_target_push_phi_copy(lr_arena_t *arena, lr_target_phi_copy_t **copies,
                            uint32_t *count, uint32_t *cap,
                            uint32_t pred_block_id, uint32_t succ_block_id,
                            uint32_t dest_vreg, const lr_operand_desc_t *src_op);
void lr_target_note_vregs(uint32_t *next_vreg,
                          const lr_compile_inst_desc_t *desc);

#endif

#ifndef LIRIC_TARGET_COMMON_H
#define LIRIC_TARGET_COMMON_H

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

#endif

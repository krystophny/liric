#ifndef LIRIC_TARGET_COMMON_H
#define LIRIC_TARGET_COMMON_H

#include "target.h"

uint8_t lr_target_cc_from_icmp(lr_icmp_pred_t pred);
uint8_t lr_target_cc_from_fcmp(lr_fcmp_pred_t pred);

#endif

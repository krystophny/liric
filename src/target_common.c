#include "target_common.h"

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

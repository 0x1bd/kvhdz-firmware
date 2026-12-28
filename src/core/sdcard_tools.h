#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>

typedef enum {
    FMC_SUCCESS = 0,
    FMC_FAILURE,
    FMC_ERR_SDCARD_NOT_INSERTED,
    FMC_ERR_RESULTS_NOT_EXTRACTED,
    FMC_ERR_RESULTS_NOT_ACCESSIBLE,
    FMC_ERR_RESULTS_FILE_MISSING,
    FMC_ERR_PROCESS_DID_NOT_START,
} format_codes_t;

typedef enum {
    RPC_SUCCESS_NO_CHANGES = 0,
    RPC_SUCCESS_CARD_FIXED,
    RPC_ERR_SDCARD_NOT_INSERTED,
    RPC_ERR_RESULTS_NOT_EXTRACTED,
    RPC_ERR_RESULTS_NOT_ACCESSIBLE,
    RPC_ERR_FAILED_TO_REMOUNT_CARD,
    RPC_ERR_CHECK_FAILED,
    RPC_ERR_RESULTS_FILE_MISSING,
    RPC_ERR_PROCESS_DID_NOT_START,
} repair_codes_t;

// both block for up to a minute
format_codes_t sdcard_format();
repair_codes_t sdcard_repair();
bool sdcard_is_repairing();

void sdcard_auto_repair(); // in the background
bool sdcard_was_checked(); // by the first automatic repair
bool sdcard_is_locked();   // needed for a self test or development, must not be changed

#ifdef __cplusplus
}
#endif

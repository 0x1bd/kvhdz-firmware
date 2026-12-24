#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>

#define CURRENT_VER_MAX (64)
#define COMMIT_VER_MAX  (10)

typedef struct {
    uint8_t rx0;
    uint8_t rx1;
    uint8_t va;
    uint8_t app_major;
    uint8_t app_minor;
    uint8_t app_patch;
    char commit[COMMIT_VER_MAX];
    char current[CURRENT_VER_MAX];
} sys_version_t;

typedef enum {
    FLASH_FAILED = 0,
    FLASH_DONE,
    FLASH_NO_FILE,
    FLASH_MANY_FILES,
    FLASH_BAD_FILE,    // nothing was changed
    FLASH_CHIP_FAILED, // power must stay on until another try worked
} flash_result_t;

int generate_current_version(sys_version_t *sys_ver);
uint8_t command_monitor(char *cmd);
int flash_hdzero(const char *dst_path, const char *dst_file, const char *src_path, const char *src_file,
                 const char *update_script, bool is_zipped);

#ifdef __cplusplus
}
#endif

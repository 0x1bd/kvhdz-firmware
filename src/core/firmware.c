#include "core/firmware.h"

#include <stdio.h>
#include <string.h>

#include <log/log.h>

#include "driver/dm5680.h"
#include "driver/i2c.h"
#include "util/system.h"

#define ADDR_FPGA      0x64
#define I2C_Read(s, a) i2c_read(2, s, a)

int generate_current_version(sys_version_t *sys_ver) {
    sys_ver->va = I2C_Read(ADDR_FPGA, 0xff);
    sys_ver->rx0 = rx_status[0].rx_ver;
    sys_ver->rx1 = rx_status[1].rx_ver;
    memset(sys_ver->commit, 0, sizeof(sys_ver->commit));

    FILE *fp = fopen("/mnt/app/version", "r");
    if (!fp) {
        return -1;
    }

    // %9s to read max 9 chars and leave room for null terminator, since sys_ver->commit has length 10
    fscanf(fp, "%hhd.%hhd.%hhd-%9s",
           &sys_ver->app_major,
           &sys_ver->app_minor,
           &sys_ver->app_patch,
           sys_ver->commit);
    fclose(fp);

    if (strlen(sys_ver->commit)) {
        LOGI("app: %hhu.%hhu.%hhu-%s rx0: %u rx1: %u va: %u",
             sys_ver->app_major,
             sys_ver->app_minor,
             sys_ver->app_patch,
             sys_ver->commit,
             sys_ver->rx0, sys_ver->rx1, sys_ver->va);

        snprintf(sys_ver->current, CURRENT_VER_MAX, "app: %hhu.%hhu.%hhu-%s rx0: %u rx1: %u va: %u",
                 sys_ver->app_major,
                 sys_ver->app_minor,
                 sys_ver->app_patch,
                 sys_ver->commit,
                 sys_ver->rx0, sys_ver->rx1, sys_ver->va);
    } else {
        LOGI("app: %hhu.%hhu.%hhu rx0: %u rx1: %u va: %u",
             sys_ver->app_major,
             sys_ver->app_minor,
             sys_ver->app_patch,
             sys_ver->rx0, sys_ver->rx1, sys_ver->va);

        snprintf(sys_ver->current, CURRENT_VER_MAX, "app: %hhu.%hhu.%hhu rx0: %u rx1: %u va: %u",
                 sys_ver->app_major,
                 sys_ver->app_minor,
                 sys_ver->app_patch,
                 sys_ver->rx0, sys_ver->rx1, sys_ver->va);
    }

    return 0;
}

uint8_t command_monitor(char *cmd) {
    FILE *stream;
    char buf[256];
    uint8_t ret = FLASH_FAILED;

    stream = popen(cmd, "r");
    if (!stream)
        return 0;

    LOGI("---%s---", cmd);
    // The scripts print their result on a line of its own, so compare whole lines
    // and read until the script has finished.
    while (fgets(buf, sizeof(buf), stream)) {
        buf[strcspn(buf, "\r\n")] = '\0';
        LOGI("%s", buf);
        if (strcmp(buf, "all done") == 0)
            ret = FLASH_DONE;
        else if (strcmp(buf, "skip") == 0)
            ret = FLASH_NO_FILE;
        else if (strcmp(buf, "repeat") == 0)
            ret = FLASH_MANY_FILES;
        else if (strcmp(buf, "bad file") == 0)
            ret = FLASH_BAD_FILE;
        else if (strcmp(buf, "chip failed") == 0)
            ret = FLASH_CHIP_FAILED;
    }
    pclose(stream);
    LOGI("");
    return ret;
}

int flash_hdzero(const char *dst_path, const char *dst_file,
                 const char *src_path, const char *src_file,
                 const char *update_script, bool is_zipped) {
    uint8_t ret = FLASH_NO_FILE;
    char cmd_buff[1024] = {0};

    // Flush working directory
    snprintf(cmd_buff,
             sizeof(cmd_buff),
             "rm -rf %s && mkdir -p %s",
             dst_path, dst_path);

    if (0 == system_exec(cmd_buff)) {
        // Extract or copy files to working directory
        if (is_zipped) {
            snprintf(cmd_buff, sizeof(cmd_buff),
                     "unzip '%s/%s' -d %s",
                     src_path, src_file, dst_path);
        } else {
            snprintf(cmd_buff, sizeof(cmd_buff),
                     "cp -a '%s/%s' '%s/%s'",
                     src_path, src_file,
                     dst_path, dst_file);
        }
        // Now begin flashing
        if (0 == system_exec(cmd_buff)) {
            snprintf(cmd_buff, sizeof(cmd_buff),
                     "%s '%s/%s'",
                     update_script, dst_path, dst_file);
            ret = command_monitor(cmd_buff);
        }
    }

    return ret;
}

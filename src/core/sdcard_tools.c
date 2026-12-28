#include "core/sdcard_tools.h"

#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

#include <log/log.h>

#include "core/common.hh"
#include "core/settings.h"
#include "util/filesystem.h"
#include "util/sdcard.h"
#include "util/system.h"

static volatile bool repairing = false;

bool sdcard_is_repairing() {
    return repairing;
}

bool sdcard_is_locked() {
    return g_setting.storage.selftest || fs_file_exists(DEVELOP_SCRIPT) || fs_file_exists(APP_BIN_FILE);
}

format_codes_t sdcard_format() {
    if (!sdcard_inserted()) {
        return FMC_ERR_SDCARD_NOT_INSERTED;
    }

    const char *shell_command = "/mnt/app/script/formatsd.sh > /tmp/formatsd.log 2>&1 &";
    const char *results_file = "/tmp/mkfs.result";
    const char *log_file = "/tmp/mkfs.log";
    format_codes_t status = FMC_SUCCESS;

    // Temporarily disable logging if needed
    const char *applogfile = NULL;
    if (log_file_opened()) {
        applogfile = g_setting.storage.selftest ? SELF_TEST_FILE
                                                : APP_LOG_FILE;
        log_file_close();
    }

    unlink(results_file);
    system_exec(shell_command);

    int timeout_interval = 0;
    while (!fs_file_exists(log_file) && ++timeout_interval < 5) {
        sleep(1);
    }

    if (timeout_interval > 5) {
        status = FMC_ERR_PROCESS_DID_NOT_START;
    } else {
        timeout_interval = 0;
        while (!fs_file_exists(results_file) && ++timeout_interval < 60) {
            sleep(1);
        }
        if (timeout_interval > 60) {
            status = FMC_ERR_RESULTS_FILE_MISSING;
        } else {
            FILE *results = fopen(results_file, "r");
            if (!results) {
                status = FMC_ERR_RESULTS_NOT_ACCESSIBLE;
            } else {
                int exit_code;
                if (fscanf(results, "%d", &exit_code) != 1) {
                    status = FMC_ERR_RESULTS_NOT_EXTRACTED;
                } else {
                    if (exit_code != 0) {
                        status = FMC_FAILURE;

                    } else {
                        status = FMC_SUCCESS;
                    }
                }
                fclose(results);
            }
        }
    }

    sdcard_update_free_size();

    // Restore logging if needed
    if (applogfile) {
        log_file_open(applogfile);
    }

    return status;
}

repair_codes_t sdcard_repair() {
    if (!sdcard_mounted()) {
        repairing = false;
        return RPC_ERR_SDCARD_NOT_INSERTED;
    }

    repairing = true;

    const char *shell_move_files = "mkdir /mnt/extsd/FSCK; mv /mnt/extsd/FSCK*.REC /mnt/extsd/FSCK/";
    const char *shell_command = "/mnt/app/script/chkfixsd.sh > /tmp/chkfixsd.log 2>&1 &";
    const char *results_file = "/tmp/fsck.result";
    const char *log_file = "/tmp/fsck.log";
    repair_codes_t status = RPC_SUCCESS_NO_CHANGES;

    // Temporarily disable logging if needed
    const char *app_log_file = NULL;
    if (log_file_opened()) {
        app_log_file = g_setting.storage.selftest ? SELF_TEST_FILE
                                                  : APP_LOG_FILE;
        log_file_close();
    }

    unlink(results_file);
    system_exec(shell_command);

    int timeout_interval = 0;
    while (!fs_file_exists(log_file) && ++timeout_interval < 5) {
        sleep(1);
    }

    if (timeout_interval > 5) {
        status = RPC_ERR_PROCESS_DID_NOT_START;
    } else {
        timeout_interval = 0;
        while (!fs_file_exists(results_file) && ++timeout_interval < 60) {
            sleep(1);
        }
        if (timeout_interval > 60) {
            status = RPC_ERR_RESULTS_FILE_MISSING;
        } else {
            timeout_interval = 0;
            while (!sdcard_mounted() && ++timeout_interval < 10) {
                sleep(1);
            }
            if (!sdcard_mounted()) {
                status = RPC_ERR_FAILED_TO_REMOUNT_CARD;
            } else {
                FILE *results = fopen(results_file, "r");
                if (!results) {
                    status = RPC_ERR_RESULTS_NOT_ACCESSIBLE;
                } else {
                    int exit_code;
                    if (fscanf(results, "%d", &exit_code) != 1) {
                        status = RPC_ERR_RESULTS_NOT_EXTRACTED;
                    } else {
                        if (exit_code == 99) {
                            status = RPC_ERR_PROCESS_DID_NOT_START;
                        } else if (exit_code == 1) {
                            status = RPC_SUCCESS_CARD_FIXED;
                        } else if (exit_code != 0) {
                            status = RPC_ERR_CHECK_FAILED;
                        } else {
                            status = RPC_SUCCESS_NO_CHANGES;
                        }
                        system_exec(shell_move_files);
                    }
                    fclose(results);
                }
            }
        }
    }

    // Restore logging if needed
    if (app_log_file) {
        log_file_open(app_log_file);
    }

    repairing = false;

    return status;
}

static volatile bool checked = false;

bool sdcard_was_checked() {
    return checked;
}

static void *auto_repair(void *arg) {
    sdcard_repair();
    return NULL;
}

void sdcard_auto_repair() {
    pthread_t thread;
    checked = true;
    if (repairing || sdcard_is_locked() || !sdcard_mounted())
        return;
    repairing = true;
    if (pthread_create(&thread, NULL, auto_repair, NULL))
        repairing = false;
    else
        pthread_detach(thread);
}

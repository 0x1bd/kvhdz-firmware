#include "gpadc.h"

#if defined(HDZBOXPRO) || defined(HDZGOGGLE2)

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#include <log/log.h>

#include "../core/common.hh"
#include "util/system.h"

void gpadc_init() {
    char buf[128];

    // open gpadc clock
    sprintf(buf, "aww 0x030019ec 0x00010001");
    system_exec(buf);

    // open adc channel 0
    sprintf(buf, "aww 0x05070008 0x00000001");
    system_exec(buf);
}

void gpadc_on(uint8_t is_on) {
    char buf[128];

    if (is_on) {
        sprintf(buf, "aww 0x05070004 0xffbd0000");
    } else {
        sprintf(buf, "aww 0x05070004 0xffbc0000");
    }

    system_exec(buf);
}

// starting awr for every reading slows down the menu
static const volatile uint32_t *map_registers(void) {
    static bool tried = false;
    static void *registers = MAP_FAILED;

    if (!tried) {
        tried = true;
        const int fd = open("/dev/mem", O_RDONLY | O_SYNC);
        if (fd >= 0) {
            registers = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0x05070000);
            close(fd);
        }
        if (registers == MAP_FAILED)
            LOGW("gpadc: no direct access, using awr");
    }
    return registers == MAP_FAILED ? NULL : registers;
}

int gpdac0_get() {
    char buf[128];

#ifdef EMULATOR_BUILD
    return -1;
#endif

    const volatile uint32_t *registers = map_registers();
    if (registers) {
        usleep(10 * 1000);
        return registers[0x80 / 4];
    }

    sprintf(buf, "awr 0x05070080 > %s", ADC0_FILE);
    system(buf);
    usleep(10 * 1000); // 10ms

    FILE *file;
    file = fopen(ADC0_FILE, "r");
    if (file == NULL) {
        LOGI("%s open failed", ADC0_FILE);
        return 1;
    }

    uint32_t addr, reg;

    if (fscanf(file, "read 0x%x:0x%x", &addr, &reg) == 2) {
        fclose(file);
        if (addr == 0x05070080)
            return reg;
        else
            return -1;
    }

    fclose(file);
    return -1;
}
#else
void gpadc_init() {}
void gpadc_on(uint8_t is_on) {}
int gpdac0_get() {}
#endif

#pragma once

#include <stdbool.h>

#include <media/mm_common.h>
#include <media/mm_comm_vi.h>

// Reads voltage and current while recording
void battery_reader_start(VI_DEV dev, bool pal, bool narrow);
void battery_reader_stop(void);

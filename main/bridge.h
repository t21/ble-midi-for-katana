/* What the serial console needs from the bridge (main.c). */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "katana_params.h"
#include "roland_sysex.h"

/* The model ID the bridge uses for its own SysEx. */
roland_model_t bridge_model(void);

/* The bridge's copy of the amp's active patch (filled from the amp's DT1 replies and reports). */
katana_patch_t *bridge_patch(void);

/* Ask the bridge to read the whole active patch again. */
void bridge_reread_patch(void);

/* While quiet, the bridge does not log each message from the amp (used by the console sweep). */
void bridge_set_quiet(bool quiet);

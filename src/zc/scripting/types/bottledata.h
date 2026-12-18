#pragma once

#include "base/ints.h"

#include "core/misctypes.h"
#include <cstdint>
#include <optional>

bottletype* checkBottleData(int32_t ref, bool skipError = false);

int32_t bottledata_get_register(int32_t reg);
void bottledata_set_register(int32_t reg, int32_t value);
std::optional<int32_t> bottledata_run_command(word command);

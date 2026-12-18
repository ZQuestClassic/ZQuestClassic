#pragma once

#include "base/ints.h"

#include <cstdint>
#include <optional>

int32_t dmapdata_get_register(int32_t reg);
void dmapdata_set_register(int32_t reg, int32_t value);
std::optional<int32_t> dmapdata_run_command(word command);

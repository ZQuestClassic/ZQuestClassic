#pragma once

#include "base/ints.h"

#include <cstdint>
#include <optional>

int32_t combodata_get_register(int32_t reg);
void combodata_set_register(int32_t reg, int32_t value);
std::optional<int32_t> combodata_run_command(word command);

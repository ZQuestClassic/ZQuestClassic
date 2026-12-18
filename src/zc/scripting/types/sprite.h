#pragma once

#include "base/ints.h"

#include <cstdint>
#include <optional>

int32_t sprite_get_register(int32_t reg);
void sprite_set_register(int32_t reg, int32_t value);
std::optional<int32_t> sprite_run_command(word command);

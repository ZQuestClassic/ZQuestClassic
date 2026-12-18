#pragma once

#include "base/ints.h"

#include <cstdint>
#include <optional>

int32_t hero_get_register(int32_t reg);
void hero_set_register(int32_t reg, int32_t value);
std::optional<int32_t> hero_run_command(word command);

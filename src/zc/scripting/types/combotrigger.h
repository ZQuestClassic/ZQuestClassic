#pragma once

#include "base/ints.h"

#include <cstdint>
#include <optional>

int32_t combotrigger_get_register(int32_t reg);
void combotrigger_set_register(int32_t reg, int32_t value);
std::optional<int32_t> combotrigger_run_command(word command);

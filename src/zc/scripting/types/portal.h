#pragma once

#include "base/ints.h"

#include <cstdint>
#include <optional>

class portal;

portal* checkPortal(int32_t ref, bool skiperr = false);

int32_t portal_get_register(int32_t reg);
void portal_set_register(int32_t reg, int32_t value);
std::optional<int32_t> portal_run_command(word command);

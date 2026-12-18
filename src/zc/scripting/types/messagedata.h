#pragma once

#include "base/ints.h"

#include <cstdint>
#include <optional>

int32_t do_msgheight(int32_t msg);
int32_t do_msgwidth(int32_t msg);

int32_t messagedata_get_register(int32_t reg);
void messagedata_set_register(int32_t reg, int32_t value);
std::optional<int32_t> messagedata_run_command(word command);

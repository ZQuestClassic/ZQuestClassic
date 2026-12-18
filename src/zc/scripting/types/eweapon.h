#pragma once

#include "zc/scripting/common.h"

#include <cstdint>

class weapon;

// EWeapon Helper
class EwpnH : public SH
{
public:
	static int32_t loadWeapon(const int32_t uid);
	static weapon* getWeapon();
	static void clearTemp();

private:
	static weapon* tempweapon;
};

int32_t eweapon_get_register(int32_t reg);
void eweapon_set_register(int32_t reg, int32_t value);

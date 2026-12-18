#pragma once

#include "zc/scripting/common.h"

#include <cstdint>

class weapon;

// LWeapon Helper
class LwpnH : public SH
{
public:
	static int32_t loadWeapon(const int32_t uid);
	static weapon* getWeapon();
	static void clearTemp();

private:
	static weapon* tempweapon;
};

int32_t lweapon_get_register(int32_t reg);
void lweapon_set_register(int32_t reg, int32_t value);

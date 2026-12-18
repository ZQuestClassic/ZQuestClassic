#include "zc/scripting/types/bottleshopdata.h"

#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/arrays.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;

// bottleshopdata arrays.

static ArrayRegistrar BSHOPCOMBO_registrar(BSHOPCOMBO, []{
	static ScriptingArray_ObjectMemberCArray<bottleshoptype, &bottleshoptype::comb> impl;
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vbound<0, MAXCOMBOS - 1>);
	return &impl;
}());

static ArrayRegistrar BSHOPCSET_registrar(BSHOPCSET, []{
	static ScriptingArray_ObjectMemberCArray<bottleshoptype, &bottleshoptype::cset> impl;
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vbound<0, 11>);
	return &impl;
}());

static ArrayRegistrar BSHOPFILL_registrar(BSHOPFILL, []{
	static ScriptingArray_ObjectMemberCArray<bottleshoptype, &bottleshoptype::fill> impl;
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vbound<0, 64>);
	return &impl;
}());

static ArrayRegistrar BSHOPPRICE_registrar(BSHOPPRICE, []{
	static ScriptingArray_ObjectMemberCArray<bottleshoptype, &bottleshoptype::price> impl;
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundWord);
	return &impl;
}());

static ArrayRegistrar BSHOPSTR_registrar(BSHOPSTR, []{
	static ScriptingArray_ObjectMemberCArray<bottleshoptype, &bottleshoptype::str> impl;
	impl.compatSetDefaultValue(-10000);
	impl.setMul10000(true);
	impl.setValueTransform(transforms::vboundWord);
	return &impl;
}());

std::optional<int32_t> bottleshopdata_run_command(word command)
{
	switch (command)
	{
		case BSHOPNAMEGET:
		{
			int32_t arrayptr = get_register(sarg1);
			int32_t id = GET_REF(bottleshopref)-1;
			if(unsigned(id) > 255)
			{
				Z_scripterrlog("Invalid bottleshopdata ID (%d) passed to bottleshopdata->GetName().\n", id+1);
				break;
			}
			
			ArrayH::setArray(arrayptr, QMisc.bottle_shop_types[id].name);
			break;
		}

		case BSHOPNAMESET:
		{
			int32_t arrayptr = get_register(sarg1);
			int32_t id = GET_REF(bottleshopref);
			if(unsigned(id) > 255)
			{
				Z_scripterrlog("Invalid bottleshopdata ID (%d) passed to bottleshopdata->SetName().\n", id);
				break;
			}
			string name;
			ArrayH::getString(arrayptr, name, 31);
			strcpy(QMisc.bottle_shop_types[id].name, name.c_str());
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}

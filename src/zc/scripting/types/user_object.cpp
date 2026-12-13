#include "zc/scripting/types/user_object.h"

#include "base/general.h"
#include "core/zdefs.h"
#include "components/zasm/defines.h"
#include "zc/ffscript.h"
#include "zc/scripting/script_object.h"
#include "zc/scripting/zasm_check.h"
#include "zc/zscriptversion.h"
#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;
extern const vector<int32_t> *sargvec;
extern const string *sargstr;

static UserDataContainer<user_object, MAX_USER_OBJECTS> user_objects = {script_object_type::object, "object"};

bool register_existing_user_object(user_object* object)
{
	return user_objects.register_existing(object);
}

std::vector<user_object*> get_user_objects()
{
	std::vector<user_object*> result;
	for (auto id : script_object_ids_by_type[user_objects.type])
	{
		result.push_back(&user_objects[id]);
	}
	return result;
}

static uint32_t get_object_arr(size_t sz)
{
	if(sz > 214748) return 0;

	if (ZScriptVersion::gc_arrays())
	{
		auto array = create_script_array();
		if (!array)
			return 0;

		array->arr.Resize(sz);
		script_object_ref_inc(array->id);
		return array->id;
	}

	int32_t free_ptr = 1;
	auto it = objectRAM.begin();
	if(it != objectRAM.end())
	{
		if(it->first == 1)
		{
			for(free_ptr = 2; ; ++free_ptr)
			{
				if(objectRAM.find(free_ptr) == objectRAM.end())
					break;
			}
		}
	}
	ZScriptArray arr{};
	arr.Resize(sz);
	arr.setValid(true);
	objectRAM[free_ptr] = arr;
	
	return -free_ptr * 10000;
}

static void do_constructclass(ScriptType type, word script, int32_t i)
{
	if (!sargvec) return;

	// The number of variables, then the size of each array: the compiler never gives a negative
	// or out of range one.
	ZASM_CHECK(!sargvec->empty());
	for (int32_t v : *sargvec)
		ZASM_CHECK(v >= 0 && v <= MAX_ZSCRIPT_INT);

	size_t num_vars = sargvec->at(0);
	size_t total_vars = num_vars + sargvec->size()-1;
	auto destr_pc = GET_D(rEXP1);

	if (auto obj = user_objects.create())
	{
		// Before gc/reference counting, allocating a custom object automatically assigns
		// ownership to the current script. Not needed anymore, but important to keep
		// doing for compat.
		if (!ZScriptVersion::gc())
			own_script_object(obj, type, i);

		obj->owned_vars = num_vars;
		for(size_t q = 0; q < total_vars; ++q)
		{
			if(q < num_vars)
			{
				obj->data.push_back(0);
			}
			else
			{
				size_t sz = sargvec->at(q-num_vars+1);
				obj->data.push_back(get_object_arr(sz));
			}
		}
		set_register(sarg1, obj->id);
		ri->thiskey = obj->id;
		obj->prep(destr_pc,type,script,i);
		obj->ctor_pc = ri->pc;

		if (!script_is_within_debugger_vm)
		{
			if (auto* frame = debugger_stack_frame_top(*ri))
				frame->this_ptr = obj->id;
		}
	}
	else set_register(sarg1, 0);
}

static int32_t readclass_impl(dword id, int32_t ind)
{
	if (auto obj = user_objects.check(id))
	{
		if(unsigned(ind) >= obj->data.size())
		{
			scripting_log_error_with_context("Script tried to read position '{}' out of bounds on a '{}' size object ({}).", ind, obj->data.size(), id);
		}
		else
		{
			return obj->data.at(ind);
		}
	}
	return 0;
}

static void writeclass_impl(dword id, int32_t ind, int32_t data)
{
	if (auto obj = user_objects.check(id))
	{
		if(unsigned(ind) >= obj->data.size())
		{
			scripting_log_error_with_context("Script tried to write position '{}' out of bounds on a '{}' size object ({}).", ind, obj->data.size(), id);
		}
		else
		{
			// Increase, then decrease, to handle the case where a member (holding the only
			// reference to an object) is assigned to itself.
			bool is_object = obj->isMemberObjectType(ind);
			if (is_object)
				script_object_ref_inc(data);
			if (is_object)
				script_object_ref_dec(obj->data[ind]);
			obj->data[ind] = data;
		}
	}
}

static void do_readclass()
{
	dword id = get_register(sarg1);
	SET_D(rEXP1, readclass_impl(id, sarg2));
}

static void do_writeclass()
{
	writeclass_impl(get_register(sarg1), sarg2, GET_D(rEXP1));
}

// Class member access helpers, called from the JIT backends.
int32_t jit_class_read(int32_t id, int32_t index, int32_t pc)
{
	ri->pc = pc;
	return readclass_impl(id, index);
}

void jit_class_write(int32_t id, int32_t index, int32_t value, int32_t pc)
{
	ri->pc = pc;
	writeclass_impl(id, index, value);
}

static void do_freeclass()
{
	// Deleting is no longer needed. To keep reference counting simpler, simply do nothing on delete.
	SET_D(rEXP1, 0);
}

void user_object_init()
{
	user_objects.clear();
}

std::optional<int32_t> user_object_run_command(word command)
{
	extern int32_t sarg1;
	extern int32_t sarg2;
	extern int32_t sarg3;
	extern ScriptType curScriptType;
	extern word curScriptNum;
	extern int32_t curScriptIndex;

	ScriptType type = curScriptType;
	word script = curScriptNum;
	int32_t i = curScriptIndex;

	switch (command)
	{
		case ZCLASS_CONSTRUCT:
		{
			do_constructclass(type,script,i);
			break;
		}
		case ZCLASS_READ:
		{
			do_readclass();
			break;
		}
		case ZCLASS_WRITE:
		{
			do_writeclass();
			break;
		}
		case ZCLASS_FREE:
		{
			do_freeclass();
			break;
		}
		case ZCLASS_OWN:
		{
			if (auto obj = user_objects.check(get_register(sarg1)))
			{
				obj->global = false;
				own_script_object(obj, type, i);
			}
			break;
		}
		case STARTDESTRUCTOR:
		{
			//This opcode's EXISTENCE indicates the first opcode
			//of a user_object destructor function.
			break;
		}
		case ZCLASS_GLOBALIZE:
		{
			if (auto obj = user_objects.check(get_register(sarg1)))
			{
				obj->global = true;
				own_script_object(obj, ScriptType::None, 0);
			}
			break;
		}
		case ZCLASS_MARK_TYPE:
		{
			// The compiler always gives this (index, type) pairs.
			ZASM_CHECK(sargvec && sargvec->size() % 2 == 0);
			auto& vec = *sargvec;

			uint32_t id = ri->thiskey;
			current_zasm_context = "ZCLASS_MARK_TYPE";
			if (auto obj = user_objects.check(id))
			{
				for (size_t i = 0; i < vec.size(); i += 2)
				{
					int index = vec[i];
					if (index < 0 || index >= obj->data.size() ||
						vec[i + 1] < 0 || vec[i + 1] > (int)script_object_type::last)
					{
						scripting_log_error_with_context("Invalid ZCLASS_MARK_TYPE");
						continue;
					}
					auto type = (script_object_type)vec[i + 1];
					if (index >= obj->owned_vars)
					{
						if (ZScriptVersion::gc_arrays())
						{
							int ptr = obj->data[index];
							if (auto script = checkArray(ptr))
							{
								script->arr.setObjectType(type);
							}
						}
						else
						{
							int ptr = -obj->data[index] / 10000;
							if (ptr)
							{
								ZScriptArray& a = objectRAM.at(ptr);
								a.setObjectType(type);
							}
						}
					}
					else
					{
						if (obj->var_types.size() <= index)
							obj->var_types.resize(index + 1);
						obj->var_types[index] = type;
					}
				}
			}
			current_zasm_context = "";

			break;
		}
		case ISVALIDOBJECT:
		{
			bool valid = user_objects.check(get_register(sarg1), true);
			set_register(sarg1, valid ? 10000 : 0);
			break;
		}
		case OBJ_OWN_CLASS:
		{
			int id = get_register(sarg1);
			user_object* obj = user_objects.check(id);
			if(!obj) break;
			ScriptType own_type = (ScriptType)sarg2;
			sprite* own_sprite = get_own_sprite(own_type);
			own_script_object(obj, own_sprite);
			break;
		}
		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}

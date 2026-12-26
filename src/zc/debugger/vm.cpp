#include "zc/debugger/vm.h"
#include <expected>
#include "core/qst.h"
#include "core/zdefs.h"
#include "user_object.h"
#include "components/zasm/debug_data.h"
#include "components/zasm/defines.h"
#include "components/zasm/pc.h"
#include "components/zasm/table.h"
#include "zc/scripting/common.h"
#include "zc/scripting/script_object.h"
#include "zc/debugger/debugger.h"
#include "zc/zelda.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace {

struct InDebuggerScopeGuard
{
	bool prev_script_is_within_debugger_vm;
	bool prev_suppress_script_error_logging;

	InDebuggerScopeGuard(bool suppress_errors_in_sandbox)
	{
		prev_script_is_within_debugger_vm = script_is_within_debugger_vm;
		script_is_within_debugger_vm = true;
		prev_suppress_script_error_logging = suppress_script_error_logging;
		suppress_script_error_logging = suppress_errors_in_sandbox;
	}
	~InDebuggerScopeGuard()
	{
		script_is_within_debugger_vm = prev_script_is_within_debugger_vm;
		suppress_script_error_logging = prev_suppress_script_error_logging;
	}
};

const DebugType* getDebugTypeOfUntypedArrayElement(script_object_type engine_type, int raw_value, const DebugType* source_array_type)
{
	if (engine_type == script_object_type::none)
		return &BasicTypes[TYPE_UNTYPED];

	auto script_obj = get_script_object(raw_value);
	if (!script_obj)
		return &BasicTypes[TYPE_UNTYPED];

	if (engine_type == script_object_type::object)
	{
		if (auto obj = dynamic_cast<user_object*>(script_obj))
		{
			const DebugScope* scope = zasm_debug_data.resolveClassScope(obj->ctor_pc);
			return zasm_debug_data.getType(scope);
		}
	}
	else if (engine_type == script_object_type::array)
	{
		// TODO: this returns the type for untyped[]. Could probably do better.
		return source_array_type;
	}
	else
	{
		std::string name;
		switch (engine_type)
		{
			case script_object_type::bitmap: name = "bitmap"; break;
			case script_object_type::dir: name = "directory"; break;
			case script_object_type::file: name = "file"; break;
			case script_object_type::paldata: name = "paldata"; break;
			case script_object_type::rng: name = "randgen"; break;
			case script_object_type::stack: name = "stack"; break;
			case script_object_type::websocket: name = "websocket"; break;
			case script_object_type::weapondata: name = "weapondata"; break;
			default: return &BasicTypes[TYPE_UNTYPED];
		}

		for (auto& type : zasm_debug_data.types)
		{
			if (type.tag != TYPE_CLASS)
				continue;

			if (zasm_debug_data.getTypeName(&type) == name)
				return &type;
		}
	}

	return &BasicTypes[TYPE_UNTYPED];
}

// Whether a class type is a user-defined class (whose instances are user_objects), rather than an
// engine type like npc or ffc. Engine types expose their members as registers.
bool isUserClass(const DebugType* type)
{
	type = type->asNonConst(zasm_debug_data);
	if (type->tag != TYPE_CLASS)
		return false;

	auto members = zasm_debug_data.getClassMembers(&zasm_debug_data.scopes[type->extra]);
	return std::ranges::none_of(members, [](auto symbol){ return symbol->storage == LOC_REGISTER; });
}

const script_object_type getEngineTypeForValue(DebugValue value)
{
	const DebugType* type = value.type;
	if (type->isArray(zasm_debug_data))
		return script_object_type::array;

	std::string name = zasm_debug_data.getTypeName(type->asNonConst(zasm_debug_data));
	if (name == "bitmap") return script_object_type::bitmap;
	if (name == "directory") return script_object_type::dir;
	if (name == "file") return script_object_type::file;
	if (name == "paldata") return script_object_type::paldata;
	if (name == "randgen") return script_object_type::rng;
	if (name == "stack") return script_object_type::stack;
	if (name == "websocket") return script_object_type::websocket;
	if (name == "weapondata") return script_object_type::weapondata;

	if (isUserClass(type) && dynamic_cast<user_object*>(get_script_object(value.raw_value)))
		return script_object_type::object;

	return script_object_type::none;
}

// `frame_index` counts from the innermost frame.
const DebuggerStackFrame* get_stack_frame(const ScriptEngineData* data, int frame_index)
{
	if (!data)
		return nullptr;

	// debugger_stack_frames is an arena indexed by retsp; the live frame count
	// is retsp + 1 (see debugger_stack_frame_store).
	int index = (int)data->ref.retsp - frame_index;
	if (index < 0 || index > (int)data->ref.retsp || index >= (int)data->ref.debugger_stack_frames.size())
	{
		DCHECK(false);
		return nullptr;
	}

	return &data->ref.debugger_stack_frames[index];
}

} // end namespace

int32_t VM::readStack(int32_t offset)
{
	auto frame = get_stack_frame(current_data, current_frame_index);
	if (!frame)
		return 0;

	uint32_t sp = frame->stack_frame_base + offset;
	if (sp >= MAX_STACK_SIZE)
		return -10000;

	return current_data->stack[sp];
}

int32_t VM::readGlobal(int32_t idx)
{
	return game->global_d[idx];
}

int32_t VM::readScript(int32_t idx)
{
	if (!current_data)
		return 0;

	auto ri = &current_data->ref;
	if (unsigned(idx) >= ri->script_d.size())
		return 0;
	return ri->script_d[idx];
}

int32_t VM::readRegister(int32_t id)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	if (id == CLASS_THISKEY)
		return getThisPointer();

	int result = get_register(id);
	return result;
}

std::optional<DebugValue> VM::readObjectMember(DebugValue object, const DebugSymbol* sym)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	std::optional<int> raw_value;

	if (sym->storage == LOC_REGISTER)
	{
		auto type = zasm_debug_data.getType(sym->type_id)->asNonConst(zasm_debug_data);
		if (type->isArray(zasm_debug_data))
		{
			raw_value = find_or_create_internal_script_array({sym->offset, object.raw_value})->id;
		}
		else
		{
			auto refvar = get_register_ref_dependency(sym->offset);
			if (refvar.has_value())
			{
				int prev_val = get_register(refvar.value());
				set_register(refvar.value(), object.raw_value);
				raw_value = get_register(sym->offset);
				set_register(refvar.value(), prev_val);
			}
			else
			{
				raw_value = get_register(sym->offset);
			}
		}
	}
	else if (sym->storage == LOC_CLASS)
	{
		if (auto obj = get_script_object(object.raw_value))
		{
			if (auto user_obj = dynamic_cast<user_object*>(obj))
			{
				if (sym->offset < user_obj->data.size())
					raw_value = user_obj->data[sym->offset];
			}
		}
	}

	if (!raw_value)
		return std::nullopt;

	DebugValue value{};
	value.is_lvalue = true;
	value.raw_value = raw_value.value();
	value.type = zasm_debug_data.getType(sym->type_id);
	return value;
}

std::optional<std::vector<DebugValue>> VM::readArray(DebugValue array)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	ArrayManager am(array.raw_value);
	if (am.invalid()) return std::nullopt;

	const DebugType* default_elem_type = zasm_debug_data.getType(array.type->extra);
	std::vector<int32_t> data = am.data();

	std::vector<DebugValue> result;
	for (int i = 0; i < data.size(); i++)
	{
		// Elements within untyped arrays have dynamic typing.
		if (default_elem_type->isUntyped(zasm_debug_data) && am.script_array())
		{
			script_object_type type = am.script_array()->get_type_in_untyped_array(i);
			int id = data[i];
			const DebugType* elem_type = getDebugTypeOfUntypedArrayElement(type, id, array.type);
			// This type shouldn't ever be null, but just incase...
			if (elem_type)
			{
				result.push_back(DebugValue{id, elem_type});
				continue;
			}
		}

		result.push_back(DebugValue{data[i], default_elem_type});
	}

	return result;
}

// Resolves a (possibly negative) index into one the array accepts, or nullopt if it is out
// of range.
static std::optional<int> resolve_array_index(const ArrayManager& am, int index)
{
	int first = am.first_index();
	if (index >= am.size() + first) return std::nullopt;

	if (index < 0)
		index = am.normalize_index(index);
	if (index < first) return std::nullopt;

	return index;
}

std::optional<DebugValue> VM::readArrayElement(DebugValue array, int index)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	ArrayManager am(array.raw_value);
	if (am.invalid()) return std::nullopt;
	if (auto resolved = resolve_array_index(am, index))
		index = *resolved;
	else
		return std::nullopt;

	int value = am.get(index);

	// Elements within untyped arrays have dynamic typing.
	const DebugType* default_elem_type = zasm_debug_data.getType(array.type->extra);
	if (default_elem_type->isUntyped(zasm_debug_data) && am.script_array())
	{
		script_object_type type = am.script_array()->get_type_in_untyped_array(index);
		int id = value;
		const DebugType* elem_type = getDebugTypeOfUntypedArrayElement(type, id, array.type);
		return DebugValue{id, elem_type};
	}

	return DebugValue{value, default_elem_type};
}

std::optional<int32_t> VM::readArraySize(DebugValue array)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	ArrayManager am(array.raw_value);
	if (am.invalid())
		return std::nullopt;

	return am.size();
}

std::optional<std::string> VM::readString(int32_t string_ptr)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	ArrayManager am(string_ptr);
	if (am.invalid())
		return std::nullopt;

	std::string str;
	ArrayH::getString(string_ptr, str);
	return str;
}

bool VM::writeVariable(const DebugSymbol* sym, DebugValue value)
{
	// Releasing the replaced value can run a destructor, which must not pause.
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	if (sym->storage == LOC_CLASS)
		return writeObjectMember(DebugValue{getThisPointer(), nullptr}, sym, value);

	if (sym->storage == LOC_REGISTER)
	{
		set_register(sym->offset, value.raw_value);
		return true;
	}

	int32_t* variable = nullptr;
	if (sym->storage == LOC_GLOBAL)
	{
		variable = &game->global_d[sym->offset];
	}
	else if (sym->storage == LOC_SCRIPT_INSTANCE)
	{
		if (current_data && unsigned(sym->offset) < current_data->ref.script_d.size())
			variable = &current_data->ref.script_d[sym->offset];
	}
	else if (sym->storage == LOC_STACK)
	{
		auto frame = get_stack_frame(current_data, current_frame_index);
		uint32_t sp = frame ? frame->stack_frame_base + sym->offset : MAX_STACK_SIZE;
		if (sp < MAX_STACK_SIZE)
			variable = &current_data->stack[sp];
	}

	if (!variable)
		return false;

	auto type = zasm_debug_data.getType(sym->type_id);
	if (!type->isArray(zasm_debug_data) && !type->isClass(zasm_debug_data))
	{
		*variable = value.raw_value;
		return true;
	}

	// Like SET_OBJECT and STORE_OBJECT, so that the script releases it and the garbage collector
	// sees it.
	if (sym->storage == LOC_SCRIPT_INSTANCE)
		current_data->ref.script_d_is_object.insert(sym->offset);
	else if (sym->storage == LOC_STACK)
	{
		// Before a local variable is declared, its slot can have an object that something else left
		// there, without a reference to release.
		uint32_t sp = variable - current_data->stack;
		if (!current_data->ref.stackPosHasObject(sp))
			*variable = 0;
		current_data->ref.stack_pos_is_object.insert(sp);
	}

	// Retain the new value before releasing the old one - if the old value holds the only
	// reference to the new one (`x = x`, `node = node->next`), releasing first frees it.
	script_object_ref_inc(value.raw_value);
	int32_t previous_value = std::exchange(*variable, value.raw_value);
	script_object_ref_dec(previous_value);
	return true;
}

bool VM::writeObjectMember(DebugValue object, const DebugSymbol* sym, DebugValue value)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	if (sym->storage == LOC_REGISTER)
	{
		auto type = zasm_debug_data.getType(sym->type_id)->asNonConst(zasm_debug_data);
		if (type->isArray(zasm_debug_data))
			return false;

		auto refvar = get_register_ref_dependency(sym->offset);
		if (refvar.has_value())
		{
			int prev_val = get_register(refvar.value());
			set_register(refvar.value(), object.raw_value);
			set_register(sym->offset, value.raw_value);
			set_register(refvar.value(), prev_val);
		}
		else
		{
			set_register(sym->offset, value.raw_value);
		}

		return true;
	}
	else if (sym->storage == LOC_CLASS)
	{
		if (auto obj = get_script_object(object.raw_value))
		{
			if (auto user_obj = dynamic_cast<user_object*>(obj))
			{
				if (sym->offset < user_obj->data.size())
				{
					// Retain, then release, like the engine (writeclass_impl) - so assigning a
					// member the object it already solely references doesn't free it.
					if (user_obj->isMemberObjectType(sym->offset))
					{
						script_object_ref_inc(value.raw_value);
						script_object_ref_dec(user_obj->data[sym->offset]);
					}
					user_obj->data[sym->offset] = value.raw_value;
					return true;
				}
			}
		}
	}

	return false;
}

bool VM::writeArrayElement(DebugValue array, int32_t index, DebugValue value)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	ArrayManager am(array.raw_value);
	if (am.invalid()) return false;
	if (auto resolved = resolve_array_index(am, index))
		index = *resolved;
	else
		return false;

	am.set(index, value.raw_value, getEngineTypeForValue(value));

	return true;
}

std::expected<int32_t, std::string> VM::executeSandboxed(pc_t start_pc, int this_zasm_var, int this_raw_value, const std::vector<int32_t>& args)
{
	InDebuggerScopeGuard scope_guard(suppress_errors_in_sandbox);

	extern refInfo *ri;
	extern script_data *curscript;
	extern int32_t(*stack)[MAX_STACK_SIZE];
	extern int32_t(*ret_stack)[MAX_CALL_FRAMES];

	// run_script_int reads the zasm program through curscript. Until the engine has
	// started running scripts (e.g. a saved function-call watch evaluated during the
	// opening wipe), there is no program to execute against.
	if (!curscript || !curscript->valid())
		return std::unexpected("Cannot call functions before scripts have started");

	// This can run in the middle of a script's instruction (the engine updates the debugger GUI
	// from within the interpreter loop), so everything the nested run overwrites must be put back -
	// including the operands of the instruction that was interrupted.
	auto saved_exec_state = ScriptExecState::save();

	NamedScriptEngineData tmp_data{};
	tmp_data.name = "debugger";
	tmp_data.data = std::make_unique<ScriptEngineData>();
	refInfo& tmp_ri = tmp_data.data->ref;
	auto& tmp_stack = tmp_data.data->stack;
	auto& tmp_ret_stack = tmp_data.data->ret_stack;

	// Lend the script's instance variables to the call, for a non-static script function. The
	// garbage collector must still see the objects they hold.
	const refInfo* current_ri = current_data ? &current_data->ref : nullptr;
	auto swap_instance_variables = [&]{
		std::swap(tmp_ri.script_d, current_data->ref.script_d);
		std::swap(tmp_ri.script_d_is_object, current_data->ref.script_d_is_object);
	};
	if (current_data)
		swap_instance_variables();
	active_object_dtor_script_datas.push_back(&tmp_data);

	tmp_ri.screenref() = current_data ? current_data->ref.screenref() : (origin_scr ? origin_scr->screen : 0);

	ri = &tmp_ri;
	ri->pc = start_pc;
	ri->sp -= args.size();
	ri->retsp = 1;

	if (this_zasm_var)
		set_register(this_zasm_var, this_raw_value);

	stack = &tmp_stack;
	for (int i = 0; i < args.size(); i++)
		tmp_stack[MAX_STACK_SIZE - 1 - i] = args[i];

	ret_stack = &tmp_ret_stack;

	const refInfo* prev_debugger_vm_ri = debugger_vm_ri;
	debugger_vm_ri = &tmp_ri;
	int script_engine_result = run_script_int();
	debugger_vm_ri = prev_debugger_vm_ri;
	bool success = script_engine_result == RUNSCRIPT_OK;

	saved_exec_state.restore();
	active_object_dtor_script_datas.pop_back();

	// The call may have destroyed the script (like by removing its sprite).
	current_data = FindRunningScriptData(current_ri);
	if (current_data)
		swap_instance_variables();

	int32_t return_value = tmp_ri.d[D(2)];
	bool waited = tmp_ri.waitframes;
	bool overflowed = tmp_ri.overflow;
	// Releases what the call still holds, if it was cut short or it destroyed the script. A
	// destructor that this runs may also destroy the script.
	tmp_data.data->clear_ref();
	current_data = FindRunningScriptData(current_ri);

	if (!success)
	{
		if (waited)
			return std::unexpected("Cannot call Waitframe for expressions evaluated in the debugger");
		if (script_engine_result == RUNSCRIPT_INFINITE_LOOP)
			return std::unexpected("Detected possible infinite loop, aborting function call");
		if (overflowed)
			return std::unexpected("Function call overflowed");
		if (script_engine_result == RUNSCRIPT_STOPPED)
			return std::unexpected("Cannot quit the script from an expression evaluated in the debugger");
		return std::unexpected(fmt::format("Function call failed for an unknown reason ({})", script_engine_result));
	}

	return return_value;
}

DebugValue VM::createArray(std::vector<int32_t> args, const DebugType* array_type)
{
	auto array = create_script_array();
	for (int arg : args)
		array->arr.Push(arg);
	return DebugValue{(int)array->id, array_type};
}

DebugValue VM::createString(const std::string& str)
{
	const DebugType* string_type = nullptr;
	for (auto& type : zasm_debug_data.types)
	{
		if (type.tag == TYPE_ARRAY && type.extra == TYPE_CHAR32)
		{
			string_type = &type;
			break;
		}
	}

	if (!string_type)
		return {};

	auto array = create_script_array();
	// Characters are unsigned, like in the strings the compiler makes.
	for (unsigned char arg : str)
		array->arr.Push(arg * 10000);
	array->arr.Push(0);

	return DebugValue{(int)array->id, string_type};
}

int32_t VM::getThisPointer()
{
	auto frame = get_stack_frame(current_data, current_frame_index);
	if (!frame)
		return 0;

	return frame->this_ptr;
}

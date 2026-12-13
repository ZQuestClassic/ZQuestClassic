#include "base/check.h"
#include "base/zdefs.h"
#include "user_object.h"
#include "zc/ffscript.h"

void push_ri();
void pop_ri();
extern refInfo* ri;
extern script_data* curscript;
extern int32_t(*stack)[MAX_STACK_SIZE];
extern ScriptType curScriptType;
extern word curScriptNum;
extern int32_t curScriptIndex;
extern bool script_funcrun;
extern std::string* destructstr;

void destroy_object_arr(int32_t ptr);
script_data* load_scrdata(ScriptType type, word script, int32_t i);


// For the script types whose RunScript "index" identifies a dmap/subscreen context rather than a
// distinct script-engine slot (DMap, OnMap, passive/active subscreen, engine subscreen), there is
// a single shared slot keyed at index 0. Script ownership must normalize the index the same way
// `get_script_engine_data` does, or owned objects end up keyed by the dmap index while cleanup
// looks at index 0 -- leaking them. Keep this list in sync with `get_script_engine_data`.
static int32_t normalize_script_owner_index(ScriptType type, int32_t i)
{
	switch (type)
	{
	case ScriptType::DMap:
	case ScriptType::OnMap:
	case ScriptType::ScriptedPassiveSubscreen:
	case ScriptType::ScriptedActiveSubscreen:
	case ScriptType::EngineSubscreen:
		return 0;
	default:
		return i;
	}
}

void user_abstract_obj::own(ScriptType type, int32_t i)
{
	owned_type = type;
	owned_i = normalize_script_owner_index(type, i);
}
bool user_abstract_obj::own_clear(ScriptType type, int32_t i)
{
	if(owned_type == type && owned_i == normalize_script_owner_index(type, i))
	{
		free_obj();
		return true;
	}
	return false;
}
bool user_abstract_obj::own_clear_any()
{
	if(owned_type != ScriptType::None || owned_i != 0)
	{
		free_obj();
		return true;
	}
	return false;
}
bool user_abstract_obj::own_clear_cont()
{
	if(owned_type != ScriptType::None || owned_i != 0)
	{
		if(owned_type != ScriptType::Generic)
		{
			free_obj();
			return true;
		}
		else if(owned_i > 0 && owned_i < NUMSCRIPTSGENERIC)
		{
			static const word mask = (1<<GENSCR_ST_RELOAD)|(1<<GENSCR_ST_CONTINUE);
			auto& genscr = user_scripts[owned_i];
			if((genscr.exitState|genscr.reloadState) & mask)
			{
				free_obj();
				return true;
			}
		}
	}
	return false;
}

ArrayOwner::ArrayOwner() : user_abstract_obj(),
	specOwned(false), specCleared(false)
{}

void ArrayOwner::clear()
{
	user_abstract_obj::clear();
	specOwned = false;
	specCleared = false;
}

void ArrayOwner::reown(ScriptType ty, int32_t i)
{
	clear();
	own(ty,i);
}

void scr_func_exec::clear()
{
	pc = i = 0;
	type = ScriptType::None;
	script = 0; thiskey = 0;
	name.clear();
}

void scr_func_exec::execute()
{
	static int32_t static_stack[MAX_STACK_SIZE];
	script_data* sc_data = load_scrdata(type,script,i);
	if(!pc || !sc_data || !sc_data->valid())
		return;
	
	// Check that the line number points to the correct destructor
	if(validate())
	{
		// Either it did, or it was auto-correctable
		push_ri(); //Store the prior script state
		// Setup the refInfo/stack/global vars for the destructor script state
		refInfo newRI = refInfo();
		ri = &newRI;
		ri->pc = pc;
		ri->thiskey = thiskey;
		
		curscript = sc_data;
		stack = &static_stack;
		curScriptType = type;
		curScriptNum = script;
		curScriptIndex = i;
		memset(static_stack, 0, sizeof(int32_t)*MAX_STACK_SIZE);
		// Run  the destructor script
		std::string* oldstr = destructstr;
		destructstr = &name;
		bool old_funcrun = script_funcrun;
		script_funcrun = true;
		
		run_script_int(false, 0);
		
		script_funcrun = old_funcrun;
		destructstr = oldstr;
		//
		pop_ri(); //restore the prior script state
	}
}

std::optional<dword> find_destructor_pc(const script_data* sc_data, const std::string& name, dword pc)
{
	auto is_destructor_start = [&](const ffscript& zas) {
		auto zas_name = sc_data->literals.str(zas);
		return zas.command == STARTDESTRUCTOR && zas_name && name == *zas_name;
	};

	if (pc && pc - 1 < sc_data->size && is_destructor_start(sc_data->zasm[pc - 1]))
		return pc;

	for (dword q = 0; q < sc_data->size; q++)
	{
		const ffscript& zas = sc_data->zasm[q];
		if (zas.command == 0xFFFF) // Ran out of script to check
			break;
		if (is_destructor_start(zas))
			return q + 1;
	}

	return std::nullopt;
}

bool scr_func_exec::validate()
{
	script_data* sc_data = load_scrdata(type,script,i);
	if(!pc || !sc_data || !sc_data->valid()) // Destructor is null or points to bad script
		return false;

	if (auto found = find_destructor_pc(sc_data, name, pc))
	{
		pc = *found;
		return true;
	}

	zprint2("Destructor for class '%s' expected, but not found!\n", name.c_str());
	return false;
}

//Prepare the object's destructor
void user_object::prep(dword pc, ScriptType type, word script, int32_t i)
{
	if(!pc) return; //destructor is null
	// The compiler gives the position after a STARTDESTRUCTOR.
	CHECK(pc <= curscript->size);
	ffscript &zas = curscript->zasm[pc-1];
	auto zas_name = curscript->literals.str(zas);
	if(zas.command == STARTDESTRUCTOR && zas_name) //Destructor is valid
	{
		destruct.pc = pc;
		destruct.type = type;
		destruct.script = script;
		destruct.i = i;
		destruct.thiskey = ri->thiskey;
		destruct.name = *zas_name;
	}
	else zprint2("Destructor for object not found?\n"); //Should never occur
}
//Load object arrays (from save file)
void user_object::load_arrays(std::map<int32_t,ZScriptArray>& arrs)
{
	for(auto it = arrs.begin(); it != arrs.end(); ++it)
	{
		auto ind = it->first;
		objectRAM[ind] = it->second;
	}
}
//Save object arrays (to save file)
void user_object::save_arrays(std::map<int32_t,ZScriptArray>& arrs)
{
	if(data.size() > owned_vars) //owns arrays!
	{
		for(auto ind = owned_vars; ind < data.size(); ++ind)
		{
			auto arrptr = (data.at(ind)/-10000);
			if(arrptr > 0)
			{
				arrs[arrptr] = objectRAM.find(arrptr)->second;
			}
		}
	}
}

void user_object::clear_nodestruct()
{
	if (reserved)
		user_object_freed(this);
	disown();
	if(data.size() > owned_vars) //owns arrays!
	{
		for(auto ind = owned_vars; ind < data.size(); ++ind)
		{
			auto arrptr = data.at(ind)/10000;
			destroy_object_arr(arrptr);
		}
	}
	data.clear();
	reserved = false;
	owned_vars = 0;
	destruct.clear();
}
void user_object::clear()
{
	destruct.execute();
	clear_nodestruct();
}


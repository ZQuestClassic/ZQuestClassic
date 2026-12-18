#include "zc/scripting/types/stack.h"

#include "base/check.h"
#include "components/zasm/defines.h"
#include "core/zdefs.h"
#include "zc/ffscript.h"
#include "zc/scripting/script_object.h"
#include "zc/scripting/zasm_check.h"

#include <optional>

extern refInfo *ri;
extern int32_t sarg1;
extern int32_t sarg2;
extern int32_t sarg3;

UserDataContainer<user_stack, MAX_USER_STACKS> user_stacks = {script_object_type::stack, "stack"};

user_stack *checkStack(uint32_t id, bool skipError)
{
	return user_stacks.check(id, skipError);
}

bool register_existing_user_stack(user_stack* stack)
{
	return user_stacks.register_existing(stack);
}

std::vector<user_stack*> get_user_stacks()
{
	std::vector<user_stack*> result;
	for (auto id : script_object_ids_by_type[user_stacks.type])
	{
		result.push_back(&user_stacks[id]);
	}
	return result;
}

int32_t stack_get_register(int32_t reg)
{
	int32_t ret = 0;
	user_stack* st = checkStack(GET_REF(stackref), true);

	switch (reg)
	{
		case STACKFULL:
		{
			if (st)
			{
				ret = st->full() ? 10000L : 0L;
			}
			else ret = -10000L;
			break;
		}
		case STACKSIZE:
		{
			if (st)
			{
				ret = st->size(); //NOT *10000
			}
			else ret = -10000L;
			break;
		}

		default:
			ZASM_NOTREACHED();
	}

	return ret;
}

void stack_set_register([[maybe_unused]] int32_t reg, [[maybe_unused]] int32_t value)
{
	ZASM_NOTREACHED();
}

std::optional<int32_t> stack_run_command(word command)
{
	extern ScriptType curScriptType;
	extern int32_t curScriptIndex;

	ScriptType type = curScriptType;
	int32_t i = curScriptIndex;

	switch (command)
	{
		//Stack
		case STACKFREE:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				free_script_object(st->id);
			}
			break;
		}

		case STACKOWN:
		{
			if(user_stack* st = checkStack(GET_REF(stackref)))
			{
				own_script_object(st, type, i);
			}
			break;
		}

		case STACKCLEAR:
		{
			if(user_stack* st = checkStack(GET_REF(stackref)))
			{
				std::vector<uint32_t> ids;
				st->get_retained_ids(ids);
				// Empty the stack before releasing: a release can run a ZScript
				// destructor that touches this same stack, and it must not see (and
				// re-release) the entries this snapshot already accounts for.
				st->clearStack();
				for (uint32_t id : ids)
					script_object_ref_dec(id);
			}
			break;
		}

		case STACKGET:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				int32_t indx = get_register(sarg1); //NOT /10000
				set_register(sarg1, st->get(indx)); //NOT *10000
			}
			else set_register(sarg1, 0L);
			break;
		}

		case STACKSET:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				int32_t indx = get_register(sarg1); //NOT /10000
				int32_t val = get_register(sarg2); //NOT /10000
				// The compiler provides the written value's object type, so stacks can
				// retain objects. Old quests always serialized 0 (none) here.
				auto type = get_object_type_from_sarg(sarg3);
				bool old_is_object = st->holds_object(indx);
				int32_t old_val = st->get(indx);
				if (st->set(indx, val, type)) //NOT *10000
				{
					// Increase, then decrease, to handle self-assignment of a last reference.
					if (type != script_object_type::none)
						script_object_ref_inc(val);
					if (old_is_object)
						script_object_ref_dec(old_val);
				}
			}
			break;
		}

		case STACKPOPBACK:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				bool was_object = st->holds_object(st->size() - 1);
				int32_t val = st->pop_back();
				// Transfer the stack's reference to the autorelease pool, so that popping
				// the last reference doesn't return an already-deleted object.
				if (was_object)
					script_object_transfer_ref_to_autorelease_pool(val);
				set_register(sarg1, val); //NOT *10000
			}
			else set_register(sarg1, 0L);
			break;
		}

		case STACKPOPFRONT:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				bool was_object = st->holds_object(0);
				int32_t val = st->pop_front();
				// See STACKPOPBACK.
				if (was_object)
					script_object_transfer_ref_to_autorelease_pool(val);
				set_register(sarg1, val); //NOT *10000
			}
			else set_register(sarg1, 0L);
			break;
		}

		case STACKPEEKBACK:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				set_register(sarg1, st->peek_back()); //NOT *10000
			}
			else set_register(sarg1, 0L);
			break;
		}

		case STACKPEEKFRONT:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				set_register(sarg1, st->peek_front()); //NOT *10000
			}
			else set_register(sarg1, 0L);
			break;
		}

		case STACKPUSHBACK:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				int32_t val = get_register(sarg1); //NOT /10000
				// See STACKSET.
				auto type = get_object_type_from_sarg(sarg2);
				if (st->push_back(val, type) && type != script_object_type::none)
					script_object_ref_inc(val);
			}
			break;
		}

		case STACKPUSHFRONT:
		{
			if(user_stack* st = checkStack(GET_REF(stackref), true))
			{
				int32_t val = get_register(sarg1); //NOT /10000
				// See STACKSET.
				auto type = get_object_type_from_sarg(sarg2);
				if (st->push_front(val, type) && type != script_object_type::none)
					script_object_ref_inc(val);
			}
			break;
		}

		default: return std::nullopt;
	}

	return RUNSCRIPT_OK;
}

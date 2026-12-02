#pragma once

#include "base/ints.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#define NUM_ZS_ARGS 3
// One ZASM instruction. A string or array it carries (its literal) is held by its zasm_script.
struct ffscript
{
	word command;
	// 1 + the index of this instruction's literal in its script's zasm_literals, or 0 if it has
	// none.
	uint16_t literal;
	int32_t arg1, arg2, arg3;

	ffscript() : command(0xFFFF), literal(0), arg1(0), arg2(0), arg3(0) {}
	ffscript(word command, int32_t arg1 = 0, int32_t arg2 = 0, int32_t arg3 = 0)
		: command(command), literal(0), arg1(arg1), arg2(arg2), arg3(arg3)
	{}
};
// Quests have many millions of instructions.
static_assert(sizeof(ffscript) == 16);

// A string or array of values an instruction carries, like the string a WRITEPODSTRING writes or
// the table of a GOTOTABLE. Which one a command uses is its arr_type (see script_command), but the
// qst format allows both on any instruction.
//
// Not having a string (or array) is different from having an empty one: WRITEPODSTRING does nothing
// without a string, but with "" it writes a terminator. ZASM text keeps the difference (nothing is
// printed for a missing one), the qst format does not (both save as length 0 and load as missing).
struct zasm_literal
{
	std::optional<std::string> str;
	std::optional<std::vector<int32_t>> vec;

	// True if there is neither a string nor an array.
	bool unset() const
	{
		return !str && !vec;
	}
	bool operator==(const zasm_literal&) const = default;
};

// The literals of a script's instructions, which refer to them by index (ffscript::literal).
//
// Not thread safe, except that literals may be read while another thread adds one, as long as
// that doesn't grow the capacity (see reserve).
class zasm_literals
{
public:
	// ffscript::literal is 16 bits, and 0 means no literal.
	static constexpr size_t max_size = UINT16_MAX;

	// Returns the value of ffscript::literal for an instruction with this literal, or 0 if there
	// are already max_size literals.
	uint16_t add(zasm_literal literal)
	{
		if (literals.size() >= max_size)
			return 0;
		literals.push_back(std::move(literal));
		return (uint16_t)literals.size();
	}

	// Sets the literal of `op`, unless it is unset (then `op` gets none). Returns false if there
	// are already max_size literals.
	bool set(ffscript& op, zasm_literal literal)
	{
		op.literal = 0;
		if (literal.unset())
			return true;
		op.literal = add(std::move(literal));
		return op.literal != 0;
	}

	const zasm_literal* get(const ffscript& op) const
	{
		return op.literal ? &literals[op.literal - 1] : nullptr;
	}
	const std::string* str(const ffscript& op) const
	{
		auto literal = get(op);
		return literal && literal->str ? &*literal->str : nullptr;
	}
	const std::vector<int32_t>* vec(const ffscript& op) const
	{
		auto literal = get(op);
		return literal && literal->vec ? &*literal->vec : nullptr;
	}

	size_t size() const
	{
		return literals.size();
	}
	size_t capacity() const
	{
		return literals.capacity();
	}
	void reserve(size_t size)
	{
		literals.reserve(size);
	}

private:
	std::vector<zasm_literal> literals;
};

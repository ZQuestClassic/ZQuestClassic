// Tests for scalar scripting registers that current ZScript can no longer reach
// (they have no binding anymore, or are read-only now), but scripts compiled by
// older versions still use.
// The ones ZScript can reach are covered by auto script tests (tests/scripts/auto).
// Registers that need an enemy can't be tested here, since constructing one needs a
// loaded quest.
//
// Run with `zplayer -test-zc <tests dir>`.

#include "components/zasm/defines.h"
#include "core/zdefs.h"
#include "test_runner/test_runner.h"
#include "zc/ffscript.h"
#include "zc/scripting/types/npcdata.h"
#include <fmt/format.h>
#include <string>
#include <vector>

extern refInfo *ri;

namespace {

struct Checker
{
	TestResults tr{};
	std::vector<std::string> failures;

	template <typename T>
	void expect_eq(T actual, T expected, const char* what)
	{
		tr.total++;
		if (actual != expected)
		{
			tr.failed++;
			failures.push_back(fmt::format("{}: expected {} but got {}", what, expected, actual));
		}
	}
};

// NPCDATAFLAGS1/NPCDATAFLAGS2 are the low/high 32 bits of guydata::flags.
void test_npcdata_flags(Checker& c)
{
	const int id = 1;
	auto old_flags = guysbuf[id].flags;
	ri->npcdataref() = id;

	guysbuf[id].flags = guy_flags(0x0000000500000003ULL);
	npcdata_set_register(NPCDATAFLAGS2, 7 * 10000);
	c.expect_eq<uint64_t>(guysbuf[id].flags, 0x0000000700000003ULL, "npcdata Flags2 setter");
	npcdata_set_register(NPCDATAFLAGS1, 9 * 10000);
	c.expect_eq<uint64_t>(guysbuf[id].flags, 0x0000000700000009ULL, "npcdata Flags setter");
	c.expect_eq(npcdata_get_register(NPCDATAFLAGS1), 9 * 10000, "npcdata Flags getter");
	c.expect_eq(npcdata_get_register(NPCDATAFLAGS2), 7 * 10000, "npcdata Flags2 getter");

	guysbuf[id].flags = old_flags;
}

} // end namespace

TestResults test_scalar_registers([[maybe_unused]] bool verbose)
{
	Checker c;

	refInfo test_ri{};
	refInfo* old_ri = ri;
	ri = &test_ri;

	test_npcdata_flags(c);

	ri = old_ri;

	for (auto& failure : c.failures)
		fmt::println("{}", failure);
	return c.tr;
}

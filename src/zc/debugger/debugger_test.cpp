#include "core/qst.h"
#include "base/general.h"
#include "base/util.h"
#include "base/zapp.h"
#include "test_runner/assert.h"
#include "test_runner/test_runner.h"
#include "components/zasm/debug_data.h"
#include "zc/debugger/debugger.h"
#include "zc/replay.h"
#include "zc/zelda.h"
#include <cstring>
#include <coroutine>
#include <exception>
#include <functional>

using namespace std::literals::string_literals;

std::function<void()> test_update;

struct TestTask;

struct TestTaskPromise
{
	// The task that this one is awaiting, if any.
	std::coroutine_handle<TestTaskPromise> nested_task = nullptr;
	std::string failure_message;
	bool has_failed = false;

	TestTask get_return_object();

	std::suspend_always initial_suspend() { return {}; }
	std::suspend_always final_suspend() noexcept { return {}; }
	void return_void() {}

	// A failed assertion throws. Record it, rather than letting it escape the coroutine (which
	// terminates the process).
	void unhandled_exception()
	{
		has_failed = true;
		try
		{
			throw;
		}
		catch (const std::exception& e)
		{
			failure_message = e.what();
		}
		catch (...)
		{
			failure_message = "unknown exception";
		}
	}
};

struct TestTask
{
	using promise_type = TestTaskPromise;
	std::coroutine_handle<promise_type> handle;

	TestTask(std::coroutine_handle<promise_type> h) : handle(h) {}

	// Disable copy, allow move (standard for RAII handles)
	TestTask(const TestTask&) = delete;
	TestTask(TestTask&& other) noexcept : handle(other.handle) { other.handle = nullptr; }
	~TestTask() { if (handle) handle.destroy(); }

	// Resumes the innermost task being awaited, then each task whose awaited task is done.
	// Returns false once this task is done.
	bool resume()
	{
		if (!handle || handle.done()) return false;

		resume(handle);
		return !handle.done();
	}

	static void resume(std::coroutine_handle<promise_type> h)
	{
		if (auto& nested_task = h.promise().nested_task)
		{
			resume(nested_task);
			if (!nested_task.done())
				return;

			nested_task = nullptr;
		}

		h.resume();
	}

	bool await_ready() { return !handle || handle.done(); }

	// Starts this task. If that doesn't finish it, the parent waits until it is done.
	bool await_suspend(std::coroutine_handle<promise_type> parent)
	{
		handle.resume();
		if (handle.done())
			return false;

		parent.promise().nested_task = handle;
		return true;
	}

	// A failure in the awaited task fails the task awaiting it.
	void await_resume()
	{
		if (handle && handle.promise().has_failed)
			throw std::runtime_error(handle.promise().failure_message);
	}
};

// Implement deferred definition
inline TestTask TestTaskPromise::get_return_object() {
	return {std::coroutine_handle<TestTaskPromise>::from_promise(*this)};
}

// Awaiting this returns control to the game loop until the next frame.
struct NextFrame
{
	bool await_ready() { return false; }
	void await_suspend(std::coroutine_handle<>) {}
	void await_resume() {}
};

TestTask WaitFor(std::function<bool()> condition)
{
	while (!condition())
		co_await NextFrame{};
}

// The test can start during the title screen (e.g. when the build folder has existing saves), before
// the quest and its debug data have loaded.
TestTask WaitForQuest()
{
	co_await WaitFor([]{ return zasm_debug_data.exists(); });
}

TestTask WaitForPause(Debugger* debugger)
{
	while (debugger->state != Debugger::State::Paused)
		co_await NextFrame{};
}

TestTask PlayAndWaitForPause(Debugger* debugger)
{
	debugger->SetState(Debugger::State::Playing);
	co_await WaitForPause(debugger);
}

TestTask StepOver(Debugger* debugger)
{
	debugger->SetState(Debugger::State::StepOver);
	co_await WaitForPause(debugger);
}

TestTask StepInto(Debugger* debugger)
{
	debugger->SetState(Debugger::State::StepInto);
	co_await WaitForPause(debugger);
}

// Finds the first line in a source file that contains `content`.
static std::pair<const SourceFile*, int> find_source_line(std::string path, std::string content)
{
	const SourceFile* source_file = nullptr;
	for (auto& file : zasm_debug_data.source_files)
	{
		if (file.path.ends_with(path))
			source_file = &file;
	}

	if (!source_file)
		throw std::runtime_error(fmt::format("Failed to find source file: {}", path));

	auto lines = util::split(source_file->contents, "\n");

	int line = 0;
	for (int i = 0; i < lines.size(); i++)
	{
		if (lines[i].contains(content))
		{
			line = i + 1;
			break;
		}
	}

	if (line == 0)
		throw std::runtime_error(fmt::format("Failed to find content: {}", content));

	return {source_file, line};
}

static void add_breakpoint(Debugger* debugger, std::string path, std::string content)
{
	auto [source_file, line] = find_source_line(path, content);
	auto pcs = zasm_debug_data.resolveAllPcsFromSourceLocation(source_file, line);
	for (pc_t pc : pcs)
		debugger->AddBreakpoint(source_file, line, pc);
	debugger->SetSourceFile(source_file);
}

// Plays until reaching the line in a source file that contains `content`. Replaces all breakpoints.
static TestTask PlayTo(Debugger* debugger, std::string path, std::string content)
{
	debugger->RemoveBreakpoints();
	add_breakpoint(debugger, path, content);
	co_await PlayAndWaitForPause(debugger);
	debugger->RemoveBreakpoints();
}

static void select_script(Debugger* debugger, std::string name)
{
	for (int i = 0; i < debugger->active_scripts.size(); i++)
	{
		auto& active_script = debugger->active_scripts[i];
		if (active_script.name == name)
		{
			debugger->SetSelectedScriptIndex(i);
			return;
		}
	}

	throw std::runtime_error(fmt::format("Failed to select script: {}", name));
}

static void verify_variable(Debugger* debugger, std::string name, std::string expected_value)
{
	Variable* var = nullptr;
	for (auto& g : debugger->variable_groups)
	{
		for (auto& v : g.variables)
		{
			if (v.name == name)
			{
				var = &v;
				goto loopDone;
			}
		}
	}
	loopDone:

	if (!var)
		throw std::runtime_error(fmt::format("Assertion failed: could not find variable: {}", name));

	if (var->value_str != expected_value)
		throw std::runtime_error(fmt::format("Assertion failed: expected `{}` to equal `{}`, but got `{}`", name, expected_value, var->value_str));
}

static void verify_variable_not_present(Debugger* debugger, std::string name)
{
	Variable* var = nullptr;
	for (auto& g : debugger->variable_groups)
	{
		for (auto& v : g.variables)
		{
			if (v.name == name)
			{
				var = &v;
				goto loopDone;
			}
		}
	}
	loopDone:

	if (var)
		throw std::runtime_error(fmt::format("Assertion failed: expected to not find variable: {}", name));
}

static void verify_expression(Debugger* debugger, std::string expression, std::string expected_value)
{
	auto value = debugger->Evaluate(expression, false);
	if (!value)
		throw std::runtime_error(fmt::format("Assertion failed: `{}` is invalid. Error: {}", expression, value.error()));

	std::string actual = debugger->ValueToStringFull(*value);
	if (actual != expected_value)
		throw std::runtime_error(fmt::format("Assertion failed: expected `{}` to evaluate to `{}`, but got `{}`", expression, expected_value, actual));
}

// Verifies the debugger is paused in `script_name`, on the line in debugger.zs that contains `content`.
static void verify_paused_at(Debugger* debugger, std::string script_name, std::string content)
{
	assertTrue(debugger->selected_script != nullptr);
	assertEqual(debugger->selected_script->name, fmt::format("*{} (GENERIC)", script_name));
	auto [source_file, line] = find_source_line("debugger.zs", content);
	auto& frame = debugger->current_stack_trace->frames.front();
	assertTrue(frame.source_file == source_file);
	assertEqual(frame.line, line);
}

static void verify_expression_invalid(Debugger* debugger, std::string expression, std::string expected_error)
{
	auto value = debugger->Evaluate(expression, false);
	if (value)
	{
		std::string actual = debugger->ValueToStringFull(*value);
		throw std::runtime_error(fmt::format("Assertion failed: expected `{}` to be invalid, but got '{}'", expression, actual));
	}

	std::string actual = value.error();
	if (actual != expected_error)
		throw std::runtime_error(fmt::format("Assertion failed: expected `{}` to error with `{}`, but got `{}`", expression, expected_error, actual));
}

// Hovers over the first character of `target` in `line`. `expected` is empty if that shows nothing.
static void verify_hover(Debugger* debugger, std::string line, std::string target, std::string expected)
{
	auto variable = debugger->GetHoveredVariable(line, line.find(target));
	std::string actual = variable ? fmt::format("{} = {}", variable->name, variable->value_str) : "";
	if (actual != expected)
		throw std::runtime_error(fmt::format("Assertion failed: expected hovering over `{}` in `{}` to show `{}`, but got `{}`", target, line, expected, actual));
}

static TestTask run_maths_replay_save_breakpoints_coroutine()
{
	auto* debugger = zscript_debugger_open();
	co_await WaitForQuest();

	// Pause on first line.
	debugger->RemoveBreakpoints();
	add_breakpoint(debugger, "maths.zs", "bool firstTime = true;");

	// Also save a function-call watch. The next test loads it at startup, and the
	// GUI evaluates it during the opening frames - before any script has started,
	// when there is no zasm program to execute. This used to crash.
	debugger->RemoveWatches();
	debugger->AddWatchExpression("DebugAdd(1, 2)");

	co_await WaitForPause(debugger);

	zscript_debugger_close();
}

static TestTask run_maths_replay_coroutine()
{
	auto* debugger = zscript_debugger_open();
	co_await WaitForQuest();

	// Should pause on first line from the last test, which saved breakpoints.
	assertSize(debugger->breakpoints, 1);

	// The function-call watch saved by the last test survived the round trip. Keep
	// it while the opening frames play out: the GUI evaluates it before any script
	// has started, when there is no zasm program to execute - this used to crash.
	assertSize(debugger->watches, 1);
	assertEqual(debugger->watches[0].expression, "DebugAdd(1, 2)"s);

	co_await WaitForPause(debugger);

	debugger->RemoveWatches();

	verify_variable(debugger, "firstTime", "false"); // Not initialized yet.
	verify_variable(debugger, "x", "0.0000");
	verify_expression(debugger, "firstTime", "false");

	co_await StepOver(debugger);

	verify_variable(debugger, "firstTime", "true");
	verify_variable(debugger, "x", "0.0000");

	// Pause within for-loop.
	add_breakpoint(debugger, "maths.zs", "doMaths(firstTime, i);");
	co_await PlayAndWaitForPause(debugger);

	verify_variable(debugger, "i", "-10.0000");
	verify_variable(debugger, "firstTime", "true");

	co_await PlayAndWaitForPause(debugger);

	verify_variable(debugger, "i", "-9.0000");
	verify_variable(debugger, "firstTime", "true");

	co_await StepInto(debugger);

	verify_variable(debugger, "i", "-9.0000");
	verify_variable(debugger, "firstTime", "true");

	// Pause in maybePrint.
	co_await PlayTo(debugger, "maths.zs", "if (doPrint)");

	verify_variable(debugger, "doPrint", "true");
	verify_variable(debugger, "str", "\"maths for: %d\\n\"");
	verify_variable(debugger, "value", "-9.0000");
	verify_variable_not_present(debugger, "v");

	co_await StepOver(debugger);
	co_await StepOver(debugger);

	verify_variable(debugger, "doPrint", "true");
	verify_variable(debugger, "str", "\"maths for: %d\\n\"");
	verify_variable(debugger, "value", "-9.0000");
	verify_variable(debugger, "v", "-9.0000");
	verify_expression(debugger, "str", "\"maths for: %d\\n\"");

	// Pause on Waitframe.
	debugger->RemoveBreakpoints();
	add_breakpoint(debugger, "maths.zs", "Waitframe();");
	co_await PlayAndWaitForPause(debugger);

	verify_variable_not_present(debugger, "i");
	verify_variable(debugger, "firstTime", "true");
	co_await PlayAndWaitForPause(debugger);

	verify_variable(debugger, "firstTime", "false");

	debugger->breakpoints.clear();
	debugger->SetState(Debugger::State::Playing);
}

static TestTask run_value_change_breakpoints_replay_coroutine()
{
	auto* debugger = zscript_debugger_open();
	co_await WaitForQuest();

	// Pause within the first for-loop iteration, where `firstTime` is true.
	co_await PlayTo(debugger, "maths.zs", "doMaths(firstTime, i);");

	debugger->AddValueChangeBreakpoint("firstTime");

	// Round-trips through the config file.
	debugger->Save();
	debugger->RemoveBreakpoints();
	assertSize(debugger->value_breakpoints, 0);
	debugger->Load();
	assertSize(debugger->value_breakpoints, 1);
	assertEqual(debugger->value_breakpoints[0].expression, "firstTime"s);
	assertTrue(debugger->value_breakpoints[0].enabled);
	assertTrue(debugger->value_breakpoints[0].parsed_expression != nullptr);

	// Watches also round-trip, including expressions that contain commas.
	debugger->RemoveWatches();
	debugger->AddWatchExpression("firstTime");
	debugger->AddWatchExpression("DebugAdd(1, 2)");
	debugger->Save();
	debugger->RemoveWatches();
	assertSize(debugger->watches, 0);
	debugger->Load();
	assertSize(debugger->watches, 2);
	assertEqual(debugger->watches[0].expression, "firstTime"s);
	assertEqual(debugger->watches[1].expression, "DebugAdd(1, 2)"s);
	debugger->RemoveWatches();

	// A second breakpoint that changes on the same instruction as the first.
	debugger->AddValueChangeBreakpoint("!firstTime");

	// Pauses when `firstTime = false;` runs after the first Waitframe. Until then the value is
	// read many times without pausing, including in scopes where the expression does not resolve
	// (which is ignored). Both breakpoints changed on that instruction, so both get hit values.
	co_await PlayAndWaitForPause(debugger);
	assertEqual(debugger->value_breakpoints[0].hit_value_display, "false"s);
	assertEqual(debugger->value_breakpoints[0].hit_value_prev_display, "true"s);
	assertEqual(debugger->value_breakpoints[1].hit_value_display, "true"s);
	assertEqual(debugger->value_breakpoints[1].hit_value_prev_display, "false"s);
	verify_variable(debugger, "firstTime", "false");

	// The hit label clears on resume. `firstTime` is written every loop from now on but never
	// changes value again, so the value breakpoint stays quiet; pause via a normal breakpoint.
	// Also watch an array - those compare on their serialized contents.
	add_breakpoint(debugger, "maths.zs", "Waitframe();");
	debugger->AddValueChangeBreakpoint("Hero->Steps");
	assertSize(debugger->value_breakpoints, 3);
	co_await PlayAndWaitForPause(debugger);
	assertEqual(debugger->value_breakpoints[0].hit_value_display, ""s);
	assertEqual(debugger->value_breakpoints[0].hit_value_prev_display, ""s);
	assertEqual(debugger->value_breakpoints[1].hit_value_display, ""s);
	assertEqual(debugger->value_breakpoints[2].hit_value_display, ""s);
	verify_variable(debugger, "firstTime", "false");

	// Modify an array element while paused; the change is detected on resume.
	verify_expression(debugger, "Hero->Steps[0] = 3", "3.0000");
	co_await PlayAndWaitForPause(debugger);
	assertEqual(debugger->value_breakpoints[2].hit_value_display,
		"{3.0000, 1.0000, 2.0000, 1.0000, 1.0000, 2.0000, 1.0000, 1.0000}"s);
	assertEqual(debugger->value_breakpoints[2].hit_value_prev_display,
		"{1.0000, 1.0000, 2.0000, 1.0000, 1.0000, 2.0000, 1.0000, 1.0000}"s);

	// Hero state persists in-process across tests - restore it.
	verify_expression(debugger, "Hero->Steps[0] = 1", "1.0000");

	// Editing a breakpoint reparses the expression and clears its remembered state.
	debugger->EditValueChangeBreakpoint("Hero->Steps", "Hero->Steps[0]");
	assertEqual(debugger->value_breakpoints[2].expression, "Hero->Steps[0]"s);
	assertTrue(debugger->value_breakpoints[2].parsed_expression != nullptr);
	assertTrue(!debugger->value_breakpoints[2].last_value.has_value());
	assertTrue(!debugger->value_breakpoints[2].last_value_serialized.has_value());
	assertEqual(debugger->value_breakpoints[2].last_value_display, ""s);
	assertEqual(debugger->value_breakpoints[2].hit_value_display, ""s);
	assertEqual(debugger->value_breakpoints[2].hit_value_prev_display, ""s);

	debugger->RemoveBreakpoints();
	debugger->SetState(Debugger::State::Playing);
}

static TestTask run_scopes_replay_coroutine()
{
	auto* debugger = zscript_debugger_open();
	co_await WaitForQuest();

	// Script-instance reads with no script selected must be safe - watches evaluate
	// even when the game is paused outside the debugger, with no script executing.
	{
		auto* prev = debugger->vm.current_data;
		debugger->vm.current_data = nullptr;
		assertEqual(debugger->vm.readScript(0), 0);
		DebugSymbol symbol{.storage = LOC_SCRIPT_INSTANCE};
		assertTrue(!debugger->vm.writeVariable(&symbol, {}));
		debugger->vm.current_data = prev;
	}

	debugger->RemoveBreakpoints();
	add_breakpoint(debugger, "scopes.zs", "// end of B_fn");
	co_await PlayAndWaitForPause(debugger);

	verify_expression(debugger, "GLOBAL_VAR", "3.0000");

	// Removing a watch refreshes the watch rows, which the GUI pairs with watches by index.
	debugger->RemoveWatches();
	debugger->AddWatchExpression("GLOBAL_VAR");
	debugger->AddWatchExpression("CONST_GLOBAL_VAR");
	co_await NextFrame{};
	assertSize(debugger->watch_variables, 2);
	debugger->RemoveWatch(0);
	co_await NextFrame{};
	assertSize(debugger->watch_variables, 1);
	assertEqual(debugger->watch_variables[0].name, "CONST_GLOBAL_VAR"s);
	debugger->RemoveWatches();

	// Enabling/disabling all breakpoints includes value-change breakpoints.
	debugger->AddValueChangeBreakpoint("GLOBAL_VAR");
	debugger->SetAllBreakpointsEnabled(false);
	assertTrue(!debugger->value_breakpoints[0].enabled);
	assertTrue(!debugger->breakpoints[0].enabled);
	debugger->SetAllBreakpointsEnabled(true);
	assertTrue(debugger->value_breakpoints[0].enabled);
	assertTrue(debugger->breakpoints[0].enabled);

	// Pause within first call to `new A::CL()`
	debugger->RemoveBreakpoints();
	// On the way there Test::AssertEqual is called many times, with a different `expected` each
	// time. Each call has its own, so none of that is a change to it and this never pauses.
	debugger->AddValueChangeBreakpoint("expected");
	add_breakpoint(debugger, "scopes.zs", "d->dosomething()");
	co_await PlayAndWaitForPause(debugger);

	verify_expression(debugger, "d", "DataBag {var1 = 1.0000, var2 = 2.0000}");
	verify_expression(debugger, "d->var1", "1.0000");
	verify_expression(debugger, "d->var2", "2.0000");

	co_await PlayTo(debugger, "scopes.zs", "// end of DataBag::dosomething");

	verify_expression(debugger, "this->var1", "1.0000");
	verify_expression(debugger, "this->var2", "2.0000");
	verify_expression(debugger, "var1", "1.0000");
	verify_expression(debugger, "var2", "2.0000");
	verify_expression(debugger, "v1", "1.0000");
	verify_expression(debugger, "v2", "2.0000");

	verify_expression(debugger, "var1 = 1337", "1337.0000");
	verify_expression(debugger, "var1", "1337.0000");
	verify_expression_invalid(debugger, "this = NULL", "Cannot assign to const variable: this");

	// Select second-top frame, then evaluate.
	debugger->SetSelectedStackFrameIndex(1);
	verify_expression(debugger, "this", "CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}");
	verify_expression(debugger, "A_var", "11.0000");
	verify_expression(debugger, "d->var1", "1337.0000");

	co_await PlayTo(debugger, "scopes.zs", "// end of CL ctor");

	verify_variable(debugger, "A_var", "11.0000");
	verify_variable(debugger, "this_ptr", "CL");
	verify_variable(debugger, "ptr", "CL");
	verify_variable(debugger, "CONST_GLOBAL_VAR", "1.0000");
	verify_variable_not_present(debugger, "this"); // hidden
	verify_expression(debugger, "ptr->arr", "{0.0000, 1.0000, 2.0000}");
	verify_expression(debugger, "ptr->arr_untyped", "{0, 10000, CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = ..., this_ptr = ...}}");
	verify_expression(debugger, "ptr", "CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}");
	verify_expression(debugger, "this->A_var", "11.0000");
	verify_expression(debugger, "this->this_ptr", "CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}");
	verify_expression(debugger, "CONST_GLOBAL_VAR", "1.0000");
	verify_expression(debugger, "Screen->Music", "null (-1)");
	verify_expression(debugger, "Audio->PanStyle", "1.0000");

	// 1-indexed internal arrays.
	verify_expression(debugger, "Screen->LayerOpacity[6] = 100", "100.0000");
	verify_expression(debugger, "Screen->LayerOpacity", "{255.0000, 255.0000, 255.0000, 255.0000, 255.0000, 100.0000}");
	verify_expression(debugger, "Screen->LayerOpacity[6]", "100.0000");
	verify_expression(debugger, "Screen->LayerOpacity[-1]", "100.0000");
	verify_expression(debugger, "Screen->LayerOpacity[-6]", "255.0000");
	verify_expression_invalid(debugger, "Screen->LayerOpacity[0]", "Invalid index for array");
	verify_expression_invalid(debugger, "Screen->LayerOpacity[7]", "Invalid index for array");
	verify_expression(debugger, "Screen->LayerOpacity[6] = 255", "255.0000");
	// Their elements are named by the index scripts use, as watches evaluate the name.
	{
		debugger->RemoveWatches();
		debugger->AddWatchExpression("Screen->LayerOpacity");
		debugger->UpdateVariables();
		assertSize(debugger->watch_variables, 1);
		Variable& var = debugger->watch_variables[0];
		debugger->FetchChildren(var);
		assertSize(var.children, 6);
		assertEqual(var.children[0].name, "[1]"s);
		assertEqual(var.children[5].name, "[6]"s);
		debugger->RemoveWatches();
	}
	verify_expression(debugger, "Screen->LoadFFC(2)->Data = 5", "5.0000");
	verify_expression(debugger, "Game->LoadTempScreen(0)->FFCData", "{0.0000, 5.0000}");
	verify_expression(debugger, "Game->LoadTempScreen(0)->FFCData[2]", "5.0000");
	verify_expression(debugger, "Game->LoadTempScreen(0)->FFCData[-1]", "5.0000");
	verify_expression_invalid(debugger, "Game->LoadTempScreen(0)->FFCData[0]", "Invalid index for array");
	verify_expression(debugger, "Game->LoadTempScreen(0)->FFCData[2] = 7", "7.0000");
	verify_expression(debugger, "Screen->LoadFFC(2)->Data", "7.0000");
	verify_expression(debugger, "Screen->LoadFFC(2)->Data = 0", "0.0000");

	// Select a different script.
	debugger->SetSelectedScriptIndex(0);
	select_script(debugger, "TestRunner (DMAP)");
	verify_expression(debugger, "name", "\"scopes\"");
	select_script(debugger, "*scopes (GENERIC)");
	verify_expression_invalid(debugger, "name", "Unknown variable: name");
	select_script(debugger, "TestRunner (DMAP)");

	co_await PlayTo(debugger, "scopes.zs", "template_fn(1337, 1337)");
	co_await StepInto(debugger);
	co_await StepOver(debugger);
	co_await StepOver(debugger);
	co_await StepOver(debugger);

	verify_variable(debugger, "double_arr", "Array[1]");
	verify_expression(debugger, "double_arr", "{{1337.0000}}");

	add_breakpoint(debugger, "scopes.zs", "template_fn(\"hello\", 1337)");
	co_await PlayAndWaitForPause(debugger);
	co_await StepInto(debugger);
	co_await StepOver(debugger);
	co_await StepOver(debugger);
	co_await StepOver(debugger);

	verify_variable(debugger, "double_arr", "Array[1]");
	verify_expression(debugger, "double_arr", "{{\"hello\"}}");

	add_breakpoint(debugger, "scopes.zs", "// end of trace_all_2");
	co_await PlayAndWaitForPause(debugger);

	verify_variable(debugger, "a", "Array[3]");
	verify_expression(debugger, "a", "{1.0000, 2.0000, 3.0000}");

	co_await PlayTo(debugger, "scopes.zs", "// end of DebugArrays");

	verify_variable(debugger, "arr1", "Array[2]");
	verify_variable(debugger, "arr2", "Array[2]");
	verify_variable(debugger, "arr3", "Array[8]");
	verify_variable(debugger, "arr4", "Array[8]");
	verify_variable(debugger, "arr5", "Array[2]");
	verify_variable(debugger, "arr6", "Array[4]");
	verify_variable(debugger, "arr7", "Array[2]");

	verify_expression(debugger, "arr1", "{1.0000, 2.0000}");
	verify_expression(debugger, "arr2", "{1.0000, 2.0000}");
	verify_expression(debugger, "arr3", "{1.0000, 1.0000, 2.0000, 1.0000, 1.0000, 2.0000, 1.0000, 1.0000}");
	verify_expression(debugger, "arr4", "{true, true, true, true, true, true, true, true}");
	verify_expression(debugger, "arr5", "{CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}, null}");
	verify_expression(debugger, "arr6", "{CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}, 1230000, {10000, 20000}, bitmap {Height = 32.0000, Width = 32.0000}}");
	verify_expression(debugger, "arr7", "{1.0000, 2.0000}");
	verify_expression(debugger, "Hero->Steps", "{1.0000, 1.0000, 2.0000, 1.0000, 1.0000, 2.0000, 1.0000, 1.0000}");

	verify_expression(debugger, "arr1[0]", "1.0000");
	verify_expression(debugger, "arr1[1]", "2.0000");
	verify_expression(debugger, "arr2[0]", "1.0000");
	verify_expression(debugger, "arr3[0]", "1.0000");
	verify_expression(debugger, "arr4[0]", "true");
	verify_expression(debugger, "arr5[0]", "CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}");
	verify_expression(debugger, "arr6[0]", "CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}");
	verify_expression(debugger, "arr7[0]", "1.0000");
	verify_expression(debugger, "Hero->Steps[0]", "1.0000");

	verify_expression(debugger, "arr1[-1]", "2.0000");
	verify_expression(debugger, "arr1[-2]", "1.0000");
	verify_expression_invalid(debugger, "arr1[-3]", "Invalid index for array");
	verify_expression_invalid(debugger, "arr1[2]", "Invalid index for array");
	verify_expression(debugger, "Hero->Steps[-3]", "2.0000");
	verify_expression_invalid(debugger, "Hero->Steps[-9]", "Invalid index for array");
	verify_expression(debugger, "arr1[1 + 0]", "2.0000");
	verify_expression(debugger, "arr1[0L]", "1.0000");
	verify_expression(debugger, "arr1[0 + 1L]", "1.0000"); // still index 0
	verify_expression(debugger, "arr1[1L]", "1.0000"); // 1 / 10000 = index 0
	verify_expression(debugger, "arr1[10000L]", "2.0000"); // index 1

	verify_expression(debugger, "arr6[0]->A_var", "11.0000");
	verify_expression(debugger, "arr6[0]->arr", "{0.0000, 1.0000, 2.0000}");
	verify_expression(debugger, "arr6[0]->arr[1]", "1.0000");
	verify_expression(debugger, "arr6[0]->arr_untyped", "{0, 10000, CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = ..., this_ptr = ...}}");
	verify_expression(debugger, "arr6[0]->arr_untyped[1]", "10000");
	// Untyped values are fixed-point, same as an int.
	verify_expression(debugger, "arr6[0]->arr_untyped[1] * arr6[0]->arr_untyped[1]", "1.0000");
	verify_expression(debugger, "~arr6[0]->arr_untyped[1]", "-20000");
	verify_expression(debugger, "arr6[0]->arr_untyped[2]", "CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}");

	verify_expression(debugger, "arr1[1] = 100", "100.0000");
	verify_expression(debugger, "arr1", "{1.0000, 100.0000}");
	verify_expression(debugger, "arr1[0] = arr1[1] = 101", "101.0000");
	verify_expression(debugger, "arr1", "{101.0000, 101.0000}");
	verify_expression(debugger, "arr3[1] = 100", "100.0000");
	verify_expression(debugger, "arr3[1]", "100.0000");
	verify_expression(debugger, "Hero->Steps[1]", "100.0000");
	verify_expression(debugger, "arr2", "{1.0000, 2.0000}");

	verify_expression(debugger, "RefCount(arr1)", "1L");
	verify_expression(debugger, "RefCount(arr2)", "1L");
	verify_expression(debugger, "arr2 = arr1", "{101.0000, 101.0000}");
	verify_expression(debugger, "arr2", "{101.0000, 101.0000}");
	verify_expression(debugger, "RefCount(arr1)", "2L");

	verify_expression_invalid(debugger, "arr7 = arr2", "Cannot assign to const variable: arr7");

	verify_expression(debugger, "arr5[0]->A_var = 123", "123.0000");
	verify_expression(debugger, "arr5[0]->A_var", "123.0000");
	verify_expression(debugger, "arr5[0]->arr = arr2", "{101.0000, 101.0000}");
	verify_expression(debugger, "arr5[0]->arr", "{101.0000, 101.0000}");
	verify_expression(debugger, "RefCount(arr1)", "3L"); // arr1, arr2, arr5[0]->arr

	verify_expression(debugger, "arr2 = NULL", "0");
	verify_expression(debugger, "RefCount(arr1)", "2L");
	verify_expression(debugger, "arr6[0] = arr1", "{101.0000, 101.0000}");
	verify_expression(debugger, "RefCount(arr1)", "3L");
	verify_expression(debugger, "arr6[0] = NULL", "0");
	verify_expression(debugger, "RefCount(arr1)", "2L");
	// Assigning a variable the object it already solely references must not free the object.
	verify_expression(debugger, "arr5[0]->arr = NULL", "0");
	verify_expression(debugger, "RefCount(arr1)", "1L");
	verify_expression(debugger, "arr1 = arr1", "{101.0000, 101.0000}");
	verify_expression(debugger, "RefCount(arr1)", "1L");

	// Storing a user object in an untyped array retains it.
	verify_expression(debugger, "RefCount(arr5[0])", "4L");
	verify_expression(debugger, "arr6[1] = arr5[0]", "CL {A_var = 123.0000, arr = null (Array), arr_untyped = {0, 10000, ...}, this_ptr = ...}");
	verify_expression(debugger, "RefCount(arr5[0])", "5L");
	verify_expression(debugger, "arr6[1] = 123", "123.0000");
	verify_expression(debugger, "RefCount(arr5[0])", "4L");

	// Only a value that contains itself is cut short with "...". The same array appearing twice
	// is printed twice.
	verify_expression(debugger, "arr6[0] = arr1", "{101.0000, 101.0000}");
	verify_expression(debugger, "arr6[1] = arr1", "{101.0000, 101.0000}");
	verify_expression(debugger, "arr6", "{{1010000, 1010000}, {1010000, 1010000}, {10000, 20000}, bitmap {Height = 32.0000, Width = 32.0000}}");
	verify_expression(debugger, "arr6[0] = NULL", "0");
	verify_expression(debugger, "arr6[1] = 123", "123.0000");
	verify_expression(debugger, "RefCount(arr1)", "1L");

	// A script error raised while evaluating must not pause the debugger, even when breaking on
	// errors: that paused on the evaluation's temporary state, and the pause's own variable reads
	// raised more errors, recursing until the stack overflowed.
	debugger->break_on_error = true;
	(void)debugger->Evaluate("Screen->LoadFFC(1000)->X", false);
	debugger->break_on_error = false;
	assertTrue(debugger->selected_script);
	assertEqual(debugger->selected_script->name, "*scopes (GENERIC)"s);
	assertEqual(debugger->current_stack_trace->frames.front().function_name, "DebugArrays"s);
	verify_expression(debugger, "arr1", "{101.0000, 101.0000}");

	co_await PlayTo(debugger, "scopes.zs", "// end of DebugInternalObjects");

	verify_variable(debugger, "b", "bitmap");

	// Typed stacks (`stack<int>` etc.) record as the plain `stack` class in the
	// debug data, and evaluate like any stack.
	verify_variable(debugger, "stk_i", "stack");
	verify_variable(debugger, "stk_b", "stack");
	verify_variable(debugger, "stk_u", "stack");
	verify_expression(debugger, "stk_i", "stack {Full = false, Size = 1L}");
	verify_expression(debugger, "stk_i->Size", "1L");
	verify_expression(debugger, "stk_b->Full", "false");
	verify_expression(debugger, "RefCount(stk_i)", "1L");

	verify_expression(debugger, "Enum_B", "(Enum) Enum_B");
	verify_expression(debugger, "MIDI_OVERWORLD", "-2.0000"); // anonymous enums are same as constants
	verify_expression(debugger, "BITDX_TRANS", "(BlitModeBitflags) BITDX_TRANS");
	verify_expression(debugger, "BITDX_TRANS | BITDX_PIVOT | BITDX_HFLIP", "(BlitModeBitflags) BITDX_TRANS | BITDX_PIVOT | BITDX_HFLIP");
	// ValueToStringSummary for fixed-point bitflags with unrecognized bits.
	{
		const DebugType* blitflags_type = nullptr;
		for (size_t i = 0; i < zasm_debug_data.scopes.size(); i++)
		{
			if (zasm_debug_data.scopes[i].tag == TAG_ENUM &&
				zasm_debug_data.scopes[i].name == "BlitModeBitflags")
			{
				for (auto& t : zasm_debug_data.types)
				{
					if (t.tag == TYPE_BITFLAGS && t.extra == (int32_t)i)
					{
						blitflags_type = &t;
						break;
					}
				}
				break;
			}
		}
		assertEqual(blitflags_type != nullptr, true);
		// BITDX_TRANS (1 int unit = 10000 raw) | unrecognized bit 0x10 (16 int units = 160000 raw) = 170000 raw.
		DebugValue val{170000, blitflags_type};
		assertEqual(debugger->ValueToStringSummary(val), "(BlitModeBitflags) BITDX_TRANS | 0x10"s);
	}
	// `~` works on the integer part of a bitflags value, like for any int - so it can clear a flag.
	verify_expression(debugger, "(BITDX_TRANS | BITDX_PIVOT) & ~BITDX_PIVOT", "(BlitModeBitflags) BITDX_TRANS");
	verify_expression(debugger, "~~BITDX_TRANS", "(BlitModeBitflags) BITDX_TRANS");
	// Enums are fixed-point values, same as an int.
	verify_expression(debugger, "Enum_B + Enum_B", "2.0000");
	verify_expression(debugger, "Enum_B * Enum_B", "1.0000");
	verify_expression(debugger, "NUM_COMBO_POS", "176.0000");
	verify_expression(debugger, "OP_OPAQUE", "128.0000");

	// Decimal literals, bitwise/modulo on plain values, and trailing-input errors.
	verify_expression(debugger, "1.5 + 1", "2.5000");
	verify_expression(debugger, "6 & 3", "2.0000");
	verify_expression(debugger, "1 | 2", "3.0000");
	verify_expression(debugger, "7 % 3", "1.0000");
	verify_expression(debugger, "7.5 % 2", "1.5000");
	verify_expression(debugger, "!3", "false");
	verify_expression_invalid(debugger, "1 2", "Unexpected input: 2");
	verify_expression(debugger, "Hero->Step", "150.0000");
	verify_expression(debugger, "f->X", "10.0000");
	verify_expression(debugger, "f->EffectWidth", "16.0000");
	verify_expression(debugger, "f->Flags", "{true, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false}");
	verify_expression(debugger, "f->Flags[0]", "true");
	verify_expression(debugger, "n->X", "10.0000");
	verify_expression(debugger, "b", "bitmap {Height = 32.0000, Width = 32.0000}");
	verify_expression(debugger, "b->Width", "32.0000");

	// Members declared const (like most of the engine's arrays) expand like any other.
	{
		debugger->RemoveWatches();
		debugger->AddWatchExpression("Screen");
		debugger->UpdateVariables();
		assertSize(debugger->watch_variables, 1);
		Variable& screen_var = debugger->watch_variables[0];
		debugger->FetchChildren(screen_var);
		auto it = std::ranges::find_if(screen_var.children, [](auto& child){ return child.name == "ComboData"; });
		assertTrue(it != screen_var.children.end());
		assertTrue(zasm_debug_data.getType(it->symbol->type_id)->tag == TYPE_CONST);
		assertTrue(it->is_expandable);
		debugger->FetchChildren(*it);
		assertSize(it->children, 176);
		assertEqual(it->children[0].name, "[0]"s);
		debugger->RemoveWatches();
	}

	// Engine objects in untyped arrays must resolve to their proper debug type.
	verify_expression(debugger, "arr_rng[0]", "randgen {}");

	verify_expression(debugger, "Hero->Step = 100", "100.0000");
	verify_expression(debugger, "Hero->Step", "100.0000");
	verify_expression(debugger, "f->X = 12.0000", "12.0000");
	verify_expression(debugger, "f->X", "12.0000");
	verify_expression(debugger, "GLOBAL_VAR", "1.0000");
	verify_expression(debugger, "GLOBAL_VAR = GLOBAL_VAR + 2", "3.0000");
	verify_expression(debugger, "GLOBAL_VAR", "3.0000");

	// User-defined functions.
	verify_expression_invalid(debugger, "DebugAdd()", "No matching function: DebugAdd"); // not enough parameters
	verify_expression(debugger, "DebugAdd(0)", "10.0000");
	verify_expression(debugger, "DebugAdd(1)", "11.0000");
	verify_expression(debugger, "DebugAdd(1, 1L)", "1.0101"); // a + b + 100L
	verify_expression(debugger, "enum_fn(Enum_B)", "(Enum) Enum_B");
	verify_expression(debugger, "A::DebugAddOne(10)", "11.0000");
	// TODO: optional params are currently not supported.
	// verify_expression(debugger, "A::DebugAddOne()", "2.0000");
	verify_expression(debugger, "DebugFunctionVarargs(1)", "1.0000");
	verify_expression(debugger, "DebugFunctionVarargs(1, 2, 3)", "6.0000");

	// Function calls must not re-enter the debugger GUI, which they did every `hangcount` engine
	// instructions. The GUI rebuilds the file tree whenever it is empty, which reveals a re-entry.
	{
		extern int32_t hangcount;
		debugger->root_node = {};
		// Each call runs well over 32 instructions, so this crosses `hangcount` at least once.
		for (int i = 0; i < hangcount / 32 + 1; i++)
			assertTrue(debugger->Evaluate("DebugFunctionVarargs(1, 2, 3)", true).has_value());
		assertTrue(debugger->root_node.children.empty());
	}

	// A function call must leave the interrupted instruction's operands as they were.
	{
		extern int32_t sarg1, sarg2, sarg3;
		int32_t prev_sarg1 = sarg1, prev_sarg2 = sarg2, prev_sarg3 = sarg3;
		sarg1 = 1111;
		sarg2 = 2222;
		sarg3 = 3333;
		assertTrue(debugger->Evaluate("DebugFunctionVarargs(1, 2, 3)", true).has_value());
		assertEqual(sarg1, 1111);
		assertEqual(sarg2, 2222);
		assertEqual(sarg3, 3333);
		sarg1 = prev_sarg1;
		sarg2 = prev_sarg2;
		sarg3 = prev_sarg3;
	}

	// 'new' expression.
	verify_expression(debugger, "new A::CL()", "CL {A_var = 11.0000, arr = {0.0000, 1.0000, 2.0000}, arr_untyped = {0, 10000, ...}, this_ptr = ...}");
	verify_expression(debugger, "new A::CL()->A_var", "11.0000");
	verify_expression(debugger, "new A::CL()->getVar()", "11.0000");
	verify_expression(debugger, "new bitmap(1, 1)->Width", "1.0000");
	verify_expression(debugger, "new A::DataBag()->var1", "1.0000");
	verify_expression(debugger, "new A::DataBag()->var2", "2.0000");
	verify_expression(debugger, "new A::DataBag()->sum(3)", "6.0000");
	verify_expression(debugger, "new A::DataBag()->sum(3, 4)", "10.0000");
	verify_expression(debugger, "new A::DataBag()->sum(3, 4, 5, 6)", "21.0000");

	// Internal functions (bindings).
	verify_expression(debugger, "ComboAt(0, 0)", "0.0000");
	verify_expression(debugger, "ComboAt(16, 0)", "1.0000");
	verify_expression(debugger, "Game->MaxEWeapons()", "255.0000");
	verify_expression(debugger, "Game->MaxEWeapons(11)", "");
	verify_expression(debugger, "Game->MaxEWeapons()", "11.0000");
	verify_expression(debugger, "Game->LoadTempScreen(10)", "null"); // invalid layer
	verify_expression(debugger, "Screen->GetExDoor(DIR_UP, 0)", "false");
	verify_expression(debugger, "Screen->SetExDoor(DIR_UP, 0, true)", "");
	verify_expression(debugger, "Screen->GetExDoor(DIR_UP, 0)", "true");
	verify_expression(debugger, "Screen->CreateNPC(NPC_GEL) > 0", "true");
	verify_expression(debugger, "Screen->CreateNPC(NPC_GEL)->DeathSprite", "23.0000");
	verify_expression(debugger, "Screen->CreateNPC(NPC_GEL)->isDead()", "false");
	verify_expression(debugger, "Screen->CreateNPC(NPC_GEL)->isValid()", "true");
	// The auto tests quest makes every screen of the testing map combo 12.
	verify_expression(debugger, "Game->LoadMapData(Game->CurMap, 1)->ComboD[0]", "12.0000");
	verify_expression(debugger, "SizeOfArray(Game->LoadMapData(Game->CurMap, 1)->ComboD)", "176.0000");
	verify_expression(debugger, "Game->LoadMapData(Game->CurMap, 1)->GetExDoor(DIR_UP, 0)", "false");
	verify_expression(debugger, "Game->LoadMapData(Game->CurMap, 1)->SetExDoor(DIR_UP, 0, true)", "");
	verify_expression(debugger, "Game->LoadMapData(Game->CurMap, 1)->GetExDoor(DIR_UP, 0)", "true");
	verify_expression_invalid(debugger, "Waitframe()", "Cannot call Waitframe for expressions evaluated in the debugger");
	verify_expression_invalid(debugger, "DebugFunctionCallsWaitframe1()", "Cannot call Waitframe for expressions evaluated in the debugger");
	verify_expression_invalid(debugger, "DebugFunctionInfiniteLoop(true)", "Detected possible infinite loop, aborting function call");
	// Quitting from an evaluated function must not quit the script the debugger is paused in.
	verify_expression_invalid(debugger, "Quit()", "Cannot quit the script from an expression evaluated in the debugger");
	verify_expression(debugger, "Game->LoadGenericData(Game->GetGenericScript(\"scopes\"))->Running", "true");

	/*
	int DebugFrames1(int a, int b)
	{
		int c = a + b; // start of DebugFrames1
		int d = DebugFrames2(a + 1, b + 1);
		return c + d; // end of DebugFrames1
	}

	int DebugFrames2(int a, int b)
	{
		int c = a * b;
		return c; // end of DebugFrames2
	}
	*/

	debugger->RemoveBreakpoints();
	add_breakpoint(debugger, "scopes.zs", "// start of DebugFrames1");
	add_breakpoint(debugger, "scopes.zs", "// end of DebugFrames1");
	add_breakpoint(debugger, "scopes.zs", "// end of DebugFrames2");
	co_await PlayAndWaitForPause(debugger);

	verify_expression(debugger, "a", "2.0000");
	verify_expression(debugger, "b", "5.0000");

	// Both functions have their own `a`, with different values. Going from one function to the
	// other is not a change to either, so this never pauses.
	debugger->AddValueChangeBreakpoint("a");

	co_await PlayAndWaitForPause(debugger);
	assertEqual(debugger->current_stack_trace->frames.front().function_name, "DebugFrames2"s);
	assertEqual(debugger->value_breakpoints[0].hit_value_display, ""s);

	verify_expression(debugger, "a", "3.0000");
	verify_expression(debugger, "b", "6.0000");
	verify_expression(debugger, "c", "18.0000");

	// Select second-top frame, then evaluate.
	debugger->SetSelectedStackFrameIndex(1);
	verify_expression(debugger, "a", "2.0000");
	verify_expression(debugger, "b", "5.0000");
	verify_expression(debugger, "c", "7.0000");

	co_await PlayAndWaitForPause(debugger);
	assertEqual(debugger->value_breakpoints[0].hit_value_display, ""s);

	verify_expression(debugger, "a", "2.0000");
	verify_expression(debugger, "b", "5.0000");
	verify_expression(debugger, "d", "18.0000");

	// The call stack of a script other than the paused one. Pause in the TestRunner script while
	// this script waits two calls deep (DebugFunctionCallsWaitframe2's Waitframe), then select it.
	co_await PlayTo(debugger, "scopes.zs", "DebugFunctionCallsWaitframe2();");
	co_await PlayTo(debugger, "test_runner.zs", "while (gd->Running)");
	assertEqual(debugger->current_stack_trace->frames.front().function_name, "TestRunner::run"s);
	select_script(debugger, "scopes (GENERIC)");
	{
		std::vector<std::string> function_names;
		for (auto& frame : debugger->current_stack_trace->frames)
			function_names.push_back(frame.function_name);
		assertEqual(fmt::format("{}", fmt::join(function_names, ", ")),
			"DebugFunctionCallsWaitframe2, DebugFunctionCallsWaitframe1, scopes::run"s);
	}

	// This test sets no label, so DrawLabel returns early: from its first line to its closing brace.
	co_await PlayTo(debugger, "test_runner.zs", "Test::DrawLabel();");
	co_await StepInto(debugger);
	{
		auto [source_file, line] = find_source_line("test_runner.zs", "if (!labelText)");
		assertEqual(debugger->current_stack_trace->frames.front().line, line);
		verify_expression(debugger, "labelText", "null");

		co_await StepOver(debugger);
		assertEqual(debugger->current_stack_trace->frames.front().function_name, "Test::DrawLabel"s);
		assertEqual(debugger->current_stack_trace->frames.front().line, line + 6);
	}

	co_await PlayTo(debugger, "scopes.zs", "// end of DebugFunctionDefaultCtor2");

	verify_expression(debugger, "c[0]", "DebugClassDefaultCtor {data = 10.0000}");
	verify_expression(debugger, "c[0]->data", "10.0000");

	// Static class functions have no instance, so the debugger should not list
	// the class's instance variables or `this` - even though an instance method
	// ran just before this, leaving a lingering `this` object behind.
	co_await PlayTo(debugger, "scopes.zs", "// end of DataBag::StaticGetDouble");

	verify_variable(debugger, "x", "21.0000");
	verify_variable(debugger, "doubled", "42.0000");
	verify_variable_not_present(debugger, "var1");
	verify_variable_not_present(debugger, "var2");
	verify_variable_not_present(debugger, "this");
	verify_expression_invalid(debugger, "var1", "Unknown variable: var1");
	verify_expression_invalid(debugger, "this", "Unknown variable: this");

	co_await PlayTo(debugger, "scopes.zs", "// Create CL");

	co_await PlayTo(debugger, "scopes.zs", "// end of CL dtor");

	verify_expression(debugger, "a", "11.0000");

	co_await PlayTo(debugger, "scopes.zs", "Test::End()");

	// Separator rules: '.' for script/class members, '::' for namespaces.
	verify_expression(debugger, "scopes.SCRIPT_SCOPED_GLOBAL", "123.0000");
	verify_expression(debugger, "scopes.scriptFunction()", "100.0000");
	verify_expression(debugger, "A::cl", "null"); // never set
	verify_expression_invalid(debugger, "scopes::SCRIPT_SCOPED_GLOBAL", "Unknown variable: scopes::SCRIPT_SCOPED_GLOBAL");
	verify_expression_invalid(debugger, "scopes::scriptFunction()", "No matching function: scopes::scriptFunction");
	verify_expression_invalid(debugger, "A.cl", "Unknown variable: A.cl");
	verify_expression(debugger, "A::DataBag.StaticClassFunction()", "123.0000");
	verify_expression(debugger, "A::DataBag::StaticClassFunction()", "123.0000");

	// Functions that return a compile-time constant are optimized as nil functions and inlined (see
	// ReturnVisitor::analyzeFunctionInternals). Ensure the debugger can still call it.
	verify_expression(debugger, "returnOne()", "1.0000");

	// The script discards this function's result, so no caller reads D2 after it returns - but
	// the debugger does. The optimizer must still leave the result in D2.
	verify_expression(debugger, "addOne(41)", "42.0000");

	verify_variable(debugger, "this", "genericdata"); // not hidden
	verify_expression(debugger, "this", "genericdata {Data = {}, DataSize = 0.0000, EventListen = {false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false, false}, ExitState = {false, false, false, false, false}, InitD = {0, 0, 0, 0, 0, 0, 0, 0}, ReloadState = {false, false, false, false, false}, Running = true}");
	verify_expression(debugger, "this->Running", "true");
	verify_expression_invalid(debugger, "this = NULL", "Cannot assign to const variable: this");

	debugger->breakpoints.clear();
	debugger->SetState(Debugger::State::Playing);
	// Watches keep evaluating while running, after the paused script's data may be destroyed, so
	// they must not keep reading it.
	assertTrue(!debugger->vm.current_data);
	assertTrue(!debugger->selected_script);
}

static TestTask run_call_limit_replay_coroutine()
{
	auto* debugger = zscript_debugger_open();
	co_await WaitForQuest();

	// Pause six calls deep into the recursion. The call stack then elides the repeated frames:
	//   call_recursive_forever           (depth 0)
	//   call_recursive_forever           (depth 1)
	//   call_recursive_forever           (depth 2)
	//   ... (x3)                         (depths 3-5)
	//   call_limit::run                  (depth 6)
	debugger->RemoveBreakpoints();
	add_breakpoint(debugger, "call_limit.zs", "Trace(call_recursive_forever_count++);");
	for (int i = 0; i < 6; i++)
		co_await PlayAndWaitForPause(debugger);

	auto& frames = debugger->current_stack_trace->frames;
	assertSize(frames, 5);
	assertEqual(frames[3].extra, "  ... (x3)"s);
	assertEqual(frames[4].function_name, "call_limit::run"s);

	// Selecting a row below the elided frames must select its actual call frame, not the row's.
	debugger->SetSelectedStackFrameIndex(4);
	assertEqual(debugger->selected_stack_frame_index, 4);
	assertEqual(debugger->vm.current_frame_index, 6);
	verify_variable(debugger, "this", "genericdata");

	// The elision marker row isn't a frame, so selecting it does nothing.
	debugger->SetSelectedStackFrameIndex(3);
	assertEqual(debugger->selected_stack_frame_index, 4);
	assertEqual(debugger->vm.current_frame_index, 6);

	// Clearing the debugger (as loading a quest does) also clears the Breakpoints panel's cache of
	// breakpoints, which points into the old quest's debug data.
	co_await NextFrame{};
	assertTrue(std::ranges::any_of(debugger->breakpoints_deduped, [](auto& bp){ return bp.source_file; }));
	debugger->Clear();
	assertTrue(std::ranges::none_of(debugger->breakpoints_deduped, [](auto& bp){ return bp.source_file; }));
	debugger->Init();

	// The recursion never returns, so stepping out of it runs until the script is stopped for
	// calling too deep. See the check after this replay ends.
	debugger->RemoveBreakpoints();
	debugger->SetState(Debugger::State::StepOut);
}

static TestTask run_debugger_replay_coroutine()
{
	auto* debugger = zscript_debugger_open();
	co_await WaitForQuest();
	debugger->RemoveWatches();

	co_await PlayTo(debugger, "debugger.zs", "// end of namespaceFunction");
	verify_expression(debugger, "debugger_shadowed", "2.0000");
	verify_variable(debugger, "DebuggerTest::debugger_shadowed", "2.0000");
	verify_expression(debugger, "DebuggerTest::debugger_shadowed", "2.0000");
	verify_variable(debugger, "::debugger_shadowed", "1.0000");
	verify_expression(debugger, "::debugger_shadowed", "1.0000");
	verify_expression(debugger, "::DebuggerTest::debugger_shadowed + 1", "3.0000");
	verify_expression_invalid(debugger, "::a", "Unknown variable: ::a");
	verify_expression_invalid(debugger, "::", "Unknown variable: ::");
	verify_hover(debugger, "Trace(debugger_shadowed);", "debugger_shadowed", "debugger_shadowed = 2.0000");
	verify_hover(debugger, "Trace(a);", "a)", "a = 2.0000");
	verify_hover(debugger, "x = ::debugger_shadowed;", "debugger_shadowed", "::debugger_shadowed = 1.0000");
	verify_hover(debugger, "x=DebuggerTest::debugger_shadowed;", "shadowed", "DebuggerTest::debugger_shadowed = 2.0000");
	verify_hover(debugger, "namespace a", "namespace", "");
	verify_hover(debugger, "Trace(a);", "Trace", "");
	verify_hover(debugger, "Trace(a);", ";", "");
	verify_hover(debugger, "a", "", "a = 2.0000");
	{
		std::string line = "if (1 + Game->SubscreenSpeed > a)";
		std::string speed = debugger->ValueToStringSummary(*debugger->Evaluate("Game->SubscreenSpeed", false));
		verify_hover(debugger, line, "SubscreenSpeed", "Game->SubscreenSpeed = " + speed);
		verify_hover(debugger, "Game -> SubscreenSpeed", "SubscreenSpeed", "Game -> SubscreenSpeed = " + speed);
		assertEqual(debugger->GetHoveredVariable(line, line.find("Game"))->name, "Game"s);
		// What it is accessed from is on another line.
		verify_hover(debugger, "	->SubscreenSpeed", "SubscreenSpeed", "");
	}
	verify_hover(debugger, "while (x-->a)", "a)", "a = 2.0000");
	verify_hover(debugger, "Screen->D[a - 2]", "D[", "Screen->D = Array[8]");
	verify_hover(debugger, "Screen->D[a - 2]", "a -", "a = 2.0000");
	// Hovering doesn't run any code.
	verify_expression(debugger, "Game->LoadTempScreen(0)->Valid", "129.0000");
	verify_hover(debugger, "Game->LoadTempScreen(0)->Valid", "Valid", "");
	verify_hover(debugger, "Game->LoadTempScreen(0)->Valid", "LoadTempScreen", "");
	verify_hover(debugger, "Game->Misc[debugger_shadowed = 3]->Valid", "Valid", "");
	verify_expression(debugger, "debugger_shadowed", "2.0000");
	verify_expression_invalid(debugger, "debugger.getInstanceVar()", "Cannot call from outside its script: debugger.getInstanceVar");

	co_await PlayTo(debugger, "debugger.zs", "// end of callGetValue");
	verify_expression(debugger, "value", "41.0000");
	verify_hover(debugger, "return this->value;", "value", "this->value = 41.0000");
	verify_expression(debugger, "this->getValue()", "41.0000");
	verify_expression(debugger, "getValue()", "41.0000");
	verify_expression(debugger, "getZero()", "0.0000");
	verify_expression(debugger, "new DebuggerTest::Counter(5)->getValue()", "5.0000");

	co_await PlayTo(debugger, "debugger.zs", "// end of getZero");
	verify_expression_invalid(debugger, "value", "Unknown variable: value");
	verify_expression_invalid(debugger, "getValue()", "Cannot call without an object: getValue");

	co_await PlayTo(debugger, "debugger.zs", "// end of locals");
	verify_expression(debugger, "arr", "{11.0000, 22.0000}");
	for (std::string expression : {"arr[]", "arr[] = 99", "1 + ()", "(1 +)", "takesInt(1,)", "takesInt(,)"})
		verify_expression_invalid(debugger, expression, "Unexpected character");
	verify_expression_invalid(debugger, "(99999999)", "Number literal too large");
	verify_expression(debugger, "arr", "{11.0000, 22.0000}");
	verify_expression(debugger, "BITDX_NORMAL", "(BlitModeBitflags) BITDX_NORMAL");
	verify_expression(debugger, "str[0]", "104.0000");
	verify_expression(debugger, "\"hello\"[0] == str[0]", "true");
	verify_expression(debugger, "\"é\"[0] == str_accent[0]", "true");
	verify_expression(debugger, "overloaded(1)", "101.0000");
	verify_expression(debugger, "overloaded(1L)", "200.0000");
	verify_expression(debugger, "overloaded(CONST_ONE)", "101.0000");
	verify_expression(debugger, "overloadedConst(1)", "301.0000");
	verify_expression(debugger, "overloadedConst(1L)", "400.0000");
	verify_expression(debugger, "takesInt(str[0])", "105.0000");
	verify_expression(debugger, "takesChar(104)", "105.0000");

	// A disabled breakpoint is still disabled after a restart, and drawn that way.
	{
		add_breakpoint(debugger, "debugger.zs", "// before errors");
		debugger->SetAllBreakpointsEnabled(false);
		debugger->Save();
		debugger->Init();
		auto [source_file, line] = find_source_line("debugger.zs", "// before errors");
		assertTrue(debugger->selected_source_file == source_file);
		assertSize(debugger->breakpoints, 1);
		assertTrue(!debugger->breakpoints[0].enabled);
		assertTrue(!debugger->text_editor.GetBreakpoints().at(line).mEnabled);
		debugger->RemoveBreakpoints();
	}

	// Watches and breakpoints survive a restart, whatever characters they contain and however long.
	{
		std::string expression = "\"a;b,é#\"[0] % 25";
		std::string long_expression = "arr[" + std::string(3000, '0') + "]";
		debugger->AddWatchExpression(expression);
		debugger->AddWatchExpression(long_expression);
		debugger->AddValueChangeBreakpoint(expression);
		std::string& path = zasm_debug_data.source_files[find_source_line("debugger.zs", "// before errors").first - &zasm_debug_data.source_files[0]].path;
		std::string original_path = path;
		ScopeExitHandler restore_path([&]{ path = original_path; });
		path = "a,b;é#/debugger.zs";
		add_breakpoint(debugger, "debugger.zs", "// before errors");
		debugger->Save();
		debugger->RemoveWatches();
		debugger->RemoveBreakpoints();
		debugger->Load();
		assertSize(debugger->watches, 2);
		assertEqual(debugger->watches[0].expression, expression);
		assertEqual(debugger->watches[1].expression, long_expression);
		assertSize(debugger->value_breakpoints, 1);
		assertEqual(debugger->value_breakpoints[0].expression, expression);
		assertSize(debugger->breakpoints, 1);
		debugger->RemoveWatches();
		debugger->RemoveBreakpoints();
		// An older build in the same folder can't load the long one.
		debugger->Save();
	}

	// Those saved by older versions still load.
	{
		auto [source_file, line] = find_source_line("debugger.zs", "// before errors");
		std::string cfg_header = qst_cfg_header_from_path(qstpath);
		std::string old_breakpoints = fmt::format("0,0,{},{};1,1,DebugAdd(1, 2);1,0,arr", source_file->path, line);
		zc_set_config(cfg_header.c_str(), "debugger_breakpoints", old_breakpoints.c_str());
		zc_set_config(cfg_header.c_str(), "debugger_watches", "0,arr;0,DebugAdd(1, 2)");
		debugger->Load();
		assertSize(debugger->breakpoints, 1);
		assertTrue(debugger->breakpoints[0].source_file == source_file);
		assertEqual(debugger->breakpoints[0].line, line);
		assertTrue(!debugger->breakpoints[0].enabled);
		assertSize(debugger->value_breakpoints, 2);
		assertEqual(debugger->value_breakpoints[0].expression, "DebugAdd(1, 2)"s);
		assertTrue(debugger->value_breakpoints[0].enabled);
		assertEqual(debugger->value_breakpoints[1].expression, "arr"s);
		assertTrue(!debugger->value_breakpoints[1].enabled);
		assertSize(debugger->watches, 2);
		assertEqual(debugger->watches[0].expression, "arr"s);
		assertEqual(debugger->watches[1].expression, "DebugAdd(1, 2)"s);
		debugger->RemoveWatches();
		debugger->RemoveBreakpoints();
		debugger->Save();
	}

	// The slot of a variable that isn't declared yet can have an object from before (here, from the
	// last iteration). Assigning to the variable doesn't release that.
	add_breakpoint(debugger, "debugger.zs", "// before declaration");
	co_await PlayAndWaitForPause(debugger);
	co_await PlayAndWaitForPause(debugger);
	debugger->RemoveBreakpoints();
	verify_expression(debugger, "RefCount(debugger_last_counter)", "1L");
	verify_expression(debugger, "loop_counter = NULL", "0");
	verify_expression(debugger, "RefCount(debugger_last_counter)", "1L");

	// A line that is a whole function can have a breakpoint, but not the declaration of a longer
	// function. It pauses once per call.
	{
		auto [source_file, line] = find_source_line("debugger.zs", "int oneLine(int a)");
		debugger->SetSourceFile(source_file);
		auto& lines = debugger->source_line_can_have_breakpoint_map.at(source_file);
		assertTrue((bool)lines.at(line - 1));
		assertTrue(!lines.at(find_source_line("debugger.zs", "int takesInt(int c)").second - 1));
	}
	add_breakpoint(debugger, "debugger.zs", "int oneLine(int a)");
	co_await PlayAndWaitForPause(debugger);
	verify_expression(debugger, "a", "1.0000");
	co_await PlayAndWaitForPause(debugger);
	verify_expression(debugger, "a", "2.0000");

	co_await PlayTo(debugger, "debugger.zs", "// before errors");
	verify_paused_at(debugger, "debugger", "// before errors");
	verify_expression(debugger, "instance_var", "8.0000");
	verify_expression(debugger, "SCRIPT_GLOBAL", "4.0000");
	// The names of global variables can be evaluated, which is how they are watched.
	verify_variable(debugger, "debugger.SCRIPT_GLOBAL", "4.0000");
	verify_expression(debugger, "debugger.SCRIPT_GLOBAL", "4.0000");
	verify_variable(debugger, "debugger_shadowed", "1.0000");
	verify_expression(debugger, "getInstanceVar()", "8.0000");
	verify_expression(debugger, "isRunning()", "true");
	// What a function assigns is kept, and what it replaces is released.
	verify_expression(debugger, "getInstanceVar() + (instance_var = 9) + getInstanceVar()", "26.0000");
	verify_expression(debugger, "instance_counter", "Counter {value = 1.0000}");
	verify_expression(debugger, "setInstanceCounter(2)", "");
	verify_expression(debugger, "instance_counter", "Counter {value = 2.0000}");
	verify_expression(debugger, "RefCount(instance_counter)", "1L");
	// The garbage collector sees the objects that the script holds, including any assigned here.
	verify_expression(debugger, "getCountersAfterGC()", "2.0000");
	verify_expression(debugger, "unset_counter = new DebuggerTest::Counter(3)", "Counter {value = 3.0000}");
	verify_expression(debugger, "getCountersAfterGC()", "5.0000");
	verify_expression(debugger, "RefCount(unset_counter)", "1L");
	verify_expression(debugger, "unset_local = new DebuggerTest::Counter(4)", "Counter {value = 4.0000}");
	verify_expression(debugger, "getCountersAfterGC()", "5.0000");
	verify_expression(debugger, "RefCount(unset_local)", "1L");

	// Destructors run to completion, both within a call and from an assignment.
	verify_expression(debugger, "dropDestructible()", "");
	verify_expression(debugger, "debugger_destruct_count", "101.0000");
	verify_expression(debugger, "debugger_destructible_2 = NULL", "0");
	verify_expression(debugger, "debugger_destruct_count", "202.0000");

	verify_expression_invalid(debugger, "quitWithDestructible()", "Cannot quit the script from an expression evaluated in the debugger");
	verify_expression(debugger, "debugger_destruct_count", "303.0000");

	// A call can destroy the selected script.
	select_script(debugger, "debugger_weapon (LWEAPON)");
	verify_expression(debugger, "weapon_var", "5.0000");
	verify_expression(debugger, "removeSelf()", "5.0000");
	assertTrue(!debugger->selected_script);
	assertTrue(!debugger->vm.current_data);
	debugger->UpdateVariables();

	// So can a destructor that runs because the call was cut short.
	select_script(debugger, "debugger_weapon_2 (LWEAPON)");
	verify_expression_invalid(debugger, "quitWithRemovesWeapon()", "Cannot quit the script from an expression evaluated in the debugger");
	assertTrue(!debugger->selected_script);
	assertTrue(!debugger->vm.current_data);

	// Break on errors. The watch checks that evaluating a call doesn't change what an error says.
	debugger->AddWatchExpression("getInstanceVar()");
	debugger->break_on_error = true;
	co_await PlayAndWaitForPause(debugger);
	verify_paused_at(debugger, "debugger", "Game->LoadMessageData(-5);");
	co_await PlayAndWaitForPause(debugger);
	verify_paused_at(debugger, "debugger", "Trace(1 / zero);");
	co_await PlayAndWaitForPause(debugger);
	verify_paused_at(debugger, "debugger", "ArrayPopBack(empty);");
	assertEqual(debugger->console_logs.back().body, "ArrayPopBack() | Array had nothing to Pop!"s);
	debugger->RemoveWatches();

	// These errors end the script. It must still be there to inspect while paused.
	verify_expression(debugger, "debugger_overflow_stack = true", "true");
	co_await PlayAndWaitForPause(debugger);
	verify_paused_at(debugger, "debugger_stack_overflow", "return overflowStack(");
	verify_expression(debugger, "a", "1.0000");
	verify_expression(debugger, "k", "11.0000");
	co_await PlayAndWaitForPause(debugger);
	verify_paused_at(debugger, "debugger_stack_overflow_locals", "int overflowStackLocals()");
	co_await PlayAndWaitForPause(debugger);
	verify_paused_at(debugger, "debugger_call_limit", "recurseForever(depth + 1);");
	verify_expression(debugger, "depth", "1023.0000");
	debugger->break_on_error = false;

	co_await PlayTo(debugger, "debugger.zs", "// after errors");
	debugger->SetState(Debugger::State::Playing);
}

// Plays a replay, driving `task` once per frame until it finishes.
static bool run_replay_test(TestTask task, const std::string& replay_path)
{
	bool success = false;

	test_update = [&](){
		if (task.resume())
			return;

		auto& promise = task.handle.promise();
		if (promise.has_failed)
		{
			fmt::println("error: {}", promise.failure_message);

			// Let the replay play out, rather than staying paused with nothing to resume it.
			if (auto* debugger = zscript_debugger_open())
			{
				debugger->RemoveBreakpoints();
				debugger->break_on_error = false;
				debugger->SetState(Debugger::State::Playing);
			}
		}
		else
		{
			success = true;
		}

		test_update = nullptr;
	};

	load_replay_file_deferred(ReplayMode::Replay, replay_path);
	init_and_run_main_zplayer_loop();

	assertTrue(success);
	return success;
}

static void TEST(std::string name, TestResults& tr, std::function<bool()> cb)
{
	try
	{
		if (!cb())
			tr.failed++;
	}
	catch (const std::exception& e)
	{
		fmt::println("[{}] error: {}", name, e.what());
		tr.failed++;
	}

	test_update = nullptr;
	tr.total++;
}

TestResults test_debugger([[maybe_unused]] bool verbose)
{
	static TestResults tr{};

	// TODO: investigate why test fails in CI.
#ifdef _WIN32
	if (is_ci())
		return tr;
#endif

	int test_zc_arg = zapp_check_switch("-test-zc", {"test_dir"});
	CHECK(test_zc_arg > 0);
	static std::string test_dir = zapp_get_arg_string(test_zc_arg + 1);

	// TODO: this is very brittle.
	// Better approach: make a global "features" struct that is set on startup based on CLI/cfg, and
	// then here just override the settings directly rather than replace CLI args.
	// JIT isn't really utilized, but this ensures that the script engine falls back to interpreted mode
	// when the debugger is open. The experimental optimizer passes remove the most code, so they
	// best catch the optimizer removing something the debugger observes (like a function result
	// the script discards, or a write to the stack frame register).
	static std::vector<const char*> test_args = {"", "-test-zc", test_dir.data(), "-optimize-zasm", "-optimize-zasm-experimental", "-jit", "-debugger"};
	zapp_replace_args(test_args.size(), const_cast<char**>(test_args.data()));

	TEST("maths.zplay (save breakpoints)", tr, [](){
		return run_replay_test(run_maths_replay_save_breakpoints_coroutine(), test_dir + "/replays/playground/maths.zplay");
	});

	TEST("maths.zplay", tr, [](){
		return run_replay_test(run_maths_replay_coroutine(), test_dir + "/replays/playground/maths.zplay");
	});

	TEST("maths.zplay (value change breakpoints)", tr, [](){
		return run_replay_test(run_value_change_breakpoints_replay_coroutine(), test_dir + "/replays/playground/maths.zplay");
	});

	TEST("scopes.zplay", tr, [](){
		return run_replay_test(run_scopes_replay_coroutine(), test_dir + "/replays/auto/auto_scopes.zplay");
	});

	TEST("debugger.zplay", tr, [](){
		return run_replay_test(run_debugger_replay_coroutine(), test_dir + "/replays/auto/auto_debugger.zplay");
	});

	TEST("call_limit.zplay", tr, [](){
		bool success = run_replay_test(run_call_limit_replay_coroutine(), test_dir + "/replays/auto/auto_call_limit.zplay");
		// The test left the debugger stepping out of a script that then ended. Nothing is left to
		// step through, so the debugger must have gone back to just playing. The game exits right
		// after that script ends, so this can only be checked here.
		assertTrue(zscript_debugger_open()->state == Debugger::State::Playing);
		return success;
	});

	return tr;
}

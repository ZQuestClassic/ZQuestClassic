#include "zc/script_debug.h"
#include "allegro5/file.h"
#include "base/zapp.h"
#include "core/zdefs.h"
#include "zc/ffscript.h"
#include "zc/replay.h"
#include "components/zasm/table.h"
#include "components/zasm/serialize.h"
#include "components/zasm/debug_data.h"
#include "core/qst.h"
#include "zconsole/ConsoleLogger.h"
#include <fmt/format.h>
#include <fmt/ranges.h>
#include <mutex>
#include <sstream>

extern refInfo *ri;

bool DEBUG_JIT_PRINT_ASM;
bool DEBUG_JIT_EXIT_ON_COMPILE_FAIL;

bool DEBUG_PRINT_TO_FILE;
bool DEBUG_PRINT_TO_CONSOLE;

ScriptDebugHandle::ScriptDebugHandle(zasm_script* script, OutputSplit output_split, std::string name)
{
	this->output_split = output_split;
	this->script = script;
	this->name = name;
	this->file = nullptr;
	this->file_counter = 0;

	update_file();
}

ScriptDebugHandle::ScriptDebugHandle(ScriptDebugHandle&& rhs)
	: file { std::exchange(rhs.file, nullptr) }
{
	output_split = rhs.output_split;
	script = rhs.script;
	name = rhs.name;
	file_counter = rhs.file_counter;
}

ScriptDebugHandle& ScriptDebugHandle::operator=(ScriptDebugHandle&& rhs)
{
	if (this != &rhs)
	{
		if (file)
			al_fclose(file);
        file = std::exchange(rhs.file, nullptr);
		output_split = rhs.output_split;
		script = rhs.script;
		name = rhs.name;
		file_counter = rhs.file_counter;
	}

	return *this;
}

ScriptDebugHandle::~ScriptDebugHandle()
{
	if (file)
		al_fclose(file);
}

// Handles can be made on several threads at once (ex. -extract-zasm handles
// scripts in parallel), all wanting the same folder. al_make_directory fails if
// another thread creates part of the path between its own check and mkdir, which
// left the folder missing for the following al_fopen.
static void make_directory(const std::string& dir)
{
	static std::mutex mutex;
	std::lock_guard lock(mutex);
	al_make_directory(dir.c_str());
}

void ScriptDebugHandle::update_file()
{
	if (!DEBUG_PRINT_TO_FILE)
		return;

	static auto output_folder = get_flag_string("-script-runtime-debug-folder").value_or("zscript-debug");

	if (file)
		al_fflush(file);

	if (output_split == OutputSplit::ByFrame)
	{
		int counter = replay_is_active() ? replay_get_frame() : global_frame;
		if (!file || counter != file_counter)
		{
			if (file)
			{
				al_fclose(file);
			}

			std::string dir = fmt::format("{}/{}/{}", output_folder, name, counter / 1000);

			make_directory(dir);
			std::string path = fmt::format("{}/debug-{}.txt", dir, counter);

			file = al_fopen(path.c_str(), "w");
			file_counter = counter;
		}
	}
	else if (output_split == OutputSplit::ByScript && !file)
	{
		std::string dir = fmt::format("{}/zasm/{}", output_folder, util::find_filename(qstpath));
		std::string path = fmt::format("{}/zasm-{}.txt", dir, name);

		make_directory(dir);
		file = al_fopen(path.c_str(), "w");
		if (file)
			al_trace("[debug] writing zasm to %s\n", path.c_str());
		else
			al_trace("[debug] failed to open %s\n", path.c_str());
	}
}

void ScriptDebugHandle::_print(int32_t attributes, const char *str)
{
	extern CConsoleLoggerEx zscript_coloured_console;

	if (file)
	{
		al_fputs(file, str);
	}

	if (DEBUG_PRINT_TO_CONSOLE && console_enabled)
	{
		zscript_coloured_console.safeprint(attributes, str);
	}
}

void ScriptDebugHandle::printf(int32_t attributes, const char *format, ...)
{
	char buffer[1024];
	va_list argList;
	va_start(argList, format);
	int ret = vsnprintf(buffer, sizeof(buffer) - 1, format, argList);
	buffer[vbound(ret, 0, 1023)] = 0;

	_print(attributes, buffer);
}

void ScriptDebugHandle::printf(const char *format, ...)
{
	char buffer[1024];
	va_list argList;
	va_start(argList, format);
	int ret = vsnprintf(buffer, sizeof(buffer) - 1, format, argList);
	buffer[vbound(ret, 0, 1023)] = 0;

	_print(0, buffer);
}

void ScriptDebugHandle::print(const char *str)
{
	_print(0, str);
}

void ScriptDebugHandle::print(int32_t attributes, const char *str)
{
	_print(attributes, str);
}

void ScriptDebugHandle::print_command(int i)
{
	auto& op = script->zasm[i];
	word scommand = op.command;
	int args[] = {op.arg1, op.arg2, op.arg3};
	auto sc = get_script_command(scommand);

	printf(CConsoleLoggerEx::COLOR_BLUE | CConsoleLoggerEx::COLOR_INTENSITY |
							CConsoleLoggerEx::COLOR_BACKGROUND_BLACK,
						"%14s", sc->name);
	if (sc->args >= 1)
	{
		printf(CConsoleLoggerEx::COLOR_WHITE | CConsoleLoggerEx::COLOR_BACKGROUND_BLACK,
			"\t %s", zasm_arg_to_string(args[0], sc->arg_type[0]).c_str());
	}
	for(int q = 1; q < sc->args; ++q)
	{
		print(CConsoleLoggerEx::COLOR_WHITE | CConsoleLoggerEx::COLOR_BACKGROUND_BLACK, ", ");
		printf(CConsoleLoggerEx::COLOR_WHITE | CConsoleLoggerEx::COLOR_BACKGROUND_BLACK,
			"\t %s", zasm_arg_to_string(args[q], sc->arg_type[q]).c_str());
	}
	if (sc->arr_type)
	{
		print(CConsoleLoggerEx::COLOR_WHITE | CConsoleLoggerEx::COLOR_BACKGROUND_BLACK, ", ");
		if(sc->arr_type == 1)
		{
			if (auto str = script->literals.str(op))
				printf(CConsoleLoggerEx::COLOR_WHITE | CConsoleLoggerEx::COLOR_BACKGROUND_BLACK,
					"\t %s", str->c_str());
		}
		else //if(sc->arr_type == 2)
		{
			if (auto vec = script->literals.vec(op))
				printf(CConsoleLoggerEx::COLOR_WHITE | CConsoleLoggerEx::COLOR_BACKGROUND_BLACK,
					"\t %s", fmt::format("{{ {} }}", fmt::join(*vec, ", ")).c_str());
		}
	}
	print("\n");
}

// Resolves a zasm pc to a "file.zs:line" source location (or "?" when there is
// no debug info). Lets the runtime-debug output - and jit_runtime_debug.py's
// diff - point at the ZScript source, which is far more stable and actionable
// than a raw zasm pc that shifts whenever scripts are recompiled.
static std::string script_debug_source_location(int pc)
{
	auto [source_file, line] = zasm_debug_data.resolveLocationSourceFile(pc);
	if (!source_file)
		return "?";
	const std::string& path = source_file->path;
	size_t slash = path.find_last_of("/\\");
	std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
	return fmt::format("{}:{}", name, line);
}

void ScriptDebugHandle::pre_command()
{
	static int frame = get_flag_int("-script-runtime-debug-frame").value_or(-1);
	if (frame != -1 && replay_get_frame() != frame)
		return;

	// This is only to match the behavior in jitted code, where comparison instructions
	// must be grouped together.
	static bool supress_output = false;

	int command = script->zasm[ri->pc].command;
	if (!command_uses_comparison_result(command))
		supress_output = false;
	if (supress_output)
		return;

	if (frame != -1)
	{
		int i = ri->pc;
		const auto& op = script->zasm[i];

		std::string line = script_debug_registers_and_stack_to_string();
		util::replchar(line, '\n', ' ');

		replay_step_comment(fmt::format("{} pc: {} {} | {}", script_debug_source_location(i), i, zasm_op_to_string(op, script->literals), line));

		if (command == COMPAREV || command == COMPARER)
		{
			supress_output = true;
		}
		return;
	}

	int f = CConsoleLoggerEx::COLOR_GREEN | CConsoleLoggerEx::COLOR_INTENSITY | CConsoleLoggerEx::COLOR_BACKGROUND_BLACK;
	printf(f, "pc:\t%d\n", ri->pc);
	print(f, script_debug_registers_and_stack_to_string().c_str());

	print_command(ri->pc);

	if (command == COMPARER || command == COMPAREV || command == COMPAREV2)
	{
		supress_output = true;
		for (int j = ri->pc + 1; script->zasm[j].command != 0xFFFF; j++)
		{
			if (!command_uses_comparison_result(script->zasm[j].command))
				break;
			print_command(j);
		}
	}

	if (file)
		al_fflush(file);
}

// 0 for off, 1 for per-script execution, 2 for per-instruction.
int script_debug_is_runtime_debugging_cold()
{
	if (!DEBUG_PRINT_TO_FILE && !DEBUG_PRINT_TO_CONSOLE)
	{
		return 0;
	}

	static int runtime_debug = get_flag_int("-script-runtime-debug").value_or(0);
	return runtime_debug;
}

std::string script_debug_registers_and_stack_to_string()
{
	extern int32_t (*stack)[MAX_STACK_SIZE];

	std::stringstream ss;

	ss << "D:\t";
	for (int i = 0; i < 8; i++)
	{
		ss << ri->d[i] << " ";
	}
	ss << "\n";

	ss << "stack:\t";
	if (ri->sp > 0)
	{
		for (int i = MAX_STACK_SIZE-1; i >= ri->sp; i--)
		{
			ss << (*stack)[i] << " ";
		}
	}
	ss << "\n";

	return ss.str();
}

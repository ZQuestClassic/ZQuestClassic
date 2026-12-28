#include "zc/debugger/debugger.h"

#include <expected>
#include "base/general.h"
#include "zalleg/new_menu.h"
#include "core/qst.h"
#include "base/util.h"
#include "base/zapp.h"
#include "core/zdefs.h"
#include "user_object.h"
#include "zalleg/zalleg.h"
#include "components/zasm/debug_data.h"
#include "components/zasm/eval.h"
#include "components/zasm/pc.h"
#include "zc/debugger/debugger_gui.h"
#include "zc/ffscript.h"
#include "zconfig.h"
#include "imgui.h"
#include "imgui_impl_allegro5.h"
#include "../third_party/ImGuiColorTextEdit/src/TextEditor.h"
#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <fmt/ranges.h>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

namespace {

std::unique_ptr<Debugger> debugger;

int GetClassNullValue(std::string_view class_name)
{
	// Singleton globals have no @zasm_ref and use raw_value=0 as a valid instance; -1 is their null.
	if (class_name == "musicdata") return -1;
	if (class_name == "Audio")     return -1;
	if (class_name == "Debug")     return -1;
	if (class_name == "FileSystem") return -1;
	if (class_name == "Game")      return -1;
	if (class_name == "Graphics")  return -1;
	if (class_name == "hero")      return -1;
	if (class_name == "Input")     return -1;
	if (class_name == "Region")    return -1;
	if (class_name == "screendata") return -1;
	if (class_name == "Text")      return -1;
	if (class_name == "Viewport")  return -1;
	if (class_name == "ZInfo")     return -1;

	return 0;
}

std::shared_ptr<ExprNode> ParseBreakpointExpression(const std::string& expression)
{
	ExpressionParser parser{expression};
	if (auto node = parser.parseExpression())
		return node.value();

	return nullptr;
}

bool IsNull(int raw_value, std::string_view class_name)
{
	// Fast path. Must check all values in GetClassNullValue.
	if (raw_value != 0 && raw_value != -1)
		return false;

	return raw_value == GetClassNullValue(class_name);
}

ImU32 GetColorForType(const TextEditor::Palette& palette, const DebugType* type)
{
	if (type->isString(zasm_debug_data))
		return palette[(int)TextEditor::PaletteIndex::String];

	return palette[(int)TextEditor::PaletteIndex::Keyword];
}

std::string GetScriptTypeName(ScriptType type)
{
	switch (type)
	{
		case ScriptType::Global:
			return "GLOBAL";
		case ScriptType::FFC:
			return "FFC";
		case ScriptType::Screen:
			return "SCREEN";
		case ScriptType::Hero:
			return "HERO";
		case ScriptType::Item:
			return "ITEMDATA";
		case ScriptType::Lwpn:
			return "LWEAPON";
		case ScriptType::NPC:
			return "NPC";
		case ScriptType::Ewpn:
			return "EWEAPON";
		case ScriptType::DMap:
			return "DMAP";
		case ScriptType::ItemSprite:
			return "ITEMSPRITE";
		case ScriptType::Combo:
			return "COMBODATA";
		case ScriptType::Generic: case ScriptType::GenericFrozen:
			return "GENERIC";
		case ScriptType::EngineSubscreen:
			return "SUBSCREEN";
		case ScriptType::None:
		default:
			return "UNKNOWN";
	}
}

// Breakpoints were first saved as `0,enabled,path,line` or `1,enabled,expression`.
json UpgradeBreakpoint(const std::string& item)
{
	bool enabled = item.starts_with("0,1,") || item.starts_with("1,1,");
	if (!enabled && !item.starts_with("0,0,") && !item.starts_with("1,0,"))
		return nullptr;

	std::string rest = item.substr(4);
	if (item[0] == '1')
		return {{"expression", rest}, {"enabled", enabled}};

	size_t comma = rest.rfind(',');
	if (comma == std::string::npos)
		return nullptr;

	return {{"path", rest.substr(0, comma)}, {"line", atoi(rest.c_str() + comma + 1)}, {"enabled", enabled}};
}

// Watches were first saved as `0,expression`.
json UpgradeWatch(const std::string& item)
{
	return item.starts_with("0,") ? json(item.substr(2)) : json();
}

// Calls `fn` for each item of an array saved with SaveArray. Prereleases before that saved a list
// separated by semicolons, whose items `upgrade` converts (or returns null, for an invalid one).
void LoadArray(const std::string& cfg_header, const char* name, json (*upgrade)(const std::string&), std::function<void(const json&)> fn)
{
	std::string str = zc_get_config(cfg_header.c_str(), name, "");
	try {
		json array = json::array();
		if (str.starts_with("["))
		{
			array = json::parse(str);
		}
		else
		{
			for (auto& part : util::split(str, ";"))
			{
				if (json item = upgrade(part); !item.is_null())
					array.push_back(item);
			}
		}

		for (auto& item : array)
			fn(item);
	} catch (const json::exception& e) {
		// A hand-edited config value.
		al_trace("Failed to load %s: %s\n", name, e.what());
	}
}

void SaveArray(const std::string& cfg_header, const char* name, const json& array)
{
	// Only write ASCII, and don't throw for text that isn't UTF-8.
	std::string str = array.dump(-1, ' ', true, json::error_handler_t::replace);
	zc_set_config(cfg_header.c_str(), name, str.c_str());
}

} // end namespace

// The data of the running script (including one that is waiting for a later frame) with this
// refInfo, if any. Only compares the pointer, so it's safe to give one that was since destroyed.
ScriptEngineData* FindRunningScriptData(const refInfo* script_ri)
{
	for (auto& named_data : active_object_dtor_script_datas)
	{
		if (&named_data->data->ref == script_ri)
			return named_data->data.get();
	}

	for (auto& data : scriptEngineDatas | std::views::values)
	{
		if (data.initialized && &data.ref == script_ri)
			return &data;
	}

	return nullptr;
}

Debugger::Debugger()
{
	Init();
	InitGui();
}

Debugger::~Debugger()
{
	// At exit, the static `debugger` is destroyed after Allegro is uninstalled. zc_exit destroys
	// the window first, via zscript_debugger_shutdown.
	if (is_exiting())
		return;

	DestroyGui();
}

void Debugger::Clear()
{
	selected_script = nullptr;
	active_scripts.clear();
	selected_stack_frame_index = 0;
	vm.current_data = nullptr;
	vm.current_frame_index = 0;
	vm.suppress_errors_in_sandbox = true;
	current_stack_trace = std::nullopt;
	selected_scope = nullptr;
	// Also clears the Breakpoints panel's cache, which points into the debug data that's about to
	// be replaced.
	RemoveBreakpoints();
	value_bp_cached_ri = nullptr;
	value_bp_cached_data = nullptr;
	hit_breakpoint_source_file = nullptr;
	hit_breakpoint_line = 0;
	console_logs.clear();
	variable_groups.clear();
	watches.clear();
	watch_variables.clear();
	source_line_can_have_breakpoint_map.clear();
	root_node = {};
	SetSourceFile(nullptr);
}

void Debugger::Init()
{
	Clear();

	if (zasm_debug_data.exists())
		SetSourceFile(&zasm_debug_data.source_files[0]);
	else
		AddConsoleMessage("NOTE: This quest was made before debug data. For the debugger, only the console is enabled.");
	Load();
}

void Debugger::Load()
{
	std::string qst_cfg_header = qst_cfg_header_from_path(qstpath);

	std::string active_file_path = zc_get_config(qst_cfg_header.c_str(), "debugger_active_file", "");
	if (auto source_file = zasm_debug_data.getSourceFile(active_file_path))
		SetSourceFile(source_file);

	LoadArray(qst_cfg_header, "debugger_breakpoints", UpgradeBreakpoint, [&](const json& item){
		bool enabled = item.at("enabled");

		if (item.contains("expression"))
		{
			AddValueChangeBreakpoint(item.at("expression"), enabled);
			return;
		}

		const SourceFile* source_file = zasm_debug_data.getSourceFile(item.at("path"));
		if (!source_file)
			return;

		int line = item.at("line");
		for (pc_t pc : zasm_debug_data.resolveAllPcsFromSourceLocation(source_file, line))
			AddBreakpoint(source_file, line, pc, enabled);
	});

	LoadArray(qst_cfg_header, "debugger_watches", UpgradeWatch, [&](const json& item){
		AddWatchExpression(item);
	});
}

void Debugger::Save()
{
	// Without debug data (e.g. the debugger was opened before a quest loaded),
	// breakpoints never resolved, so saving would only clobber the stored ones.
	if (!zasm_debug_data.exists())
		return;

	std::string qst_cfg_header = qst_cfg_header_from_path(qstpath);

	if (selected_source_file)
		zc_set_config(qst_cfg_header.c_str(), "debugger_active_file", selected_source_file->path.c_str());

	// A line can map to multiple pcs (each its own Breakpoint entry) - serialize each
	// source location just once. Don't use breakpoints_deduped: it's a GUI cache that
	// can be stale, e.g. when the Breakpoints panel is collapsed.
	std::set<std::pair<const SourceFile*, int>> seen;
	json saved_breakpoints = json::array();
	for (auto& breakpoint : breakpoints)
	{
		if (breakpoint.type != Breakpoint::Type::Normal)
			continue;
		if (!seen.insert({breakpoint.source_file, breakpoint.line}).second)
			continue;

		saved_breakpoints.push_back({{"path", breakpoint.source_file->path}, {"line", breakpoint.line}, {"enabled", breakpoint.enabled}});
	}

	for (auto& breakpoint : value_breakpoints)
		saved_breakpoints.push_back({{"expression", breakpoint.expression}, {"enabled", breakpoint.enabled}});

	SaveArray(qst_cfg_header, "debugger_breakpoints", saved_breakpoints);

	json saved_watches = json::array();
	for (auto& watch : watches)
	{
		if (!watch.expression.empty())
			saved_watches.push_back(watch.expression);
	}

	SaveArray(qst_cfg_header, "debugger_watches", saved_watches);
}

void Debugger::AddBreakpoint(const SourceFile* source_file, int line, pc_t pc, bool enabled)
{
	Breakpoint new_bp = { Breakpoint::Type::Normal, source_file, line, pc };

	// std::lower_bound performs a binary search to find the first element 
	// that does not compare less than new_bp (i.e., the correct slot).
	auto it = std::lower_bound(breakpoints.begin(), breakpoints.end(), new_bp);

	// Check if it already exists to avoid duplicates.
	if (it != breakpoints.end() && it->pc == pc)
	{
		if (it->enabled != enabled)
		{
			it->enabled = enabled;
			breakpoints_dirty = true;
		}
		return; // Breakpoint already exists at this PC
	}

	new_bp.enabled = enabled;
	breakpoints.insert(it, new_bp);

	if (source_file == selected_source_file)
		UpdateTextEditorBreakpoints();

	breakpoints_dirty = true;
}

void Debugger::RemoveBreakpoint(pc_t pc)
{
	Breakpoint target = { Breakpoint::Type::Normal, nullptr, 0, pc };
	auto it = std::lower_bound(breakpoints.begin(), breakpoints.end(), target);
	if (it != breakpoints.end() && it->pc == pc)
	{
		if (it->source_file == selected_source_file)
			text_editor.RemoveBreakpoint(it->line);
		breakpoints.erase(it);
		breakpoints_dirty = true;
	}
}

void Debugger::RemoveBreakpoints()
{
	breakpoints.clear();
	breakpoints_deduped.clear();
	value_breakpoints.clear();
	text_editor.SetBreakpoints({});
	breakpoints_dirty = true;
}

bool Debugger::HasBreakpoint(pc_t pc)
{
	Breakpoint target = {Breakpoint::Type::Normal, nullptr, 0, pc};
	auto it = std::lower_bound(breakpoints.begin(), breakpoints.end(), target);
	if (it != breakpoints.end() && !(target < *it))
		return it->enabled;
	return false;
}

void Debugger::SetAllBreakpointsEnabled(bool enabled)
{
	for (auto& breakpoint : breakpoints)
		breakpoint.enabled = enabled;
	for (auto& breakpoint : value_breakpoints)
		breakpoint.enabled = enabled;
	breakpoints_dirty = true;
	UpdateTextEditorBreakpoints();
}

void Debugger::AddValueChangeBreakpoint(std::string expression, bool enabled)
{
	if (HasValueChangeBreakpoint(expression))
		return;

	Breakpoint bp{};
	bp.type = Breakpoint::Type::ValueChange;
	bp.enabled = enabled;
	bp.parsed_expression = ParseBreakpointExpression(expression);
	bp.expression = std::move(expression);
	value_breakpoints.push_back(std::move(bp));
	breakpoints_dirty = true;
}

void Debugger::RemoveValueChangeBreakpoint(const std::string& expression)
{
	std::erase_if(value_breakpoints, [&](auto& bp){ return bp.expression == expression; });
	breakpoints_dirty = true;
}

void Debugger::EditValueChangeBreakpoint(const std::string& old_expression, std::string new_expression)
{
	if (new_expression == old_expression || HasValueChangeBreakpoint(new_expression))
		return;

	for (auto& bp : value_breakpoints)
	{
		if (bp.expression != old_expression)
			continue;

		bp.expression = std::move(new_expression);
		bp.parsed_expression = ParseBreakpointExpression(bp.expression);

		// The old expression's remembered state no longer applies.
		bp.last_value.reset();
		bp.last_value_serialized.reset();
		bp.last_value_display.clear();
		bp.hit_value_display.clear();
		bp.hit_value_prev_display.clear();

		breakpoints_dirty = true;
		break;
	}
}

bool Debugger::HasValueChangeBreakpoint(const std::string& expression) const
{
	return std::any_of(value_breakpoints.begin(), value_breakpoints.end(), [&](auto& bp){ return bp.expression == expression; });
}

// Checks value-change breakpoints against the currently executing script. Expressions that don't
// resolve right now (e.g. a local variable that is not in scope) are ignored, but the last
// successfully resolved value is remembered so a change is still noticed once the expression
// resolves again.
Breakpoint* Debugger::CheckValueChangeBreakpoints(pc_t pc)
{
	extern refInfo *ri;

	if (value_breakpoints.empty())
		return nullptr;

	bool any_to_check = false;
	for (auto& bp : value_breakpoints)
	{
		if (bp.enabled && bp.parsed_expression)
		{
			any_to_check = true;
		}
		else
		{
			// Forget the last value so re-enabling a breakpoint doesn't immediately pause on a
			// change made while it was disabled.
			bp.last_value.reset();
			bp.last_value_serialized.reset();
		}
	}
	if (!any_to_check)
		return nullptr;

	const DebugScope* scope = zasm_debug_data.resolveScope(pc);

	// Mid-prologue, parameters do not resolve correctly - wait until it finishes.
	const DebugScope* fn_scope = zasm_debug_data.resolveFunctionScope(pc);
	if (fn_scope && pc < zasm_debug_data.findFunctionPrologueEnd(fn_scope))
		return nullptr;

	if (!scope)
		scope = &zasm_debug_data.scopes[0];

	// Resolve the ScriptEngineData for the currently executing script, so stack and script
	// variables read from the right place. ri only changes between script runs, so cache the
	// linear search.
	if (ri != value_bp_cached_ri)
	{
		value_bp_cached_ri = ri;
		value_bp_cached_data = FindRunningScriptData(ri);
	}

	ScriptEngineData* prev_data = vm.current_data;
	int prev_frame_index = vm.current_frame_index;
	vm.current_data = value_bp_cached_data;
	vm.current_frame_index = 0;

	ExpressionEvaluator eval{zasm_debug_data, scope, vm};

	Breakpoint* hit = nullptr;
	for (auto& bp : value_breakpoints)
	{
		if (!bp.enabled || !bp.parsed_expression)
			continue;

		// The call that the last value's local variables belong to has returned. A later call has
		// its own, even if it is to the same function.
		if (bp.last_value_owner.stack_ri == ri && ri->retsp < bp.last_value_owner.stack_retsp)
		{
			bp.last_value.reset();
			bp.last_value_serialized.reset();
			bp.last_value_owner = {};
		}

		std::optional<DebugValue> value;
		eval.read_stack_variable = false;
		eval.read_script_variable = false;
		eval.read_this_object = false;
		try {
			value = eval.evaluate(bp.parsed_expression);
		} catch (const std::exception&) {
			continue;
		}

		Breakpoint::ValueOwner owner;
		if (eval.read_stack_variable)
		{
			owner.stack_ri = ri;
			owner.stack_retsp = ri->retsp;
		}
		if (eval.read_script_variable)
			owner.script_ri = ri;
		if (eval.read_this_object)
			owner.this_object = vm.getThisPointer();
		bool same_owner = owner == bp.last_value_owner;
		bp.last_value_owner = owner;

		const DebugType* type = value->type->asNonConst(zasm_debug_data);
		bool serialize = type->isArray(zasm_debug_data) || type->isClass(zasm_debug_data);

		bool changed;
		std::string display;
		if (serialize)
		{
			std::string serialized = ValueToStringFull(*value);
			changed = same_owner && bp.last_value_serialized && *bp.last_value_serialized != serialized;
			display = std::move(serialized);
			bp.last_value_serialized = display;
			bp.last_value.reset();
		}
		else
		{
			display = ValueToStringSummary(*value);
			changed = same_owner && bp.last_value && *bp.last_value != value->raw_value;
			bp.last_value = value->raw_value;
			bp.last_value_serialized.reset();
		}

		// Comparison always uses the full value (stored just above); only the displayed strings
		// are truncated.
		constexpr size_t max_display_len = 120;
		if (display.size() > max_display_len)
			display = display.substr(0, max_display_len) + "...";

		if (changed)
		{
			bp.hit_value_display = display;
			bp.hit_value_prev_display = bp.last_value_display;
			if (!hit)
				hit = &bp;
			al_trace("Value change breakpoint hit: %s (%s -> %s)\n",
				bp.expression.c_str(), bp.last_value_display.c_str(), display.c_str());
		}
		bp.last_value_display = std::move(display);
	}

	vm.current_data = prev_data;
	vm.current_frame_index = prev_frame_index;

	if (hit)
		breakpoints_dirty = true;

	return hit;
}

void Debugger::FlashBreakpoints(const SourceFile* source_file, int line)
{
	hit_breakpoint_source_file = source_file;
	hit_breakpoint_line = line;
	hit_breakpoint_time = std::chrono::steady_clock::now();
}

void Debugger::AddWatchExpression(std::string expression)
{
	watches.emplace_back(expression);
	variables_dirty = true;
}

void Debugger::AddWatchValue(DebugValue value, std::string label)
{
	watches.emplace_back("", label, value);
	variables_dirty = true;
}

void Debugger::RemoveWatch(size_t index)
{
	if (index >= watches.size())
		return;

	watches.erase(watches.begin() + index);
	variables_dirty = true;
}

void Debugger::RemoveWatches()
{
	watches.clear();
	variables_dirty = true;
}

void Debugger::AddConsoleMessageWithStackTrace(std::string message, StackTrace stack_trace)
{
	if (!message.empty() && message.back() == '\n')
		message.pop_back();
	if (message.empty())
		return;

	console_logs.push_back(ConsoleMessage{
		.body = std::move(message),
		.stack_trace = std::make_unique<StackTrace>(std::move(stack_trace)),
	});

	while (console_logs.size() > 20000)
		console_logs.pop_front();

	console_scroll_to_bottom = true;
}

void Debugger::AddConsoleMessage(std::string message)
{
	if (!message.empty() && message.back() == '\n')
		message.pop_back();
	if (message.empty())
		return;

	console_logs.push_back(ConsoleMessage{
		.body = std::move(message),
	});

	while (console_logs.size() > 20000)
		console_logs.pop_front();

	console_scroll_to_bottom = true;
}

void Debugger::AddConsoleDebugValue(std::string expression, DebugValue value)
{
    auto var = CreateVariableFromValue(expression, value);

    console_logs.push_back(ConsoleMessage{
        .body = ValueToStringFull(value, {.newlines = true}),
        .variable = std::make_unique<Variable>(std::move(var)),
    });

    while (console_logs.size() > 20000)
		console_logs.pop_front();

    console_scroll_to_bottom = true;
}

void Debugger::AddToConsoleExpressionHistory(const std::string& cmd) 
{
	if (cmd.empty()) return;

	// Don't add duplicates of the very last expression.
	if (!console_command_history.empty() && console_command_history.back() == cmd) 
		return;

	console_command_history.push_back(cmd);

	if (console_command_history.size() > 1000) 
		console_command_history.erase(console_command_history.begin());

	// Reset position to the bottom.
	history_pos = -1; 
}

void Debugger::UpdateTextEditorBreakpoints()
{
	TextEditor::Breakpoints bps;
	for (auto& breakpoint : breakpoints)
	{
		if (breakpoint.source_file == selected_source_file)
		{
			auto& bp = bps[breakpoint.line] = {};
			bp.mLine = breakpoint.line;
			bp.mEnabled = breakpoint.enabled;
		}
	}
	text_editor.SetBreakpoints(std::move(bps));
}

void Debugger::SetSourceFile(const SourceFile* source_file)
{
	if (selected_source_file == source_file)
		return;

	selected_source_file = source_file;
	text_editor.SetText(source_file ? source_file->contents : "");

	if (!source_file)
	{
		text_editor.SetBreakpoints({});
		text_editor.SetExecutableLines({});
		return;
	}

	UpdateTextEditorBreakpoints();

	std::vector<bool>* executable_lines = nullptr;
	if (auto r = source_line_can_have_breakpoint_map.find(source_file); r != source_line_can_have_breakpoint_map.end())
	{
		executable_lines = &r->second;
	}
	else
	{
		auto& new_lines = source_line_can_have_breakpoint_map[source_file];
		new_lines.resize(text_editor.GetTotalLines());
		executable_lines = &new_lines;

		int source_file_index = zasm_debug_data.getSourceFileIndex(source_file);
		auto& line_table = zasm_debug_data.getLineTable();
		bool first = true;
		for (auto& it : line_table)
		{
			if (it.file_index == source_file_index)
			{
				new_lines[it.line_number - 1] = true;
				// Prevent function declarations (which is what the prologue maps to) from being a
				// breakpoint target - unless the body is on that same line.
				if (it.is_prologue_end && !first && (&it-1)->line_number != it.line_number)
					new_lines[(&it-1)->line_number - 1] = false;
			}
			first = false;
		}
	}
	text_editor.SetExecutableLines(*executable_lines);
}

void Debugger::SetSourceFileAndLine(const SourceFile* source_file, int line)
{
	SetSourceFile(source_file);
	text_editor.SetCursorPosition({line - 1, 0});
	ImGui::SetWindowFocus("EditorPane");
}

void Debugger::UpdateActiveScripts()
{
	size_t idx = 0;

	for (auto& named_data : active_object_dtor_script_datas)
	{
		if (idx >= active_scripts.size())
			active_scripts.emplace_back();

		ActiveScript& script = active_scripts[idx];
		script.data = named_data->data.get();
		script.name = named_data->name;
		script.sprite_id = 0;

		idx++;
	}

	for (auto& data : scriptEngineDatas | std::views::values)
	{
		if (!data.initialized)
			continue;

		if (idx >= active_scripts.size())
			active_scripts.emplace_back();

		ActiveScript& script = active_scripts[idx];
		script.data = &data;
		script.name.clear();
		if (auto s = get_own_sprite(&data.ref, data.script_type))
			script.sprite_id = s->getUID();
		else
			script.sprite_id = 0;

		// Write directly into the existing buffer.
		fmt::format_to(std::back_inserter(script.name), "{} ({})",
			FFCore.GetScriptName(data.script_type, data.script_num),
			GetScriptTypeName(data.script_type));

		idx++;
	}

	active_scripts.resize(idx);
	selected_script = nullptr;
}

void Debugger::SetState(State new_state, bool finish_prologue)
{
	extern refInfo *ri;
	extern script_data* curscript;

	if (!curscript || !ri)
		return;

	// The hit values only apply while paused on that breakpoint. PlayUntil is excluded because
	// it's an internal state used to finish a function prologue before actually pausing.
	if (new_state != State::Paused && new_state != State::PlayUntil)
	{
		for (auto& bp : value_breakpoints)
		{
			if (!bp.hit_value_display.empty() || !bp.hit_value_prev_display.empty())
			{
				bp.hit_value_display.clear();
				bp.hit_value_prev_display.clear();
				breakpoints_dirty = true;
			}
		}
	}

	state = new_state;
	target_state = new_state;
	last_ri = nullptr;
	last_source_file = nullptr;
	current_stack_trace = std::nullopt;
	last_line = 0;
	last_retsp = 0;
	selected_scope = nullptr;
	selected_stack_frame_index = 0;
	// The selected script is only inspected while paused. Once running, its ScriptEngineData can be
	// destroyed (e.g. its sprite dies), but watches still evaluate.
	selected_script = nullptr;
	vm.current_data = nullptr;
	vm.current_frame_index = 0;
	playing_last_update_time = {};

	if (state == State::Playing)
		return;

	current_stack_trace = FFCore.create_stack_trace(ri);

	// TODO: it'd be cool to focus the debugger display window, but not possible w/ allegro.

	if (current_stack_trace)
	{
		last_ri = ri;
		last_source_file = current_stack_trace->frames.front().source_file;
		last_line = current_stack_trace->frames.front().line;
		last_retsp = ri->retsp;
		if (state == State::Paused)
			SetSourceFileAndLine(last_source_file, last_line);
	}
	else if (state != State::Paused)
	{
		state = State::Playing;
	}

	if (state != State::Paused)
		return;

	UpdateActiveScripts();

	for (auto& active_script : active_scripts)
	{
		if (&active_script.data->ref == ri)
		{
			active_script.name = "*" + active_script.name;
			selected_script = &active_script;
			vm.current_data = selected_script->data;
			break;
		}
	}

	const DebugScope* scope = zasm_debug_data.resolveScope(ri->pc);
	const DebugScope* fn_scope = zasm_debug_data.resolveFunctionScope(ri->pc);

	// If paused at the first instruction of a function, temporarily resume until the prologue
	// finishes. Otherwise parameters will not resolve correctly.
	if (finish_prologue && fn_scope && ri->pc == fn_scope->start_pc)
	{
		pc_t prologue_end = zasm_debug_data.findFunctionPrologueEnd(fn_scope);
		if (ri->pc != prologue_end)
		{
			state = target_state = State::PlayUntil;
			pc_until = prologue_end;
			return;
		}
	}

	selected_scope = scope;
	UpdateVariables();
}

void Debugger::RequestState(State new_state)
{
	if (new_state == target_state)
		return;

	target_state = new_state;
	close_all_menu();
	system_menu_close_requested = true;
}

void Debugger::SetSelectedScriptIndex(int index)
{
	// An evaluated expression may have destroyed it since it was listed.
	if (!FindRunningScriptData(&active_scripts[index].data->ref))
		return;

	selected_script = &active_scripts[index];
	current_stack_trace = FFCore.create_stack_trace(&selected_script->data->ref, selected_script->data->ret_stack);
	selected_stack_frame_index = 0;
	vm.current_data = selected_script->data;
	vm.current_frame_index = 0;

	if (current_stack_trace && !current_stack_trace->frames.empty())
	{
		selected_scope = zasm_debug_data.resolveScope(current_stack_trace->frames[0].pc);
		SetSourceFileAndLine(current_stack_trace->frames.front().source_file, current_stack_trace->frames.front().line);
	}
	else
	{
		selected_scope = nullptr;
	}

	UpdateVariables();
}

void Debugger::SetSelectedStackFrameIndex(int index)
{
	// Rows don't map 1:1 to call frames: repeated frames are elided into a single marker row,
	// and frames without debug info are left out.
	const StackFrame& frame = current_stack_trace->frames[index];
	if (frame.depth < 0)
		return;

	selected_stack_frame_index = index;
	selected_scope = zasm_debug_data.resolveScope(frame.pc);
	vm.current_frame_index = frame.depth;
	UpdateVariables();
}

std::optional<Variable> Debugger::GetHoveredVariable(const std::string& line, int index)
{
	std::string expression = find_expression_at(line, index);
	if (expression.empty())
		return std::nullopt;

	// Hovering over code must not run any of it.
	auto node = ExpressionParser{expression}.parseExpression();
	if (!node || has_side_effects(node->get()))
		return std::nullopt;

	// Resolve it from the selected scope, like a script does. Looking for the name in the variables
	// panel could find another that this one shadows.
	auto value = Evaluate(expression, true);
	if (!value || value->type->isVoid(zasm_debug_data))
		return std::nullopt;

	return CreateVariableFromValue(expression, *value);
}

void Debugger::UpdateVariables()
{
	variables_version++;
	variable_groups.clear();

	variable_groups.reserve(4);
	auto& local_group = variable_groups.emplace_back("Local");
	auto& class_group = variable_groups.emplace_back("Class");
	auto& script_group = variable_groups.emplace_back("Script");
	auto& global_group = variable_groups.emplace_back("Global");

	const DebugScope* scope = selected_scope;
	bool crossed_static_fn = false;
	while (scope)
	{
		ExpressionEvaluator eval{zasm_debug_data, scope, vm};
		auto symbols = zasm_debug_data.getChildSymbols(scope);

		for (auto symbol : symbols)
		{
			if (symbol->flags & SYM_FLAG_HIDDEN)
				continue;

			// Instance variables have no instance to read from when the
			// paused function is static.
			if (crossed_static_fn && (symbol->storage == LOC_CLASS || symbol->storage == LOC_SCRIPT_INSTANCE))
				continue;

			DebugValue value = eval.readSymbol(symbol);
			Variable var = CreateVariableFromValue(symbol->name, value);
			var.symbol = symbol;

			if (symbol->storage == LOC_GLOBAL)
			{
				var.name = zasm_debug_data.getFullSymbolName(symbol);
				// Watches and breakpoints are added by this name.
				if (zasm_debug_data.resolveSymbol(var.name, selected_scope) != symbol)
					var.name = "::" + var.name;
			}

			if (scope->tag == TAG_CLASS)
				class_group.variables.push_back(var);
			else if (scope->tag == TAG_ROOT || scope->tag == TAG_FILE || scope->tag == TAG_NAMESPACE)
				global_group.variables.push_back(var);
			else if (scope->tag == TAG_SCRIPT)
				script_group.variables.push_back(var);
			else
				local_group.variables.push_back(var);
		}

		if (scope->parent_index == -1)
			break;

		if (scope->tag == TAG_FILE)
			break;

		if (scope->tag == TAG_FUNCTION && (scope->flags & SCOPE_FLAG_STATIC_FN))
			crossed_static_fn = true;

		scope = &zasm_debug_data.scopes[scope->parent_index];
	}

	watch_variables.clear();
	for (auto& watch : watches)
	{
		if (watch.expression.empty())
		{
			Variable var = CreateVariableFromValue(watch.value_label, watch.value);
			watch_variables.push_back(var);
		}
		else if (auto v = Evaluate(watch.expression, true))
		{
			Variable var = CreateVariableFromValue(watch.expression, v.value());
			watch_variables.push_back(var);
		}
		else
		{
			DebugValue value{0, &BasicTypes[TYPE_VOID]};
			ImU32 color = (ImU32)text_editor.GetPalette()[(int)TextEditor::PaletteIndex::ErrorMarker];
			watch_variables.emplace_back(value, watch.expression, "not available", color);
		}
	}
}

void Debugger::FetchChildren(Variable& var)
{
	if (var.children_populated)
		return;

	var.children_populated = true;

	if (var.value.type->tag == TYPE_ARRAY)
	{
		auto* array = checkArray(var.value.raw_value, true);
		if (!array) return;

		if (auto values = vm.readArray(var.value))
		{
			// Named by the index scripts use, which starts at 1 for 1-indexed internal arrays:
			// the name is also what watches and value breakpoints evaluate.
			int first = ArrayManager(var.value.raw_value).first_index();
			for (int i = 0; i < values->size(); i++)
			{
				Variable child = CreateVariableFromValue(fmt::format("[{}]", i + first), values->at(i));
				child.color = var.color;
				var.children.push_back(std::move(child));
			}
		}
	}
	else if (var.value.type->tag == TYPE_CLASS)
	{
		const DebugScope* class_scope = &zasm_debug_data.scopes[var.value.type->extra];

		if (IsNull(var.value.raw_value, class_scope->name))
			return;

		if (class_scope->inheritance_index != -1)
		{
			const DebugScope* parent_class_scope = &zasm_debug_data.scopes[class_scope->inheritance_index];
			DebugValue this_value{var.value.raw_value, zasm_debug_data.getTypeForScope(parent_class_scope)};
			Variable child(this_value, parent_class_scope->name, "this", var.color);
			child.is_synthetic = true;
			child.is_expandable = true;
			var.children.push_back(child);
		}

		auto symbols = zasm_debug_data.getChildSymbols(class_scope);
		for (auto symbol : symbols)
		{
			if (symbol->flags & SYM_FLAG_HIDDEN)
				continue;

			if (auto v = vm.readObjectMember(var.value, symbol))
			{
				// Strips const from the member's declared type, like for any variable.
				Variable child = CreateVariableFromValue(symbol->name, v.value());
				child.color = var.color;
				child.symbol = symbol;
				var.children.push_back(std::move(child));
			}
		}
	}
}

std::expected<DebugValue, std::string> Debugger::Evaluate(std::string expression, bool suppress_engine_errors)
{
	extern refInfo *ri;

	const DebugScope* scope = selected_scope ? selected_scope : &zasm_debug_data.scopes[0];
	ExpressionEvaluator eval{zasm_debug_data, scope, vm};
	ExpressionParser parser{expression};

	auto node = parser.parseExpression();
	if (!node)
		return std::unexpected(node.error());

	vm.suppress_errors_in_sandbox = suppress_engine_errors;
	ScopeExitHandler restore_suppress([&]{ vm.suppress_errors_in_sandbox = true; });

	// The expression may destroy the selected script, even if it fails.
	ScopeExitHandler deselect_destroyed_script([&]{
		if (selected_script && !vm.current_data)
		{
			selected_script = nullptr;
			selected_scope = nullptr;
		}
	});

	try {
		return eval.evaluate(node.value());
	} catch (const std::exception& e) {
		return std::unexpected(e.what());
	}
}

// Returns a one-line summary of a value without recursing into arrays or class members.
// Scalars print their value; arrays print "Array[n]"; class instances print the type name.
std::string Debugger::ValueToStringSummary(DebugValue value)
{
	value.type = value.type->asNonConst(zasm_debug_data);
	auto type = value.type;

	if (value.type->isVoid(zasm_debug_data))
		return "";

	if (type->isBool(zasm_debug_data))
		return value.raw_value ? "true" : "false";

	if (type->isLong(zasm_debug_data))
		return fmt::format("{}L", value.raw_value);

	if (type->isFixed(zasm_debug_data))
	{
		int64_t whole = value.raw_value / FIXED_ONE;
		int64_t frac = std::abs(value.raw_value % FIXED_ONE);
		const char* sign = (value.raw_value < 0) ? "-" : "";
		return fmt::format("{}{}.{:04}", sign, std::abs(whole), frac);
	}

	if (type->isEnum(zasm_debug_data))
	{
		auto scope = &zasm_debug_data.scopes[type->extra];
		auto symbols = zasm_debug_data.getChildSymbols(scope);
		bool isFixed = !type->isLongValued(zasm_debug_data);
		if (type->tag == TYPE_BITFLAGS && value.raw_value != 0 && (!isFixed || (value.raw_value % FIXED_ONE) == 0))
		{
			std::string result;
			// Divide while still signed: a negative value (ex. `~FLAG`) must keep its bits.
			uint32_t remaining = isFixed ? value.raw_value / FIXED_ONE : value.raw_value;
			for (auto s : symbols)
			{
				uint32_t flag = isFixed ? s->offset / FIXED_ONE : s->offset;

				if (flag == 0) continue;

				bool isPowerOfTwo = (flag & (flag - 1)) == 0;
				if (!isPowerOfTwo) continue;

				if ((remaining & flag) == flag)
				{
					if (!result.empty()) 
						result += " | ";

					result += s->name;
					remaining &= ~flag;
				}
			}

			if (remaining != 0)
			{
				if (!result.empty()) 
					result += " | ";

				char hex[16];
				std::snprintf(hex, sizeof(hex), "0x%X", remaining);
				result += hex;
			}

			return fmt::format("({}) {}", scope->name, result);
		}
		else
		{
			for (auto s : symbols)
			{
				if (s->offset == value.raw_value)
					return fmt::format("({}) {}", scope->name, s->name);
			}
		}

		DebugValue value_as_number{value.raw_value, &BasicTypes[isFixed ? TYPE_INT : TYPE_LONG]};
		return fmt::format("({}) {}", scope->name, ValueToStringSummary(value_as_number));
	}

	if (type->isString(zasm_debug_data))
	{
		if (!value.raw_value)
			return "null";

		if (auto s = vm.readString(value.raw_value))
		{
			util::replstr(s.value(), "\n", "\\n");
			return fmt::format("\"{}\"", s.value());
		}

		return "invalid";
	}

	if (type->isArray(zasm_debug_data))
	{
		if (!value.raw_value)
			return "null (Array)";

		if (auto size = vm.readArraySize(value))
			return fmt::format("Array[{}]", size.value());

		return "invalid (Array)";
	}

	if (type->isClass(zasm_debug_data))
	{
		const DebugScope* class_scope = &zasm_debug_data.scopes[type->extra];
		if (IsNull(value.raw_value, class_scope->name)) return fmt::format("null ({})", class_scope->name);

		return class_scope->name;
	}

	return fmt::format("{}", value.raw_value);
}

struct Debugger::PrintState
{
	// The arrays and objects currently being printed, outermost first. Each is its kind (-1 for an
	// array, else its class - they have separate ids) and id.
	std::vector<std::pair<int, int>> printing;
	// How many more arrays and objects may be printed in full. Values that share many arrays and
	// objects would otherwise print each of them again for every path there is to it.
	int remaining = 2000;

	// Whether to print this array or object in full, rather than as "...": not if it contains
	// itself. If so, pop it from `printing` when done.
	bool enter(std::pair<int, int> key)
	{
		if (util::contains(printing, key) || remaining-- <= 0)
			return false;

		printing.push_back(key);
		return true;
	}
};

// Returns a full recursive expansion of a value: scalars as in ValueToStringSummary, arrays with
// all elements listed, class instances with all member fields expanded.
// opts controls multiline formatting, array elision after 3 elements, and skipping deprecated
// members.
std::string Debugger::ValueToStringFull(DebugValue value, ValueStringOptions opts)
{
	PrintState state;
	int depth = 0;
	return ValueToStringHelper(value, opts, depth, state);
}

std::string Debugger::ValueToStringTooltip(DebugValue value)
{
	ValueStringOptions opts{.newlines = true, .elide_arrays = true, .exclude_deprecated = true, .compact_fields = false, .elide_zero_values = false};
	auto* type = value.type->asNonConst(zasm_debug_data);
	if (type->isArray(zasm_debug_data))
		opts.elide_arrays = false;
	if (type->isClass(zasm_debug_data))
	{
		int eligible_count = 0;
		for (auto sym : zasm_debug_data.getClassMembers(&zasm_debug_data.scopes[type->extra]))
			if (!(sym->flags & SYM_FLAG_DEPRECATED))
				eligible_count++;
		opts.elide_zero_values = eligible_count > 20;
		opts.compact_fields = eligible_count > 100;
	}

	return ValueToStringFull(value, opts);
}

std::string Debugger::ValueToStringHelper(DebugValue value, ValueStringOptions opts, int depth, PrintState& state)
{
	value.type = value.type->asNonConst(zasm_debug_data);
	int raw_value = value.raw_value;

	if (value.type->isVoid(zasm_debug_data))
		return "";

	if (value.type->isBool(zasm_debug_data) || value.type->isLong(zasm_debug_data) || value.type->isFixed(zasm_debug_data) || value.type->isEnum(zasm_debug_data))
		return ValueToStringSummary(value);

	if (value.type->isString(zasm_debug_data))
		return ValueToStringSummary(value);

	if (value.type->isArray(zasm_debug_data))
	{
		if (!raw_value) return "null (Array)";

		if (!state.enter({-1, raw_value}))
			return "...";
		ScopeExitHandler leave([&]{ state.printing.pop_back(); });

		auto values = vm.readArray(value);
		if (!values) return "invalid (Array)";
		if (values->empty()) return "{}";

		if (opts.elide_arrays)
			return ValueToStringSummary(value);

		std::string result = "{";

		if (opts.newlines)
		{
			// Determine if this is a "Simple" array (numbers/bools) that can be packed tightly on one
			// line.
			bool is_simple_type = false;
			const DebugType* elem_type = values->at(0).type->asNonConst(zasm_debug_data);
			is_simple_type = elem_type->isBool(zasm_debug_data) ||
							elem_type->isFixed(zasm_debug_data) ||
							elem_type->isLong(zasm_debug_data) ||
							elem_type->isUntyped(zasm_debug_data);

			// Increase indentation for the contents.
			std::string indent( (depth + 1) * 2, ' ');
			std::string closing_indent( depth * 2, ' ');

			result += "\n" + indent;
			int current_line_len = indent.length();
			const int max_line_len = 80;

			for (size_t i = 0; i < values->size(); i++)
			{
				std::string item_str = ValueToStringHelper(values->at(i), opts, depth + 1, state);
				if (i < values->size() - 1) item_str += ", ";

				// If it's a complex type, it usually has its own newlines, so we just append.
				// If it's a simple type, we check if we need to wrap.
				if (is_simple_type)
				{
					// Check if adding this item would exceed the limit
					if (current_line_len + item_str.length() > max_line_len)
					{
						result += "\n" + indent;
						current_line_len = indent.length();
					}
					result += item_str;
					current_line_len += item_str.length();
				}
				else
				{
					result += item_str;
					if (i < values->size() - 1)
					{
						result += "\n" + indent;
						current_line_len = indent.length();
					}
				}
			}
			result += "\n" + closing_indent + "}";
		}
		else
		{
			std::vector<std::string> parts;
			for (size_t i = 0; i < values->size(); i++)
				parts.push_back(ValueToStringHelper(values->at(i), opts, depth + 1, state));

			result += fmt::format("{}", fmt::join(parts, ", "));
			result += "}";
		}

		return result;
	}

	if (value.type->isClass(zasm_debug_data))
	{
		const DebugScope* class_scope = &zasm_debug_data.scopes[value.type->extra];

		if (IsNull(value.raw_value, class_scope->name))
		{
			int null_value = GetClassNullValue(class_scope->name);
			if (null_value != 0)
				return fmt::format("null ({})", null_value);
			return "null";
		}

		if (!state.enter({(int)value.type->extra, raw_value}))
			return "...";
		ScopeExitHandler leave([&]{ state.printing.pop_back(); });

		auto symbols = zasm_debug_data.getClassMembers(class_scope);
		std::string result = std::string(class_scope->name) + " {";

		if (opts.newlines)
		{
			std::string indent( (depth + 1) * 2, ' ');
			std::string closing_indent( depth * 2, ' ');
			const int max_col = 50;

			// Collect all field strings so we know which ones are single-line.
			struct Field { std::string name; std::string value_str; };
			std::vector<Field> fields;

			auto is_zero_or_default = [&](DebugValue v) {
				auto type = v.type->asNonConst(zasm_debug_data);
				if (type->isArray(zasm_debug_data))
				{
					if (!v.raw_value) return true;
					auto elems = vm.readArray(v);
					return elems && elems->empty();
				}
				if (type->isClass(zasm_debug_data))
				{
					const DebugScope* cs = &zasm_debug_data.scopes[type->extra];
					return IsNull(v.raw_value, cs->name);
				}
				return v.raw_value == 0;
			};

			int elided_zero_count = 0;
			for (auto symbol : symbols)
			{
				if (symbol->flags & SYM_FLAG_HIDDEN)
					continue;
				if (opts.exclude_deprecated && (symbol->flags & SYM_FLAG_DEPRECATED))
					continue;
				if (auto v = vm.readObjectMember(value, symbol))
				{
					DebugValue& member_value = v.value();
					if (opts.elide_zero_values && is_zero_or_default(member_value))
					{
						elided_zero_count++;
						continue;
					}
					fields.push_back({symbol->name, ValueToStringHelper(member_value, opts, depth + 1, state)});
				}
			}

			int current_line_len = 0;
			for (size_t i = 0; i < fields.size(); i++)
			{
				auto& field = fields[i];
				std::string item = field.name + " = " + field.value_str;
				if (i < fields.size() - 1) item += ",";

				bool is_multiline = item.contains('\n');

				if (!opts.compact_fields || is_multiline || current_line_len == 0)
				{
					result += "\n" + indent;
					current_line_len = (int)indent.size();
				}
				else if (current_line_len + 1 + (int)item.size() > max_col)
				{
					result += "\n" + indent;
					current_line_len = (int)indent.size();
				}
				else
				{
					result += " ";
					current_line_len += 1;
				}

				result += item;
				current_line_len += (int)item.size();

				if (is_multiline)
					current_line_len = 0;
			}

			if (elided_zero_count > 0)
				result += "\n" + indent + fmt::format("... {} elided vars (0, false, null, or an empty array)", elided_zero_count);
			result += "\n" + closing_indent + "}";
		}
		else
		{
			std::vector<std::string> parts;
			for (auto symbol : symbols)
			{
				if (symbol->flags & SYM_FLAG_HIDDEN)
					continue;
				if (opts.exclude_deprecated && (symbol->flags & SYM_FLAG_DEPRECATED))
					continue;

				if (auto v = vm.readObjectMember(value, symbol))
				{
					DebugValue& member_value = v.value();
					std::string val_str = ValueToStringHelper(member_value, opts, depth + 1, state);
					parts.push_back(symbol->name + " = " + val_str);
				}
			}

			result += fmt::format("{}", fmt::join(parts, ", ")) + "}";
		}

		return result;
	}

	return fmt::format("{}", raw_value);
}

Variable Debugger::CreateVariableFromValue(const std::string& name, DebugValue value)
{
	value.type = value.type->asNonConst(zasm_debug_data);

	Variable var{};
	var.name = name;
	var.value = value;
	var.value_str = ValueToStringSummary(value); 
	var.color = GetColorForType(text_editor.GetPalette(), value.type);

	bool is_expandable_type = (value.type->tag == TYPE_ARRAY && value.type->extra != TYPE_CHAR32) || value.type->tag == TYPE_CLASS;
	var.is_expandable = is_expandable_type && !IsNull(value.raw_value, zasm_debug_data.getTypeName(value.type));

	return var;
}

static void WaitWhilePaused()
{
	while (debugger && debugger->state == Debugger::State::Paused)
	{
		if (debugger->target_state != debugger->state)
			debugger->SetState(debugger->target_state);

		update_hw_screen();
	}
}

void zscript_debugger_exec(pc_t pc)
{
	extern refInfo *ri;

	if (!debugger || !zasm_debug_data.exists())
		return;

	if (debugger->target_state != debugger->state)
		debugger->SetState(debugger->target_state);

	if (debugger->state == Debugger::State::PlayUntil)
	{
		if (ri->pc != debugger->pc_until)
			return;

		debugger->SetState(Debugger::State::Paused);
	}
	else
	{
		// Check both kinds of breakpoints - even if a line breakpoint already pauses, the value
		// breakpoints must still observe this instruction, both so their state stays current and
		// so every one that changed gets its hit values and flash.
		bool value_hit = debugger->CheckValueChangeBreakpoints(pc) != nullptr;
		bool line_hit = debugger->HasBreakpoint(pc);

		if (line_hit || value_hit)
		{
			auto [source_file, line] = line_hit ?
				zasm_debug_data.resolveLocationSourceFile(pc) :
				std::pair<const SourceFile*, int>{nullptr, 0};
			if (source_file)
				al_trace("Breakpoint hit: %s:%d\n", source_file->path.c_str(), line);
			debugger->FlashBreakpoints(source_file, line);
			debugger->SetState(Debugger::State::Paused);
		}
	}

	if (debugger->state == Debugger::State::StepOver && ri == debugger->last_ri && ri->retsp <= debugger->last_retsp)
	{
		auto [source_file, line] = zasm_debug_data.resolveLocationSourceFile(pc);
		if (source_file != debugger->last_source_file || line != debugger->last_line)
			debugger->SetState(Debugger::State::Paused);
	}

	if (debugger->state == Debugger::State::StepInto && ri == debugger->last_ri)
	{
		auto [source_file, line] = zasm_debug_data.resolveLocationSourceFile(pc);
		if (source_file != debugger->last_source_file || line != debugger->last_line)
			debugger->SetState(Debugger::State::Paused);
	}

	if (debugger->state == Debugger::State::StepOut && ri == debugger->last_ri)
	{
		if (ri->retsp < debugger->last_retsp)
			debugger->SetState(Debugger::State::Paused);
	}

	if (debugger->state == Debugger::State::Playing || debugger->state == Debugger::State::PlayUntil)
	{
		auto now = std::chrono::steady_clock::now();
		auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - debugger->playing_last_update_time);
		if (elapsed.count() >= 1000)
		{
			debugger->UpdateActiveScripts();
			debugger->UpdateVariables();
			debugger->playing_last_update_time = now;
		}
	}

	WaitWhilePaused();
}

void zscript_debugger_on_script_stop()
{
	if (zasm_debug_data.exists() && !script_is_within_debugger_vm)
		WaitWhilePaused();
}

void zscript_debugger_on_error()
{
	extern refInfo *ri;

	if (!debugger || !debugger->break_on_error || !zasm_debug_data.exists() || disable_script_error_logs)
		return;

	// Errors raised while the debugger itself evaluates an expression must not pause: that would
	// pause on the evaluation's temporary script state, and the pause re-reads variables (which
	// can raise more errors, recursing forever).
	if (script_is_within_debugger_vm)
		return;

	// The engine can log errors when no script is running, like when it draws what scripts queued
	// earlier. There is no script to pause then.
	bool is_script_running = script_run_depth > 0 || !active_object_dtor_script_datas.empty();
	if (!is_script_running || !FindRunningScriptData(ri))
		return;

	// The error may end the script, so don't wait for the prologue to finish.
	debugger->SetState(Debugger::State::Paused, false);
}

Debugger* zscript_debugger_open()
{
	if (!debugger)
	{
		debugger = std::make_unique<Debugger>();
		zscript_debugger_open_flag = true;
		// Only update the cfg value if the debugger wasn't opened via the CLI.
		if (!get_flag_bool("-debugger").has_value())
			zc_set_config("ZSCRIPT", "debugger", true);
	}

	return debugger.get();
}

Debugger* zscript_debugger_get_if_open()
{
	return debugger.get();
}

bool zscript_debugger_open_flag;

void zscript_debugger_clear()
{
	if (!debugger)
		return;

	debugger->Save();
	debugger->Clear();
}

void zscript_debugger_init()
{
#ifdef __EMSCRIPTEN__
	return;
#endif

	if (is_feature_enabled("-debugger", "ZSCRIPT", "debugger", false) && !jit_is_enabled())
	{
		zscript_debugger_open();
		if (auto main_display = all_get_display())
			zalleg_bring_window_to_foreground(main_display);
	}

	if (!debugger)
		return;

	debugger->Init();
}

void zscript_debugger_update()
{
	if (!debugger)
		return;

	// A step only ends within the script being stepped. If that script ended first, it never
	// will, so stop stepping.
	bool is_stepping = debugger->state == Debugger::State::StepOver || debugger->state == Debugger::State::StepInto || debugger->state == Debugger::State::StepOut || debugger->state == Debugger::State::PlayUntil;
	if (is_stepping && debugger->target_state == debugger->state && !FindRunningScriptData(debugger->last_ri))
		debugger->SetState(Debugger::State::Playing);

	if (!zscript_debugger_gui_update(debugger.get()))
		zscript_debugger_close();
}

void zscript_debugger_shutdown()
{
	if (!debugger)
		return;

	debugger->DestroyGui();
	debugger.reset();
}

void zscript_debugger_close()
{
	// Only update the cfg value if the debugger wasn't opened via the CLI.
	if (!get_flag_bool("-debugger").has_value())
		zc_set_config("ZSCRIPT", "debugger", false);
	debugger->Save();
	debugger.reset();
	zscript_debugger_open_flag = false;
}

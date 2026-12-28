#pragma once

#include "imgui.h"
#include <expected>
#include "components/zasm/eval.h"
#include "components/zasm/pc.h"
#include "zc/debugger/vm.h"
#include "zc/ffscript.h"
#include "../third_party/ImGuiColorTextEdit/src/TextEditor.h"
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct ValueStringOptions
{
	bool newlines = false;
	bool elide_arrays = false;
	bool exclude_deprecated = false;
	bool compact_fields = false;
	bool elide_zero_values = false;
};

struct FileNode
{
	std::string name;
	bool isFolder = false;
	const SourceFile* data = nullptr; // null if folder.
	std::map<std::string, FileNode> children;
};

struct Variable;

struct ConsoleMessage 
{
    std::string body;
    std::unique_ptr<StackTrace> stack_trace;
	std::unique_ptr<Variable> variable;
};

struct Breakpoint
{
	enum class Type
	{
		Error = -2,
		ScriptStart = -1,
		Normal = 0,
		ValueChange = 1,
	};

	Type type = Type::Normal;
	const SourceFile* source_file = nullptr;
	int line = 0;
	pc_t pc = 0;
	bool enabled = true;

	// The rest are only for Type::ValueChange, which pauses when the expression's value changes.
	std::string expression;
	std::shared_ptr<ExprNode> parsed_expression;
	// Last successfully resolved value. Scalars compare on the raw value; arrays and class
	// instances compare on the serialized string, so content changes are noticed even when the
	// pointer stays the same.
	std::optional<int32_t> last_value;
	std::optional<std::string> last_value_serialized;
	std::string last_value_display;
	// The call, script and object the last value was read from, for an expression that uses their
	// variables. Values from different ones aren't compared.
	struct ValueOwner
	{
		// The script and call depth of the call whose local variables were used.
		const refInfo* stack_ri = nullptr;
		uint32_t stack_retsp = 0;
		// The script whose instance variables were used.
		const refInfo* script_ri = nullptr;
		// The `this` object whose members were used.
		std::optional<int32_t> this_object;

		bool operator==(const ValueOwner&) const = default;
	};
	ValueOwner last_value_owner;
	// While paused due to this breakpoint, the new and previous values. Cleared on resume.
	std::string hit_value_display;
	std::string hit_value_prev_display;

	bool operator<(const Breakpoint& other) const
	{
		return pc < other.pc;
	}

	bool operator==(const Breakpoint& other) const
	{
		return pc == other.pc;
	}
};

struct Variable
{
	DebugValue value;
	std::string name;
	std::string value_str;
	ImU32 color;

	const DebugSymbol* symbol = nullptr;
	bool is_synthetic = false;
	bool is_expandable = false;
	bool children_populated = false;
	std::vector<Variable> children;
};

struct VariableGroup
{
	std::string label;
	std::vector<Variable> variables;
};

// Either displays the result of an expression, or an object defined by a value.
struct Watch
{
	std::string expression;
	std::string value_label;
	DebugValue value;
};

struct ActiveScript
{
	std::string name;
	ScriptEngineData* data;
	int sprite_id;
};

struct Debugger
{
	enum class State
	{
		Playing,
		Paused,
		PlayUntil,
		StepOver,
		StepInto,
		StepOut,
	};

	VM vm;
	ALLEGRO_DISPLAY* display;
	ALLEGRO_EVENT_QUEUE* queue;
	float dpi_scale = 1.0f;

	TextEditor text_editor;

	FileNode root_node;
	ActiveScript* selected_script = nullptr;
	std::vector<ActiveScript> active_scripts;
	std::optional<StackTrace> current_stack_trace;
	const SourceFile* selected_source_file = nullptr;
	int selected_stack_frame_index = 0;
	const DebugScope* selected_scope = nullptr;
	int highlight_sprite_id = 0;
	// True once the info-layer cheat overlays have been snapshotted for the current
	// pause. Reset when the debugger resumes. See zscript_debugger_gui_update.
	bool info_bmp_saved = false;
	std::deque<ConsoleMessage> console_logs;
	std::vector<std::string> console_command_history;
    int history_pos = -1; // -1 indicates "new expression" (bottom of history).
	bool console_scroll_to_bottom = false;
	std::vector<Breakpoint> breakpoints;
	std::vector<Breakpoint> breakpoints_deduped;
	std::vector<Breakpoint> value_breakpoints;
	bool break_on_new_script = false;
	bool break_on_error = false;
	bool breakpoints_dirty = true;
	std::vector<VariableGroup> variable_groups;
	std::vector<Watch> watches;
	std::vector<Variable> watch_variables;
	bool variables_dirty = false;
	// Incremented by every UpdateVariables.
	int variables_version = 0;
	std::map<const SourceFile*, std::vector<bool>> source_line_can_have_breakpoint_map;
	std::map<std::pair<std::string, int>, int> variable_name_to_imgui_id;
	int next_imgui_id = 0;

	State state = State::Playing;
	State target_state = State::Playing;
	// Set when the menus are closed for a state change, for System() to also leave its own loop.
	bool system_menu_close_requested = false;
	// Cache mapping the engine's current refInfo to its ScriptEngineData, used when evaluating
	// value-change breakpoints. See CheckValueChangeBreakpoints.
	const refInfo* value_bp_cached_ri = nullptr;
	ScriptEngineData* value_bp_cached_data = nullptr;
	// Set when a breakpoint pauses the debugger, so the Breakpoints panel can flash the rows that
	// caused it. A normal breakpoint is identified by source location (null if the pause wasn't
	// caused by one); value-change breakpoints flash via their own hit values.
	const SourceFile* hit_breakpoint_source_file = nullptr;
	int hit_breakpoint_line = 0;
	std::chrono::steady_clock::time_point hit_breakpoint_time;
	const refInfo* last_ri = nullptr;
	const SourceFile* last_source_file = nullptr;
	std::chrono::steady_clock::time_point playing_last_update_time;
	int last_line = 0;
	int last_retsp = 0;
	pc_t pc_until = 0;

	Debugger();
	~Debugger();

	void Clear();
	void Init();
	void Load();
	void Save();
	void InitGui();
	void DestroyGui();

	// Breakpoints.
	void AddBreakpoint(const SourceFile* source_file, int line, pc_t pc, bool enabled = true);
	void RemoveBreakpoint(pc_t pc);
	void RemoveBreakpoints();
	bool HasBreakpoint(pc_t pc);
	// Line and value-change breakpoints. "On script start" and "on error" are separate options.
	void SetAllBreakpointsEnabled(bool enabled);
	void AddValueChangeBreakpoint(std::string expression, bool enabled = true);
	void RemoveValueChangeBreakpoint(const std::string& expression);
	// Changes an existing value-change breakpoint's expression, clearing any remembered state.
	void EditValueChangeBreakpoint(const std::string& old_expression, std::string new_expression);
	bool HasValueChangeBreakpoint(const std::string& expression) const;
	// Sets the hit values on every enabled value-change breakpoint whose value changed, and
	// returns the first of them (else null).
	Breakpoint* CheckValueChangeBreakpoints(pc_t pc);
	// Starts the Breakpoints panel flash for a pause. source_file/line identify the normal
	// breakpoint that hit, if any.
	void FlashBreakpoints(const SourceFile* source_file, int line);

	// Watches.
	void AddWatchExpression(std::string expression);
	void AddWatchValue(DebugValue value, std::string label);
	void RemoveWatch(size_t index);
	void RemoveWatches();

	// Console messages.
	void AddConsoleMessageWithStackTrace(std::string message, StackTrace stack_trace);
	void AddConsoleMessage(std::string message);
	void AddConsoleDebugValue(std::string expression, DebugValue value);
	void AddToConsoleExpressionHistory(const std::string& cmd);

	// Flow control & State.
	void UpdateTextEditorBreakpoints();
	void SetSourceFile(const SourceFile* source_file);
	void SetSourceFileAndLine(const SourceFile* source_file, int line);
	void UpdateActiveScripts();
	// Pausing at the start of a function first runs its prologue, unless `finish_prologue` is false.
	void SetState(State new_state, bool finish_prologue = true);
	// Changes the state once a script next runs: only from within the script engine is there an
	// accurate call stack. Closes the system menus, so the game resumes and one can.
	void RequestState(State new_state);
	void SetSelectedScriptIndex(int index);
	void SetSelectedStackFrameIndex(int index);

	// Variable inspection.
	void UpdateVariables();
	void FetchChildren(Variable& var);
	// The variable (or member, like `Game->SubscreenSpeed`) to describe when hovering over the
	// character at `index` of a line of source code, if it is part of one.
	std::optional<Variable> GetHoveredVariable(const std::string& line, int index);
	std::expected<DebugValue, std::string> Evaluate(std::string expression, bool suppress_engine_errors);

	// Stringify values.
	std::string ValueToStringSummary(DebugValue value);
	std::string ValueToStringFull(DebugValue value, ValueStringOptions opts = {});
	std::string ValueToStringTooltip(DebugValue value);

private:
	struct PrintState;
	std::string ValueToStringHelper(DebugValue value, ValueStringOptions opts, int depth, PrintState& state);
	Variable CreateVariableFromValue(const std::string& name, DebugValue value);
	void RenderVariableNode(Variable& var, std::vector<Variable*>& parents);
};

Debugger* zscript_debugger_open();
Debugger* zscript_debugger_get_if_open();
// Mirrors whether the debugger instance exists; checked on every script
// engine entry, so kept as an inline-readable flag.
extern bool zscript_debugger_open_flag;
inline bool zscript_debugger_is_open()
{
	return zscript_debugger_open_flag;
}
ScriptEngineData* FindRunningScriptData(const refInfo* script_ri);
void zscript_debugger_clear();
void zscript_debugger_init();
void zscript_debugger_update();
void zscript_debugger_exec(pc_t pc);
// Called for every script error, before it is logged. Pauses if set to break on errors.
void zscript_debugger_on_error();
// Called when a script stops running, for now or for good, while its state still exists. If its last
// instruction paused the debugger (by an error), stays paused here: there is no next instruction for
// zscript_debugger_exec to do that before.
void zscript_debugger_on_script_stop();
void zscript_debugger_close();
// Destroys the debugger, window included, for process exit. Must run before allegro_exit:
// if the main display is destroyed while the debugger window exists, Allegro (on macOS) moves the
// main display's bitmaps to the debugger window, and their render-target state dangles.
void zscript_debugger_shutdown();

#include "base/about.h"
#include "zalleg/files.h"
#include "base/util.h"
#include "base/version.h"
#include "zalleg/zalleg.h"
#include "launcher/launcher_dialog.h"
#include "core/title_theme.h"
#include "core/zdefs.h"
#include "dialog/common.h"
#include "dialog/alert.h"
#include "dialog/alertfunc.h"
#include "dialog/info.h"
#include "gui/button.h"
#include "gui/tabpanel.h"
#include "launcher/theme_editor.h"
#include "launcher/launcher.h"
#include "base/process_management.h"
#include "launcher/launcher_dialog.h"
#include "gui/builder.h"
#include <cstring>
#include <fmt/format.h>

LauncherDialog::LauncherDialog(){}

#define LAUNCHER_EXIT_WARN false
static int32_t queue_revert = 0;

bool handle_close_btn_quit()
{
	if(close_button_quit)
	{
		#if LAUNCHER_EXIT_WARN
		exiting_program = alert_confirm("Exit", "Are you sure?");
		close_button_quit = false;
		return exiting_program;
		#else
		exiting_program = true;
		return true;
		#endif
	}
	return false;
}

int32_t LauncherDialog::launcher_on_tick()
{
	if(handle_close_btn_quit())
		return ONTICK_EXIT;
	if(queue_revert > 0)
	{
		if(!--queue_revert)
		{
			AlertDialog("Theme Check",
				"Would you like to revert?",
				[&](bool ret,bool)
				{
					if(ret)
					{
						reset_theme();
					}
					else
					{
						set_theme(tmp_themefile);
					}
				}, "Revert", "Keep", 60*4, true).show();
			pendDraw();
		}
	}
	return ONTICK_CONTINUE;
}

extern char zthemepath[4096];

//{ Lists
namespace GUI::Lists
{
	static const ListData snapshotFormatList
	{
		{ "BMP", 0 },
		{ "GIF", 1 },
		{ "JPEG", 2 },
		{ "PNG", 3 },
		{ "PCX", 4 },
		{ "TGA", 5 }
	};
	static const ListData bottom8PixelsList
	{
		{ "Default (qst)", 0 },
		{ "On", 1 },
		{ "Off", 2 }
	};
	static const ListData bottom8_list
	{
		{ "No Cover", 0 },
		{ "Pixelated Cover", 1 },
		{ "Normal Cover", 2 }
	};
	static const GUI::ListData invalidDataBGList
	{
		{ "X Out", 0 },
		{ "Static", 1 },
		{ "Checkerboard", 2 }
	};
	static const ListData frameRestSuggestList = ListData::numbers(false, 0, 3);

	static const ListData gfxDriverList
	{
		{ "Default", 0 },
		{ "Direct3D", 1 },
		{ "OpenGL", 2 }
	};
	
	static const ListData joystickDriverList
	{
		{ "SDL (default)", 0 },
#ifdef _WIN32
		{ "Native (XInput + DirectInput)", 1 },
		{ "DirectInput only", 2 },
		{ "XInput only", 3 },
#else
		{ "OS native", 1 },
#endif
	};

	static const ListData nameEntryList
	{
		{ "Keyboard", 0 },
		{ "Letter Grid", 1 },
		{ "Extended Letter Grid", 2 }
	};

	// Values match TitleTheme, and are saved as its names.
	static const ListData titleScreenList
	{
		{ "Seasonal", 0 },
		{ "Standard", 1 },
		{ "Halloween", 2 },
		{ "Christmas", 3 }
	};

	// Values match CrtFilterMode; labels match the player's Options > CRT Filter menu.
	static const ListData crtFilterList
	{
		{ "None", 0 },
		{ "Flat (crt-easymode)", 1 },
		{ "Curved (crt-geom)", 2 }
	};
	
	static const ListData resPresetList
	{
		{ "640x480", 2 },
		{ "960x720", 3 },
		{ "1280x960", 4 },
		{ "1600x1200", 5 }
	};

	static const ListData quickSlotList
	{
		{ "Disabled", 0 },
		{ "Slot 1", 1 },
		{ "Slot 2", 2 },
		{ "Slot 3", 3 },
		{ "Slot 4", 4 },
		{ "Slot 5", 5 },
		{ "Slot 6", 6 },
		{ "Slot 7", 7 },
		{ "Slot 8", 8 },
		{ "Slot 9", 9 },
		{ "Slot 10", 10 },
		{ "Slot 11", 11 },
		{ "Slot 12", 12 },
		{ "Slot 13", 13 },
		{ "Slot 14", 14 },
		{ "Slot 15", 15 }
	};

	static const ListData jitThreadsList
	{
		{ "All Available", -1 },
		{ "1/2 Available", -2 },
		{ "1/3 Available", -3 },
		{ "1/4 Available", -4 },
		{ "1", 1 },
		{ "2", 2 },
		{ "3", 3 },
		{ "4", 4 },
		{ "8", 8 },
		{ "Disabled", 0 }
	};

	static const GUI::ListData snapshotScaleList
	{
		{ "1x", 1 },
		{ "2x", 2 },
		{ "3x", 3 },
		{ "4x", 4 },
		{ "5x", 5 }
	};
}
//}

//{ Macros

//{ Checkbox
#define CONFIG_CHECKBOX(name, app, head, subhead, def) \
DummyWidget(), \
Checkbox( \
	text = name, hAlign = 0.0, \
	checked = zc_get_config(head,subhead,def,app)!=0, \
	onToggleFunc = [&](bool state) \
	{ \
		zc_set_config(head,subhead,state?1:0,app); \
	})

#define CONFIG_CHECKBOX_I(name, app, head, subhead, def, info) \
Button(forceFitH = true, text = "?", \
	onPressFunc = [&]() \
	{ \
		InfoDialog("Info",info).show(); \
	}), \
Checkbox( \
	text = name, hAlign = 0.0, \
	checked = zc_get_config(head,subhead,def,app)!=0, \
	onToggleFunc = [&](bool state) \
	{ \
		zc_set_config(head,subhead,state?1:0,app); \
	})
	
	
#define CONFIG_CHECKBOX_I_ZCL(name, head, subhead, def, info) \
Button(forceFitH = true, text = "?", \
	onPressFunc = [&]() \
	{ \
		InfoDialog("Info",info).show(); \
	}), \
Checkbox( \
	text = name, hAlign = 0.0, \
	checked = zc_get_config(head,subhead,def)!=0, \
	onToggleFunc = [&](bool state) \
	{ \
		zc_set_config(head,subhead,state?1:0); \
	})
//}

//{ Dropdown

//{ Standard
#define CONFIG_DROPDOWN_MINWIDTH 7_em
#define CONFIG_DROPDOWN(name, app, head, subhead, def, list) \
Label(text = name, hAlign = 1.0), \
DropDownList(data = list, \
	fitParent = true, \
	minwidth = CONFIG_DROPDOWN_MINWIDTH, \
	selectedValue = zc_get_config(head,subhead,def,app), \
	onSelectFunc = [&](int32_t val) \
	{ \
		zc_set_config(head,subhead,val,app); \
	} \
), \
DummyWidget()

#define CONFIG_DROPDOWN_I(name, app, head, subhead, def, list, info) \
Label(text = name, hAlign = 1.0), \
DropDownList(data = list, \
	fitParent = true, \
	minwidth = CONFIG_DROPDOWN_MINWIDTH, \
	selectedValue = zc_get_config(head,subhead,def,app), \
	onSelectFunc = [&](int32_t val) \
	{ \
		zc_set_config(head,subhead,val,app); \
	} \
), \
Button(forceFitH = true, text = "?", \
	onPressFunc = [&]() \
	{ \
		InfoDialog("Info",info).show(); \
	})
//}
//{ GFXDriver
#define GFXCARD_DROPDOWN_MINWIDTH 7_em
#define GFXCARD_DROPDOWN(name, app, head, subhead, def, list) \
Label(text = name, hAlign = 1.0), \
DropDownList(data = list, \
	fitParent = true, \
	minwidth = GFXCARD_DROPDOWN_MINWIDTH, \
	selectedValue = getGFXDriverID(zc_get_config(head,subhead,getGFXDriverStr(def),app)), \
	onSelectFunc = [&](int32_t val) \
	{ \
		if(val > -1) \
			zc_set_config(head,subhead,getGFXDriverStr(val),app); \
	} \
), \
DummyWidget()

#define GFXCARD_DROPDOWN_I(name, app, head, subhead, def, list, info) \
Label(text = name, hAlign = 1.0), \
DropDownList(data = list, \
	fitParent = true, \
	minwidth = GFXCARD_DROPDOWN_MINWIDTH, \
	selectedValue = getGFXDriverID(zc_get_config(head,subhead,getGFXDriverStr(def),app)), \
	onSelectFunc = [&](int32_t val) \
	{ \
		if(val > -1) \
			zc_set_config(head,subhead,getGFXDriverStr(val),app); \
	} \
), \
Button(forceFitH = true, text = "?", \
	onPressFunc = [&]() \
	{ \
		InfoDialog("Info",info).show(); \
	})
//}

#define JOYDRIVER_DROPDOWN_I(name, app, head, subhead, def, list, info) \
Label(text = name, hAlign = 1.0), \
DropDownList(data = list, \
	fitParent = true, \
	minwidth = GFXCARD_DROPDOWN_MINWIDTH, \
	selectedValue = getJoyDriverID(zc_get_config(head,subhead,getJoyDriverStr(def),app)), \
	onSelectFunc = [&](int32_t val) \
	{ \
		if(val > -1) \
			zc_set_config(head,subhead,getJoyDriverStr(val),app); \
	} \
), \
Button(forceFitH = true, text = "?", \
	onPressFunc = [&]() \
	{ \
		InfoDialog("Info",info).show(); \
	})

//}

//{ TextField
#define CONFIG_TEXTFIELD_MINWIDTH 7_em

#define CONFIG_TEXTFIELD_FL(name, app, head, subhead, def, _min, _max, _places) \
Label(text = name, hAlign = 1.0), \
TextField(fitParent = true, \
	minwidth = CONFIG_TEXTFIELD_MINWIDTH, \
	type = GUI::TextField::type::FIXED_DECIMAL, \
	bounds = {int32_t(_min*int32_t(pow(10, _places))), int32_t(_max*int32_t(pow(10, _places)))}, \
	val = zc_get_config(head, subhead, def, app)*int32_t(pow(10, _places)), \
	places = _places, \
	onValChangedFunc = [&](GUI::TextField::type,std::string_view,int32_t val) \
	{ \
		zc_set_config(head, subhead, val/double(pow(10, _places)), app); \
	}), \
DummyWidget()

#define CONFIG_TEXTFIELD(name, app, head, subhead, def, _min, _max) \
Label(text = name, hAlign = 1.0), \
TextField(fitParent = true, \
	minwidth = CONFIG_TEXTFIELD_MINWIDTH, \
	type = GUI::TextField::type::INT_DECIMAL, \
	bounds = {_min, _max}, val = zc_get_config(head, subhead, def, app), \
	onValChangedFunc = [&](GUI::TextField::type,std::string_view,int32_t val) \
	{ \
		zc_set_config(head, subhead, val, app); \
	}), \
DummyWidget()

#define L_CONFIG_TEXTFIELD(var, name, app, head, subhead, def, _min, _max) \
Label(text = name, hAlign = 1.0), \
var = TextField(fitParent = true, \
	minwidth = CONFIG_TEXTFIELD_MINWIDTH, \
	type = GUI::TextField::type::INT_DECIMAL, \
	bounds = {_min, _max}, val = zc_get_config(head, subhead, def, app), \
	onValChangedFunc = [&](GUI::TextField::type,std::string_view,int32_t val) \
	{ \
		zc_set_config(head, subhead, val, app); \
	}), \
DummyWidget()

#define CONFIG_TEXTFIELD_I(name, app, head, subhead, def, _min, _max, info) \
Label(text = name, hAlign = 1.0), \
TextField(fitParent = true, \
	minwidth = CONFIG_TEXTFIELD_MINWIDTH, \
	type = GUI::TextField::type::INT_DECIMAL, \
	bounds = {_min, _max}, val = zc_get_config(head, subhead, def, app), \
	onValChangedFunc = [&](GUI::TextField::type,std::string_view,int32_t val) \
	{ \
		zc_set_config(head, subhead, val, app); \
	}), \
Button(forceFitH = true, text = "?", \
	onPressFunc = [&]() \
	{ \
		InfoDialog("Info",info).show(); \
	})

//{ Helpers

/* _al_stricmp:
 *  Case-insensitive comparison of 7-bit ASCII strings.
 */
int _al_stricmp(const char *s1, const char *s2)
{
   int c1, c2;
   ASSERT(s1);
   ASSERT(s2);

   do {
      c1 = tolower((unsigned char)*(s1++));
      c2 = tolower((unsigned char)*(s2++));
   } while ((c1) && (c1 == c2));

   return c1 - c2;
}

//{ Graphics Card
#define CMP_GFX(str, val) \
if(!_al_stricmp(str,configstr)) \
	return val

#define STR_GFX(str, val) \
case val: \
	strcpy(gfx_card_buf, str); \
	break

int32_t getGFXDriverID(char const* configstr)
{
	CMP_GFX("Default", 0);
	CMP_GFX("Direct3D", 1);
	CMP_GFX("OpenGL", 2);
	return 0;
}

static char gfx_card_buf[10] = {0};
char const* getGFXDriverStr(int32_t id)
{
	switch(id)
	{
		STR_GFX("Default", 0);
		STR_GFX("Direct3D", 1);
		STR_GFX("OpenGL", 2);
		default: gfx_card_buf[0]=0; break;
	}
	return gfx_card_buf;
}
//}

//{ JoystickDriver
char const* getJoyDriverStr(int32_t id)
{
	switch(id)
	{
		case 1: return "native";
#ifdef _WIN32
		case 2: return "directinput";
		case 3: return "xinput";
#endif
		default: return "default";
	}
}
int32_t getJoyDriverID(char const* str)
{
	if(0 == strcmp(str, "native")) return 1;
#ifdef _WIN32
	if(0 == strcmp(str, "directinput")) return 2;
	if(0 == strcmp(str, "xinput")) return 3;
#endif
	return 0;
}
//}

//}

char theme_saved_filepath[4096] = {0};

bool LauncherDialog::load_theme(char const* themefile)
{
	if(themefile && fileexists(themefile))
	{
		load_themefile(themefile);
		pendDraw();
		return true;
	}
	return false;
}

#ifdef HAS_CURL

static bool has_checked_for_updates = false;
static bool found_new_update = false;
static std::string next_version;
static std::string next_asset_url;

static bool check_for_updates()
{
	if (has_checked_for_updates)
		return found_new_update;

	has_checked_for_updates = true;

	std::string output;
	bool success = run_and_get_output(locate_zapp_file(ZUPDATER_FILE), {
		"-headless",
		"-print-next-release",
	}, output);

	if (!success)
		return found_new_update = false;

	auto output_map = parse_output_map(output);
	if (!output_map.contains("tag_name"))
		return found_new_update = false;
	if (!output_map.contains("asset_url"))
		return found_new_update = false;

	next_version = output_map["tag_name"];
	next_asset_url = output_map["asset_url"];
	return found_new_update = next_version != getVersionString();
}

#endif

std::shared_ptr<GUI::Widget> LauncherDialog::view()
{
	using namespace GUI::Builder;
	using namespace GUI::Key;
	using namespace GUI::Props;
	using namespace GUI::Lists;

#ifdef HAS_CURL
	if (zc_get_config("ZLAUNCH", "check_for_updates", false, App::launcher))
		check_for_updates();
#endif

	queue_revert = 0;
	int rightmost;
	int bottommost;
	ALLEGRO_MONITOR_INFO info;

	std::shared_ptr<GUI::TabPanel> tabPanel;

	al_get_monitor_info(0, &info);
	rightmost = info.x2 - info.x1;
	bottommost = info.y2 - info.y1;
	
	rightmost=rightmost - 48;
	bottommost=bottommost - 48;
	window = Window(
		title = "",
		width = 0_px + zq_screen_w,
		height = 0_px + zq_screen_h,
		onClose = message::EXIT,
		use_vsync = true,
		onTick = [&](){return launcher_on_tick();},
		Column(
			tabPanel = TabPanel(
				focused = true,
				minwidth = zq_screen_w - 60_px,
				minheight = zq_screen_h - 100_px,
				onSwitch = [&](size_t oldind, size_t newind)
				{
#ifdef HAS_CURL
					if (newind == 5)
					{
						check_for_updates();
						lbl_latest_version->setText(found_new_update ?
							("Latest version: " + next_version) :
							fmt::format("You are on the latest version for this channel ({})", getReleaseChannel()));
						btn_download_update->setDisabled(!found_new_update);
						btn_release_notes->setDisabled(!found_new_update);
					}
#endif

					if(newind < 2 || newind >= 5) //not a theme tab
					{
						if(oldind < 2) return; //Already not a theme tab
						//Load the ZCL theme
						char const* themepath = zc_get_config("Theme","theme_filename","themes/mooshmood.ztheme");
						load_theme(themepath);
					}
					else
					{
						App a = App::launcher;
						if(newind == 3) a = App::zquest;
						else if(newind == 2) a = App::zelda;
						char const* themepath = zc_get_config("Theme","theme_filename","themes/mooshmood.ztheme", a);
						load_theme(themepath);
						strcpy(zthemepath, themepath);
						char path[4096] = {0};
						relativize_path(path, zthemepath);
						tf_theme[newind-2]->setText(path);
						btn_save[newind-2]->setDisabled(false);
						for(auto q = strlen(zthemepath)-1; q > 0 && !(zthemepath[q] == '/' || zthemepath[q] == '\\'); --q)
						{
							zthemepath[q] = 0;
						}
					}
				},
				TabRef(name = "ZC Player", Row(framed = true,
					Rows<2>(fitParent = true,
						CONFIG_CHECKBOX("Fullscreen",App::zelda,"zeldadx","fullscreen",0),
						CONFIG_CHECKBOX_I("Native File Dialog",App::zelda,"gui","native_file_dialog",1,"Use the file dialog provided by the OS for file select prompts."),
						CONFIG_CHECKBOX("Skip titlescreen",App::zelda,"zeldadx","skip_title",0),
						CONFIG_CHECKBOX_I("Reduce Flashing",App::zelda,"zeldadx","epilepsy_flash_reduction",0,"Turn down the intensity of a few different effects (not exhaustive)"),
						CONFIG_CHECKBOX("Disable Resizing",App::zelda,"gui","disable_window_resizing",0),
						CONFIG_CHECKBOX("Cap FPS",App::zelda,"zeldadx","throttlefps",1),
						CONFIG_CHECKBOX("Show FPS",App::zelda,"zeldadx","showfps",0),
						CONFIG_CHECKBOX("Show Game Time",App::zelda,"zeldadx","showtime",0),
						CONFIG_CHECKBOX("Cont. Heart Beep",App::zelda,"zeldadx","heart_beep",0),
						CONFIG_CHECKBOX("Disable Sound",App::zelda,"zeldadx","nosound",0),
						CONFIG_CHECKBOX_I("Replay New Saves",App::zelda,"zeldadx","replay_new_saves",0,"Starting a new game will prompt recording to a .zplay file"),
						CONFIG_CHECKBOX_I("Replay Upload",App::zelda,"zeldadx","replay_upload",0,"Upload .zplay files for debugging. No more than once a week replay files are automatically uploaded when the program exits."),
						CONFIG_CHECKBOX_I("Replay Debug",App::zelda,"zeldadx","replay_debug",0,"Record debug information when making a .zplay file")
					),
					Rows<2>(fitParent = true,
						CONFIG_CHECKBOX("Force-reload Quest Icons",App::zelda,"zeldadx","reload_game_icons",0),
						CONFIG_CHECKBOX("Click to Freeze",App::zelda,"zeldadx","clicktofreeze",1),
						CONFIG_CHECKBOX_I("Quickload Last Quest",App::zelda,"zeldadx","quickload_last",0,"Unless 'Quickload Slot' is set, this will load the last quest played immediately upon launching."),
						CONFIG_CHECKBOX_I("Autosave Window Size Changes",App::zelda,"zeldadx","save_drag_resize",0,"Makes any changes to the window size by dragging get saved for whenever you open the program next."),
						CONFIG_CHECKBOX_I("Lock Aspect Ratio On Resize",App::zelda,"zeldadx","drag_aspect",1,"Makes any changes to the window size by dragging get snapped to ZC's default (4:3) aspect ratio."),
						CONFIG_CHECKBOX_I("Save Window Position",App::zelda,"zeldadx","save_window_position",0,"Remembers the last position of the ZC Window."),
						CONFIG_CHECKBOX_I("Force Integer Values for Scale",App::zelda,"zeldadx","scaling_force_integer",1,"Locks the screen to only scale by an integer value. Results in perfect pixel art scaling, at the expense of not using the entire availabe window space."),
						CONFIG_CHECKBOX_I("Linear Scaling",App::zelda,"zeldadx","scaling_mode",0,"Use linear scaling when upscaling the window. If off, the default is nearest-neighbor scaling. If on, things will look a little blurry at most resolutions"),
						CONFIG_CHECKBOX_I("Monochrome Debuggers",App::zelda,"CONSOLE","monochrome_debuggers",0,"Use non-colored debugger text."),
#if ZC_JIT_BACKEND != 0
						CONFIG_CHECKBOX_I("JIT script compilation",App::zelda,"ZSCRIPT","jit",1,"Compile scripts to machine code. Depending on the script, can be up to 10x more efficient. 64-bit only"),
#endif
						CONFIG_CHECKBOX_I("Optimize ZASM",App::zelda,"ZSCRIPT","optimize_zasm",1,"Optimize ZASM (zscript bytecode). Script heavy quests are known to run 2x more efficiently with this enabled.")
					),
					Rows<3>(fitParent = true,
						CONFIG_DROPDOWN_I("CRT Filter:", App::zelda,"zeldadx","crt_filter",0,crtFilterList,"Cosmetic CRT display filter applied to the game area. Flat adds scanlines; Curved additionally rounds the screen like a CRT tube."),
						CONFIG_TEXTFIELD_FL("Cursor Scale:", App::zelda,"zeldadx","cursor_scale_large",1.5,1.0,5.0, 4),
						CONFIG_DROPDOWN_I("Snapshot Format:", App::zelda,"zeldadx","snapshot_format",3,snapshotFormatList,"The format of snapshots"),
						CONFIG_DROPDOWN_I("Snapshot Scale:", App::zelda,"zeldadx","snapshot_scale",2,snapshotScaleList,"The scale of snapshots"),
						CONFIG_DROPDOWN_I("Name Entry Mode:", App::zelda,"zeldadx","name_entry_mode",0,nameEntryList,"The entry method of save file names."),
						Label(text = "Title Screen:", hAlign = 1.0),
						DropDownList(data = titleScreenList,
							fitParent = true,
							minwidth = CONFIG_DROPDOWN_MINWIDTH,
							selectedValue = (int)title_theme_from_name(zc_get_config("zeldadx", "title_screen", "seasonal", App::zelda)),
							onSelectFunc = [&](int32_t val)
							{
								if (val > -1)
									zc_set_config("zeldadx", "title_screen", title_theme_names[val], App::zelda);
							}),
						Button(forceFitH = true, text = "?",
							onPressFunc = [&]()
							{
								InfoDialog("Info", "The title screen's look. Seasonal dresses it up for holidays (Halloween, Christmas) and is standard the rest of the year.").show();
							}),
						CONFIG_TEXTFIELD_I("Window Width:",App::zelda,"zeldadx","window_width", -1, -1, 3000, "The width of the ZC window, for windowed mode. If -1 the largest possible window will be made without distorting the pixel content."),
						CONFIG_TEXTFIELD_I("Window Height:",App::zelda,"zeldadx","window_height", -1, -1, 2250, "The height of the ZC window, for windowed mode. If -1 the largest possible window will be made without distorting the pixel content."),
						CONFIG_TEXTFIELD_I("Saved Window X:",App::zelda,"zeldadx","window_x", 0, 0, rightmost, "The top-left corner of the ZQuest Window, for manual positioning and also used by 'Save Window Position'. If 0, uses the default position."),
						CONFIG_TEXTFIELD_I("Saved Window Y:",App::zelda,"zeldadx","window_y", 0, 0, bottommost, "The top-left corner of the ZQuest Window, for manual positioning and also used by 'Save Window Position'. If 0, uses the default position."),
						GFXCARD_DROPDOWN("Graphics Driver:", App::zelda, "graphics", "driver", 0, gfxDriverList),
						JOYDRIVER_DROPDOWN_I("Joystick Driver:", App::zelda, "joystick", "driver", 0, joystickDriverList,"Which backend reads gamepads. SDL is the default: it supports the most controllers (triggers, PlayStation/Switch pads, Bluetooth), keeps working while Steam is running, and understands the community controller database. The native options are the drivers older versions used; try them only if a device misbehaves with SDL."),
#if ZC_JIT_BACKEND != 0
						CONFIG_DROPDOWN_I("JIT threads:",App::zelda,"ZSCRIPT","jit_threads",-2,jitThreadsList,"Use background threads to speed up JIT compilation. If disabled, all scripts are compiled when a quest first loads."),
#endif
						//
						Button(hAlign = 1.0, forceFitH = true,
							text = "Select Save Folder", onPressFunc = [&]()
							{
								char cur_save_folder[4096] = {0};
								strncpy(cur_save_folder, zc_get_config("zeldadx", "save_folder", "saves", App::zelda), 4096);
								if (auto result = prompt_for_existing_folder("Save Folder", cur_save_folder))
								{
									std::string save_folder = *result;
									const char* ext = util::find_extension(save_folder.c_str());
									if (strlen(ext))
										return;
									char path[4096] = {0};
									relativize_path(path, save_folder.c_str());
									tf_savefile->setText(path);
									zc_set_config("zeldadx", "save_folder", path, App::zelda);
								}
							}),
						tf_savefile = TextField(
							read_only = true, fitParent = true,
							forceFitW = true,
							text = zc_get_config("zeldadx", "save_folder", "saves", App::zelda)
						),
						DummyWidget(),
						CONFIG_TEXTFIELD_I("Save Backups:", App::zelda, "zeldadx", "save_backups", 10, -1, 9999, "How many old copies of each save file to keep in the 'backup' folder of the save folder. Each time the game saves, the previous save file becomes a backup, and the oldest backups past this limit are deleted. 0 keeps none; -1 keeps every one."),
						//
						CONFIG_DROPDOWN_I("Quickload Slot:", App::zelda,"zeldadx","quickload_slot",0,quickSlotList,"Unless 'disabled', this save slot will be immediately loaded upon launching."),
						CONFIG_TEXTFIELD_I("Fastforward FPS Cap:", App::zelda, "zeldadx", "maxfps", 300, 0, 10000, "The target fps when holding the 'unthrottle' button (or when Cap FPS is off). This allows fast forwarding or slow-mo while still keeping a consistent and playable speed. 0 means 'as fast as possible'."),
						CONFIG_DROPDOWN_I("Bottom 8 Pixels:", App::zelda,"zeldadx","bottom_8_px",0,bottom8PixelsList,"Whether to show the bottom 8 pixels of the game screen.\nDefault behavior is to defer to the rule set in the quest. If the quest was made in a version older than 2.55.9, the bottom 8 pixels are visible by default (unless the quest has potentially problematic script draws)")
					)
				)),
				TabRef(name = "ZC Editor", Row(framed = true,
					Rows<2>(fitParent = true,
						CONFIG_CHECKBOX("Fullscreen",App::zquest,"zquest","fullscreen",0),
						CONFIG_CHECKBOX_I("Native File Dialog",App::zquest,"gui","native_file_dialog",1,"Use the file dialog provided by the OS for file select prompts."),
						CONFIG_CHECKBOX("Disable Resizing",App::zquest,"gui","disable_window_resizing",0),
						CONFIG_CHECKBOX("Show FPS",App::zquest,"zquest","showfps",0),
						CONFIG_CHECKBOX("Disable Sound",App::zquest,"zquest","nosound",0),
						CONFIG_CHECKBOX("Animate Combos",App::zquest,"zquest","animation_on",1),
						CONFIG_CHECKBOX("Combo Brush",App::zquest,"zquest","combo_brush",0),
						CONFIG_CHECKBOX("Enable Tooltips",App::zquest,"zquest","enable_tooltips",1),
						CONFIG_CHECKBOX("Tooltips Highlight Target",App::zquest,"zquest","ttip_highlight",1),
						CONFIG_CHECKBOX("Floating Brush",App::zquest,"zquest","float_brush",0),
						CONFIG_CHECKBOX("Mouse Scroll",App::zquest,"zquest","mouse_scroll",0),
						CONFIG_CHECKBOX("Overwrite Protection",App::zquest,"zquest","overwrite_prevention",0),
						CONFIG_CHECKBOX("Palette Cycle",App::zquest,"zquest","cycle_on",1),
						CONFIG_CHECKBOX_I("Reload Last Quest",App::zquest,"zquest","open_last_quest",1,"On launching, immediately attempt to open the last file edited."),
						CONFIG_CHECKBOX("Save Paths",App::zquest,"zquest","save_paths",1),
						CONFIG_CHECKBOX_I("Show Misalignments",App::zquest,"zquest","show_misalignments",0,"Shows blinking arrows on the sides of the screen where the solidity does not match across the screen border.")
					),
					Rows<2>(fitParent = true,
						CONFIG_CHECKBOX("Tile Protection",App::zquest,"zquest","tile_protection",1),
						CONFIG_CHECKBOX("Uncompressed Autosaves",App::zquest,"zquest","uncompressed_auto_saves",1),
						CONFIG_CHECKBOX_I("Warn on Init Script Change",App::zquest,"zquest","warn_initscript_changes",1,"When compiling ZScript, receive a warning when the global init script changes (which may break existing save files for the quest)"),
						CONFIG_CHECKBOX_I("Show Ruleset Dialog on New Quest",App::zquest,"zquest","rulesetdialog",0,"On creating a 'New' quest, automatically pop up the 'Pick Ruleset' menu. (This can be found any time at 'Quest->Options->Pick Ruleset')"),
						CONFIG_CHECKBOX_I("Monochrome Debuggers",App::zquest,"CONSOLE","monochrome_debuggers",0,"Use non-colored debugger text."),
						CONFIG_CHECKBOX_I("Disable Level Palette Shortcuts",App::zquest,"zquest","dis_lpal_shortcut",1,"If enabled, keyboard shortcuts that change the screen's palette are disabled."),
						CONFIG_CHECKBOX_I("Autosave Window Size Changes",App::zquest,"zquest","save_drag_resize",0,"Makes any changes to the window size by dragging get saved for whenever you open the program next."),
						CONFIG_CHECKBOX_I("Lock Aspect Ratio On Resize",App::zquest,"zquest","drag_aspect",1,"Makes any changes to the window size by dragging get snapped to ZQuest's default (4:3) aspect ratio."),
						CONFIG_CHECKBOX_I("Save Window Position",App::zquest,"zquest","save_window_position",0,"Remembers the last position of the ZQuest Window."),
						CONFIG_CHECKBOX_I("Force Integer Values for Scale",App::zquest,"zquest","scaling_force_integer",0,"Locks the screen to only scale by an integer value. Results in perfect pixel art scaling, at the expense of not using the entire availabe window space."),
						CONFIG_CHECKBOX_I("Linear Scaling",App::zquest,"zquest","scaling_mode",0,"Use linear scaling when upscaling the window. If off, the default is nearest-neighbor scaling. If on, things will look a little blurry at most resolutions"),
						CONFIG_CHECKBOX_I("Custom Fonts",App::zquest,"ZQ_GUI","custom_fonts",1,"Use custom fonts from the 'customfonts' folder for UI elements.")
					),
					Rows<3>(fitParent = true,
						CONFIG_TEXTFIELD_FL("Cursor Scale:", App::zquest,"zquest","cursor_scale_large",1.5,1.0,5.0, 4),
						CONFIG_DROPDOWN_I("Invalid Data BG:",App::zquest,"zquest","invalid_bg",0,invalidDataBGList,"What effect to use for 'invalid' things (filtered out combos, nonexistant screens on the minimap, etc)"),
						CONFIG_DROPDOWN_I("Bottom 8 pixels:", App::zquest,"ZQ_GUI","bottom_8_pixels",0,bottom8_list,"How to hide the bottom 8 screen pixels"),
						CONFIG_DROPDOWN_I("Snapshot Output:", App::zquest,"zquest","snapshot_format",3,snapshotFormatList,"The format of map screen snapshots / window screenshots"),
						CONFIG_DROPDOWN_I("Snapshot Scale:", App::zquest,"zquest","snapshot_scale",2,snapshotScaleList,"The scale of snapshots"),
						CONFIG_TEXTFIELD_I("Auto-Backup Retention:", App::zquest, "zquest", "auto_backup_retention", 20, -1, 1000, "The number of quest backups to keep. -1 means no limit. To disable, set to 0."),
						CONFIG_TEXTFIELD_I("Auto-Save Interval:", App::zquest, "zquest", "auto_save_interval", 0, 0, 300, "Frequency of auto save backups, in minutes. Valid range is 0-300, where '0' disables these backups."),
						CONFIG_TEXTFIELD_I("Auto-Save Retention:", App::zquest, "zquest", "auto_save_retention", 5, 0, 100, "The number of auto-saves to keep."),
						CONFIG_TEXTFIELD_I("Window Width:",App::zquest,"zquest","window_width", -1, -1, 3000, "The width of the ZQuest window. If -1 the largest possible window will be made without distorting the pixel content."),
						CONFIG_TEXTFIELD_I("Window Height:",App::zquest,"zquest","window_height", -1, -1, 2250, "The height of the ZQuest window. If -1 the largest possible window will be made without distorting the pixel content."),
						CONFIG_TEXTFIELD_I("Saved Window X:",App::zquest,"zquest","window_x", 0, 0, rightmost, "The top-left corner of the ZQuest Window, for manual positioning and also used by 'Save Window Position'. If 0, uses the default position."),
						CONFIG_TEXTFIELD_I("Saved Window Y:",App::zquest,"zquest","window_y", 0, 0, bottommost, "The top-left corner of the ZQuest Window, for manual positioning and also used by 'Save Window Position'. If 0, uses the default position."),
						GFXCARD_DROPDOWN("Graphics Driver:", App::zquest, "graphics", "driver", 0, gfxDriverList)
					))
				),
				// WARNING!
				// If you ever uncomment this you gotta fix the silly hardcoded indices. Search "newind".
				// TabRef(name = "ZC Launcher", Column(padding = 0_px,
				// 	Label(text = "ZCL options may require relaunching ZCL to take effect!"),
				// 	Row(framed = true,
				// 	)
				// )),
				TabRef(name = "Player Theme", Rows<2>(
					tf_theme[0] = TextField(read_only = true, maxLength = 255),
					Button(text = "Browse", fitParent = true, onPressFunc = [&]()
						{
							if(prompt_for_existing_file_compat("Load Theme", "ztheme", NULL, zthemepath, false))
							{
								char path[4096] = {0};
								relativize_path(path, temppath);
								tf_theme[0]->setText(path);
								for(auto q = strlen(temppath)-1; q > 0 && !(temppath[q] == '/' || temppath[q] == '\\'); --q)
								{
									temppath[q] = 0;
								}
								strcpy(zthemepath, temppath);
								bool loaded = load_theme(path);
								btn_save[0]->setDisabled(!loaded);
								if(loaded)
								{
									pendDraw();
									//!TODO connor: add A5 text enter/esc to accept/revert
									strcpy(tmp_themefile, path);
									queue_revert = 2;
								}
							}
						}),
					btn_save[0] = Button(text = "Save", hAlign = 1.0, onPressFunc = [&]()
					{
						zc_set_config("Theme","theme_filename",tmp_themefile,App::zelda);
					}),
					Button(text = "Edit", fitParent = true, onPressFunc = [&]()
					{
						ThemeEditor(theme_saved_filepath).show();
						queue_revert = 0;
						if(theme_saved_filepath[0])
						{
							tf_theme[0]->setText(theme_saved_filepath);
							strcpy(tmp_themefile, theme_saved_filepath);
						}
					})
				)),
				TabRef(name = "Editor Theme", Rows<2>(
					tf_theme[1] = TextField(read_only = true, maxLength = 255),
					Button(text = "Browse", fitParent = true, onPressFunc = [&]()
						{
							if(prompt_for_existing_file_compat("Load Theme", "ztheme", NULL, zthemepath, false))
							{
								char path[4096] = {0};
								relativize_path(path, temppath);
								tf_theme[1]->setText(path);
								for(auto q = strlen(temppath)-1; q > 0 && !(temppath[q] == '/' || temppath[q] == '\\'); --q)
								{
									temppath[q] = 0;
								}
								strcpy(zthemepath, temppath);
								bool loaded = load_theme(path);
								btn_save[1]->setDisabled(!loaded);
								if(loaded)
								{
									pendDraw();
									//!TODO connor: add A5 text enter/esc to accept/revert
									strcpy(tmp_themefile, path);
									queue_revert = 2;
								}
								//else handle failure?
							}
						}),
					btn_save[1] = Button(text = "Save", hAlign = 1.0, onPressFunc = [&]()
					{
						zc_set_config("Theme","theme_filename",tmp_themefile,App::zquest);
					}),
					Button(text = "Edit", fitParent = true, onPressFunc = [&]()
					{
						ThemeEditor(theme_saved_filepath).show();
						queue_revert = 0;
						if(theme_saved_filepath[0])
						{
							tf_theme[1]->setText(theme_saved_filepath);
							strcpy(tmp_themefile, theme_saved_filepath);
						}
					})
				)),
				TabRef(name = "ZCL Theme", Rows<2>(
					tf_theme[2] = TextField(read_only = true, maxLength = 255),
					Button(text = "Browse", fitParent = true, onPressFunc = [&]()
						{
							if(prompt_for_existing_file_compat("Load Theme", "ztheme", NULL, zthemepath, false))
							{
								char path[4096] = {0};
								relativize_path(path, temppath);
								tf_theme[2]->setText(path);
								for(auto q = strlen(temppath)-1; q > 0 && !(temppath[q] == '/' || temppath[q] == '\\'); --q)
								{
									temppath[q] = 0;
								}
								strcpy(zthemepath, temppath);
								bool loaded = load_theme(path);
								btn_save[2]->setDisabled(!loaded);
								if(loaded)
								{
									pendDraw();
									//!TODO connor: add A5 text enter/esc to accept/revert
									strcpy(tmp_themefile, path);
									queue_revert = 2;
								}
							}
						}),
					btn_save[2] = Button(text = "Save", hAlign = 1.0, onPressFunc = [&]()
					{
						zc_set_config("Theme","theme_filename",tmp_themefile,App::launcher);
					}),
					Button(text = "Edit", fitParent = true, onPressFunc = [&]()
					{
						ThemeEditor(theme_saved_filepath).show();
						queue_revert = 0;
						if(theme_saved_filepath[0])
						{
							tf_theme[2]->setText(theme_saved_filepath);
							strcpy(tmp_themefile, theme_saved_filepath);
						}
					})
				)),
				TabRef(name = "Update", Column(padding = 0_px,
					Row(framed = true, padding = 10_px, topMargin = 0_px,
						Rows<1>(fitParent = true,
							Label(text = fmt::format("Current version: {}", getVersionString())),
							Label(text = fmt::format("Channel: {}", getReleaseChannel())),
							Label(text = fmt::format("Platform: {} ({})", getReleasePlatform(), getRunningArch())),
							Button(
								text = "View Release Notes",
								onClick = message::ZU_RELEASE_NOTES
							)
						)
					),
#ifdef HAS_CURL
					Row(framed = true, padding = 10_px, topMargin = 20_px, bottomMargin = 20_px,
						Rows<1>(fitParent = true,
							lbl_latest_version = Label(text = std::string(70, ' '), bottomMargin = 5_px),
							btn_release_notes = Button(
								text = "View Latest Release Notes",
								onClick = message::ZU_RELEASE_NOTES_NEXT
							),
							btn_download_update = Button(
								text = "Update",
								onClick = message::ZU
							)
						)
					),
#endif
					Row(framed = true,
						Rows<2>(fitParent = true,
							CONFIG_CHECKBOX_I("Check for updates on startup",App::launcher,"ZLAUNCH","check_for_updates",0,"Check for updates when starting ZLauncher. When a new version is available, ZLauncher will focus the Update tab on startup.")
						)
					)
				))
			),
			Row(
				vAlign = 1.0,
				spacing = 2_em,
				Button(
					text = "ZC Player",
					minwidth = 90_px,
					onClick = message::ZC),
				Button(
					text = "ZC Editor",
					minwidth = 90_px,
					onClick = message::ZQ),
				Button(
					text = "Support ZC <3",
					minwidth = 90_px,
					onClick = message::SUPPORT)
			)
		)
	);

#ifdef HAS_CURL
	if (found_new_update)
	{
		// Note: the onSwitch callback above does not run when calling `switchTo` below because the dialog has not been realized yet.
		lbl_latest_version->setText("Latest version: " + next_version);
		btn_download_update->setDisabled(false);
		btn_release_notes->setDisabled(false);
		tabPanel->switchTo(6);
	}
#endif

	return window;
}

bool LauncherDialog::handleMessage(const GUI::DialogMessage<message>& msg)
{
	switch(msg.message)
	{
		case message::ZC:
			launch_process(locate_zapp_file(ZPLAYER_FILE));
			break;
		case message::ZQ:
			launch_process(locate_zapp_file(ZEDITOR_FILE));
			break;
		case message::SUPPORT:
		{
			util::open_web_link("https://zquestclassic.com/support-zc/");
			break;
		}
		case message::ZU:
		{
#if defined(HAS_CURL) && defined(_WIN32)
			std::string output;
			bool success = run_and_get_output(locate_zapp_file(ZUPDATER_FILE), {
				"-headless",
				"-install",
				"-asset-url", next_asset_url,
			}, output);
			success &= output.contains("Success!");
			al_trace("%s\n", output.c_str());
			if (success)
			{
				InfoDialog("Updated!", fmt::format("Updated to {}! Restarting ZLauncher...", next_version)).show();
				close_button_quit = true;
				launch_process(locate_zapp_file(ZLAUNCHER_FILE));
			}
			else
			{
				InfoDialog("Updater Error", output).show();
			}
#else
			InfoDialog("Updater Error", "The updater is not currently supported on this platform. Please manually download the latest version.").show();
#endif
			break;
		}
		case message::ZU_RELEASE_NOTES:
		{
			std::string url = fmt::format("https://zquestclassic.com/releases/{}/", getVersionString());
			util::open_web_link(url);
		}
		break;
		case message::ZU_RELEASE_NOTES_NEXT:
		{
#ifdef HAS_CURL
			std::string url = fmt::format("https://zquestclassic.com/releases/{}/", next_version);
			util::open_web_link(url);
#endif
		}
		break;
		case message::EXIT:
			close_button_quit = true;
			return false;
	}
	return false;
}

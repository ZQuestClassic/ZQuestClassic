#include "info_lister.h"
#include <gui/builder.h>
#include <base/new_menu.h>
#include "base/files.h"
#include "itemeditor.h"
#include "info.h"
#include "zc_list_data.h"
#include "zq/zquest.h"
#include "zq/zq_misc.h"
#include "zq/zq_class.h"
#include "zq/zq_custom.h"
#include "qst.h"
#include <fmt/format.h>
#include <utility>

extern char *item_string[];

static const std::string def_info_nosel =
	"Ctrl+C/Ctrl+V - Copy/Paste"
	"\nCtrl+S/Ctrl+L - Save/Load"
	"\nDouble-Click - Edit";
static const std::string def_info_sel =
	"Ctrl+C/Ctrl+V - Copy/Paste"
	"\nCtrl+S/Ctrl+L - Save/Load"
	"\nDouble-Click - Confirm";

int lister_sel_val = -1;

std::map<std::string, BasicListerDialog::ListerState> BasicListerDialog::lister_registry;

std::shared_ptr<GUI::Widget> BasicListerDialog::view()
{
	using namespace GUI::Builder;
	using namespace GUI::Props;
	using namespace GUI::Key;
	
	lister_sel_val = start_val;

	if(!selecting && lister_registry.count(titleTxt) && lister_registry[titleTxt].selection != -1)
		selected_val = lister_registry[titleTxt].selection;

	preinit();
	
	std::shared_ptr<GUI::Grid> g;
	std::shared_ptr<GUI::Grid> btnrow;
	window = Window(
		title = titleTxt,
		onClose = message::EXIT,
		hPadding = 0_px,
		use_vsync = true,
		// Don't set info text, because the following shortcuts are only utilized if the subclass implements copy/paste functions.
		// Subclasses should use window->setHelp(def_info_sel or def_info_nosel)
		shortcuts={
			Ctrl+C=message::COPY,
			Ctrl+V=message::PASTE,
			Ctrl+S=message::SAVE,
			Ctrl+L=message::LOAD,
			Enter=message::CONFIRM,
		},
		Column(
			hPadding = 0_px, 
			g = Columns<2>(
				widgList = List(data = lister, isABC = true,
					selectedValue = selected_val,
					rowSpan = 2, fitParent = true,
					scrollPtr = selecting ? nullptr : &lister_registry[titleTxt].scroll,
					onSelectFunc = [&](int32_t val)
					{
						if(selected_val == val)
							return;
						selected_val = val;
						update();
					},
					onRClickFunc = [&](int32_t val, int32_t x, int32_t y)
					{
						if(selected_val != val)
						{
							selected_val = val;
							update();
						}
						forceDraw();
						rclick(x,y);
					},
					onDClick = message::CONFIRM)
			),
			btnrow = Row(padding = 0_px)
		)
	);

	//Generate the btnrow
	{
		bool okfocused = !editable;
		if(!editable || selecting)
			btnrow->add(Button(
				text = "OK",
				topPadding = 0.5_em,
				minwidth = 90_px,
				onClick = message::OK,
				focused = okfocused));
		if(editable)
			btnrow->add(Button(
				text = "Edit",
				topPadding = 0.5_em,
				minwidth = 90_px,
				onClick = message::EDIT,
				focused = true));
		btnrow->add(Button(
			text = selecting?"Cancel":"Done",
			topPadding = 0.5_em,
			minwidth = 90_px,
			onClick = message::EXIT));
	}
		
	if(use_preview)
	{
		g->add(widgPrev = TileFrame(visible = false));
		g->add(widgInfo = Label(text = "", fitParent = true));
	}
	else
	{
		g->add(widgInfo = Label(text = "", fitParent = true, rowSpan = 2));
	}
	
	postinit();
	update();
	return window;
}

bool BasicListerDialog::handleMessage(const GUI::DialogMessage<message>& msg)
{
	if(!selecting && widgList && widgList->alDialog)
	{
		lister_registry[titleTxt].scroll = static_cast<size_t>(widgList->alDialog->d2);
		lister_registry[titleTxt].selection = selected_val;
	}

	bool refresh = false;
	auto m = msg.message;
	if(m == message::CONFIRM)
		m = selecting ? message::OK : message::EDIT;
	switch(m)
	{
		case message::OK:
			lister_sel_val = selected_val;
			return true;
		case message::EXIT:
			return true;
		case message::EDIT:
			edit();
			refresh = true;
			break;
		case message::COPY:
			copy();
			break;
		case message::PASTE:
			refresh = paste();
			break;
		case message::SAVE:
			save();
			break;
		case message::LOAD:
			refresh = load();
			break;
	}
	if(refresh)
	{
		rerun_dlg = true;
		return true;
	}
	return false;
}

ItemListerDialog::ItemListerDialog(int itemid, bool selecting):
	BasicListerDialog("Select Item",itemid,selecting)
{
	use_preview = true;
}
void ItemListerDialog::preinit()
{
	lister = GUI::ZCListData::items(true);
	if(!selecting)
	{
		lister.removeInd(0); //remove '(None)'
		if(selected_val < 0)
			selected_val = lister.getValue(0);
	}
	selected_val = vbound(selected_val, (selecting?-1:0), MAXITEMS-1);
}
void ItemListerDialog::postinit()
{
	size_t len = 16;
	for(int q = 0; q < MAXITEMS; ++q)
	{
		size_t tlen = text_length(GUI_DEF_FONT,itemsbuf[q].get_name(true).c_str());
		if(tlen > len)
			len = tlen;
		tlen = text_length(GUI_DEF_FONT,item_string[q]);
		if(tlen > len)
			len = tlen;
	}
	widgInfo->minWidth(Size::pixels(len+8));
	window->setHelp(selecting ? def_info_sel : def_info_nosel);
}
static int copied_item_id = -1;
void ItemListerDialog::update()
{
	std::string copied_name = "(None)\n";
	if(unsigned(copied_item_id) < MAXITEMS)
	{
		itemdata const& copied_itm = itemsbuf[copied_item_id];
		copied_name = fmt::format("{}\n{}",item_string[copied_item_id],
			copied_itm.display_name[0] ? copied_itm.get_name(true) : "[No Display Name]");
	}
	if(unsigned(selected_val) < MAXITEMS)
	{
		itemdata const& itm = itemsbuf[selected_val];
		std::string display_name = itm.display_name[0]
			? itm.get_name(true)
			: "[No Display Name]";
		widgInfo->setText(fmt::format(
			"{}\n{}\n#{}\nPower: {}\nLevel: {}"
			"\nType: {}\nCSet: {}\nScripts:\nAction: {}\nPickup: {}\nSprite: {}\nWeapon: {}"
			"\n\nCopied:\n{}",
			item_string[selected_val], display_name, selected_val, itm.power, itm.fam_type,
			itm.family, itm.csets&0xF, itm.script, itm.collect_script, itm.sprite_script, itm.weaponscript,
			copied_name));
		widgPrev->setDisabled(false);
		widgPrev->setTile(itm.tile);
		widgPrev->setCSet(itm.csets&0xF);
		widgPrev->setFrames(itm.frames);
		widgPrev->setSpeed(itm.speed);
		widgPrev->setDelay(itm.delay);
		widgPrev->setSkipX((itm.overrideFLAGS & itemdataOVERRIDE_TILEWIDTH)
			? itm.tilew-1 : 0);
		widgPrev->setSkipY((itm.overrideFLAGS & itemdataOVERRIDE_TILEHEIGHT)
			? itm.tileh-1 : 0);
		widgPrev->setFlashCS((itm.misc_flags & 1) ? itm.csets >> 4 : -1);
	}
	else
	{
		widgInfo->setText(fmt::format(
			"\n\n\n\n"
			"\n\n\n\n\n\n\n"
			"\n\nCopied:\n{}",
			copied_name));
		widgPrev->setDisabled(true);
		widgPrev->setTile(0);
		widgPrev->setCSet(0);
		widgPrev->setFrames(0);
		widgPrev->setSpeed(0);
		widgPrev->setDelay(0);
		widgPrev->setSkipX(0);
		widgPrev->setSkipY(0);
		widgPrev->setFlashCS(-1);
	}
	widgPrev->setVisible(true);
	widgPrev->setDoSized(true);
	widgPrev->overrideWidth(Size::pixels(48+4));
	widgPrev->overrideHeight(Size::pixels(48+4));
	widgPrev->resetAnim();
}
void ItemListerDialog::edit()
{
	call_item_editor(selected_val);
}
void ItemListerDialog::rclick(int x, int y)
{
	NewMenu rcmenu {
		{ "&Copy", [&](){copy(); update();} },
		{ "Paste", "&v", [&](){paste(); update();}, 0, copied_item_id < 0 },
		{ "&Save", [&](){save(); update();} },
		{ "&Load", [&](){load(); update();} },
	};
	rcmenu.pop(x, y);
}
void ItemListerDialog::copy()
{
	copied_item_id = selected_val;
	update();
}
bool ItemListerDialog::paste()
{
	if(copied_item_id < 0 || selected_val < 0)
		return false;
	if(copied_item_id == selected_val)
		return false;
	itemsbuf[selected_val] = itemsbuf[copied_item_id];
	mark_save_dirty();
	return true;
}

int32_t readoneitem(PACKFILE *f, int32_t id);
int32_t writeoneitem(PACKFILE *f, int32_t id);
void ItemListerDialog::save()
{
	if(selected_val < 0)
		return;
	if(!prompt_for_new_file_compat(fmt::format("Save Item '{}' #{} (.zitem)",itemsbuf[selected_val].get_name(true),selected_val).c_str(),"zitem",NULL,datapath,false))
		return;
	
	PACKFILE *f=pack_fopen_password(temppath,F_WRITE,"");
	bool saved = f && writeoneitem(f,selected_val);
	// Closing writes what is left in the buffer, which can fail too.
	if (f && pack_fclose(f))
		saved = false;
	if (!saved)
	{
		Z_error("Could not write to .zitem packfile %s\n", temppath);
		InfoDialog("ZItem Error", "Could not save the specified item.").show();
	}
}
bool ItemListerDialog::load()
{
	if(selected_val < 0)
		return false;
	if(!prompt_for_existing_file_compat(fmt::format("Load Item (replacing '{}' #{}) (.zitem)",itemsbuf[selected_val].get_name(true),selected_val).c_str(),"zitem",NULL,datapath,false))
		return false;
	
	PACKFILE *f=pack_fopen_password(temppath,F_READ,"");
	if(!f) return false;
	if (!readoneitem(f,selected_val))
	{
		Z_error("Could not read from .zitem packfile %s\n", temppath);
		InfoDialog("ZItem Error", "Could not load the specified item.").show();
	}
	pack_fclose(f);
	mark_save_dirty();
	return true;
}

SubscrWidgListerDialog::SubscrWidgListerDialog():
	BasicListerDialog("Select Widget Type",0,true)
{
	lister = GUI::ZCListData::subscr_widgets();
	lister.removeInd(0); //remove '(None)'
	lister.alphabetize();
	selected_val = lister.getValue(0);
	editable = false;
}
void SubscrWidgListerDialog::preinit()
{
}
void SubscrWidgListerDialog::postinit()
{
	widgInfo->setMaxLines(15);
	widgInfo->overrideWidth(150_px);
	widgList->setSelectedIndex(0);
}
void SubscrWidgListerDialog::update()
{
	if(selected_val && unsigned(selected_val) < widgMAX)
		widgInfo->setText(lister.findInfo(selected_val));
}

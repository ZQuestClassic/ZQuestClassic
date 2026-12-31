#pragma once

#include "core/hotkey.h"
#include "gui/widget.h"
#include "gui/dialog_ref.h"
#include <string>

int32_t d_kbutton_proc(int32_t msg,DIALOG *d,int32_t c);
namespace GUI
{

class Button: public Widget
{
public:
	enum class type
	{
		BASIC, ICON, BIND_KB, BIND_HOTKEY, BIND_KB_CLEAR, BIND_HOTKEY_CLEAR, BIND_JOYKEY, BIND_JOYSTICK
	};
	
	Button();
	
	void setType(type newType);
	void setBoundKB(int* kb_ptr);
	void setBoundHotkey(Hotkey* hotkey_ptr);
	void setBoundStickIndex(int* stick_index_ptr);
	void setHotkeyIndx(size_t indx);
	void setBindName(std::string const& new_name);
	void setIcon(int icon);
	
	std::string const& getText() const;
	void setText(std::string newText);
	
	/* Sets a function to be called on press. */
	void setOnPress(GUI::function<void()> newOnPress);

	template<typename T>
	RequireMessage<T> onClick(T m)
	{
		message = static_cast<int32_t>(m);
	}
	
	/*static std::shared_ptr<Button> infoButton(std::string title, std::string text)
	{
		std::shared_ptr<Button> b = std::make_shared<Button>();
		b->setText("?");
		b->setOnPress([](){InfoDialog(title,text).show();});
		return b;
	}*/
	void calculateSize() override;

private:
	std::string text;
	DialogRef alDialog;
	int32_t message;
	GUI::function<void()> onPress;
	type btnType;
	
	int* bound_key;
	Hotkey* bound_hotkey;
	size_t hotkeyindx;
	int* bound_stick_idx;
	std::string bind_name;
	
	int icontype;
	
	void applyVisibility(bool visible) override;
	void applyDisabled(bool dis) override;
	void realize(DialogRunner& runner) override;
	int32_t onEvent(int32_t event, MessageDispatcher& sendMessage) override;
	void applyFont(FONT* newFont) override;
	
	friend int d_kbutton_proc(int msg,DIALOG *d,int c);
	friend int d_joybutton_proc(int msg,DIALOG *d,int c);
};

}

// Implemented by each app.
void zq_push_unfrozen_dialogs(size_t value);
void zq_pop_unfrozen_dialogs();
bool is_reserved_key(int c);
bool is_reserved_keycombo(int c, int modflag);

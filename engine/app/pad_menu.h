#pragma once

#include "gamepad.h"
#include "pad_compare.h"
#include "pad_glance.h"
#include "pad_profile_panel.h"
#include "game/ui.h"
#include <optional>

namespace pad {

// The game's menus mix 3D actor buttons, keyboard lists and mouse-only widgets.
// Use the existing app's normalized UI coordinates, never move the OS pointer.
class Menu {
public:
	bool event(const SDL_Event &e);
	// After event(), a real click may need to replace the controller's
	// virtual hover even if the mouse hasn't moved.
	bool position_click() const { return position_click_; }
	bool controller_pointer() const { return controller_pointer_; }
	// Call on a fresh shortcut or a click inside the normalized settings hint.
	bool open_settings(Gamepad &pad, game::ui::AppManager &app);
	bool editing() const { return editing_.has_value() || connection_help_; }
	void tick(Gamepad &pad, game::ui::AppManager &app, uint32_t elapsed_ms);
	Look look() const { return look_; }
	void connect_glance(Glance::Mode &mode) { glance_ = &mode; }
	const Frame &trial_frame() const { return trial_frame_; }
	bool visible(const game::ui::AppManager &app) const;
	void paint(std::vector<game::ui::DrawItem> &out, int width, int height) const;

private:
	void move(game::ui::AppManager &app, float x, float y);
	void select(game::ui::AppManager &app, bool back);
	void direction(game::ui::AppManager &app, int dx, int dy, bool section = false);
	void focus_widget(game::ui::AppManager &app, game::ui::Ctl &widget);
	bool activate_widget(game::ui::AppManager &app);
	void pointer(game::ui::AppManager &app, const Frame &f, uint32_t elapsed_ms);
	bool audio_focus(game::ui::AppManager &app, int index);
	void release();
	void begin_edit(Gamepad &pad, game::ui::AppManager &app, bool dpad);
	void edit(Gamepad &pad, const Frame &f, bool step, uint32_t elapsed_ms);
	void diagnostic(std::vector<game::ui::DrawItem> &out) const;

	std::weak_ptr<game::ui::UIManager> page_, drag_;
	bool cursor_ = false, mouse_down_ = false, follow_mouse_ = false, hint_ = false;
	bool pad_positioned_ = false, position_click_ = false;
	bool controller_pointer_ = false, navigation_ = false;
	bool dialog_ = false, dialog_neutral_ = false;
	bool return_focus_ = false, entering_ = false;
	struct Selection {
		std::weak_ptr<game::ui::UIManager> page;
		std::string label;
	};
	std::vector<Selection> selections_;
	float return_x_ = 0, return_y_ = 0;
	uint32_t dialog_owner_ = 0;
	bool connection_help_ = false, controls_focus_ = false;
	int owner_ = 0, available_ = 0, unsupported_ = 0;
	std::string top_button_, confirm_button_, owner_label_, blocker_;
	mutable bool first_paint_ = false;
	std::optional<Bindings> editing_;
	enum Panel { Mapping, Guide, Tune, Test, Slots };
	ProfilePanel profiles_;
	bool device_calibration_ = false;
	std::string draft_note_, profile_notice_;
	Panel panel_ = Mapping, previous_ = Mapping;
	bool wait_neutral_ = false, recovery_ = false;
	int tuning_row_ = 0;
	Calibration original_;
	Frame preview_;
	Comparison comparison_;
	Look look_;
	Glance::Mode *glance_ = nullptr;
	Glance::Mode draft_glance_ = Glance::Mode::Off;
	Frame trial_frame_;
	int row_ = 0;
	float x_ = 0.5f, y_ = 0.5f;
	int dir_ = 0, delay_ = 0;
};

}  // namespace pad

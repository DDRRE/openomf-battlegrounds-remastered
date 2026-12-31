#include "pad_menu.h"

#include "game/runtime.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pad {
using namespace game::ui;
namespace {

bool usable(const Control &c) {
	return c.enabled && !c.read_only && !c.text.empty() && c.left < c.right && c.top < c.bottom;
}

float cx(const Control &c) { return (c.left + c.right) / 2; }
float cy(const Control &c) { return (c.top + c.bottom) / 2; }

const Control *choice(const UIManager &page, bool back) {
	int key = back ? SDLK_ESCAPE : SDLK_RETURN;
	for (const auto &c : page.controls)
		if (usable(c) && std::find(c.keys.begin(), c.keys.end(), key) != c.keys.end()) return &c;
	// Several screens have no shortcuts. In particular, the first pause
	// button discards the match, so the default must always be Resume.
	const char *label = nullptr;
	if (page.name == "MainMenu") label = back ? "Quit" : "Single Player";
	else if (page.name == "InGameMenu") label = "Resume";
	else if (page.name == "QuitMenu") label = "No";
	else if (page.name == "Select Recording") label = back ? "Back" : "Play";
	else if (page.name == "Join Game") label = back ? "Cancel" : "Join";
	else if (page.name == "Options" && !back) label = "Control";
	for (const auto &c : page.controls)
		if (usable(c) && label && c.text == label) return &c;
	return nullptr;
}

bool ready(const AppManager &app) {
	return !app.next && !app.page_finished && !app.transition_state &&
	       (!app.current || (app.current->activated && !app.current->read_only));
}

bool settings_page(const AppManager &app) {
	return app.current && app.notifications.empty() &&
	       (app.current->name == "MainMenu" || app.current->name == "InGameMenu") &&
	       !(app.current->gui && app.current->gui->modal());
}

bool controls_hit(float x, float y) {
	return x >= 0.015f && x < 0.405f && y >= 0.02f && y < 0.08f;
}

struct Target {
	float left, top, right, bottom;
	const Control *actor = nullptr;
	Ctl *widget = nullptr;
	bool contains(float x, float y) const { return x >= left && x < right && y >= top && y < bottom; }
	float x() const { return (left+right)*.5f; }
	float y() const { return (top+bottom)*.5f; }
};

PageViewer *scroll_parent(Ctl &c) {
	for (auto *p = c.parent; p; p = p->parent)
		if (auto *v = dynamic_cast<PageViewer *>(p); v && c.inside(v->page)) return v;
	return nullptr;
}

std::vector<Target> targets(UIManager &page) {
	std::vector<Target> out;
	auto *g = page.gui.get();
	if (!g || !g->modal()) for (const auto &c : page.controls) {
		if (usable(c)) out.push_back({c.left,c.top,c.right,c.bottom,&c});
	}
	if (!g || g->W <= 0 || g->H <= 0) return out;
	for (auto *c : g->controller_targets()) {
		if (auto *list = dynamic_cast<List *>(c); list && !list->controller_rows()) continue;
		if (auto *combo = dynamic_cast<Combo *>(c); combo && combo->entries.empty()) continue;
		if (auto *b = dynamic_cast<Button *>(c); b && !b->on_click && !b->bound && !b->toggle && b->keys.empty()) continue;
		// The pilot/robot pairs in Gameplay can extend beyond the viewport.
		// Keep their authored order and scroll the chosen row into view before moving.
		if (scroll_parent(*c)) {
			out.push_back({c->x0/g->W,c->y0/g->H,c->x1/g->W,c->y1/g->H,nullptr,c});
			continue;
		}
		float l=std::max(0.f,c->x0), t=std::max(0.f,c->y0), r=std::min(g->W,c->x1), b=std::min(g->H,c->y1);
		for (auto *p = c->parent; p; p = p->parent) {
			l=std::max(l,p->x0); t=std::max(t,p->y0); r=std::min(r,p->x1); b=std::min(b,p->y1);
		}
		if (l < r && t < b) out.push_back({l/g->W,t/g->H,r/g->W,b/g->H,nullptr,c});
	}
	return out;
}

}  // namespace

void Menu::release() {
	if (auto page = drag_.lock(); page && page->gui) page->gui->mouse_button(false, 1);
	drag_.reset();
}

bool Menu::event(const SDL_Event &e) {
	position_click_ = false;
	if ((e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST || e.window.event == SDL_WINDOWEVENT_MINIMIZED)) ||
	    e.type == SDL_CONTROLLERDEVICEREMOVED || e.type == SDL_CONTROLLERDEVICEREMAPPED) {
		look_ = {};
		trial_frame_ = {};
	}
	if (editing()) {
		// A keyboard key or click backs out of this controller-only panel.
		// Never pass that click through to the menu underneath.
		if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_KEYDOWN) {
			if (e.type == SDL_KEYDOWN && e.key.repeat) return true;
			connection_help_ = false;
			editing_.reset();
			if (e.type == SDL_MOUSEBUTTONDOWN) controller_pointer_ = false;
			return true;
		}
		if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEWHEEL) return true;
	}
	// A stationary OS cursor can report its absolute position again after
	// a resize. Consume the event before both drag release and UI hover.
	if (e.type == SDL_MOUSEMOTION && !e.motion.xrel && !e.motion.yrel &&
	    (cursor_ || controls_focus_ || controller_pointer_) && !mouse_down_) return true;
	if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP ||
	    (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST || e.window.event == SDL_WINDOWEVENT_MINIMIZED))) {
		release();
		cursor_ = controls_focus_ = return_focus_ = entering_ = false;
		selections_.clear();
		if (e.type == SDL_WINDOWEVENT) {
			pad_positioned_ = false;
			mouse_down_ = false;
			connection_help_ = false;
			editing_.reset();
		} else {
			// Preserve both endpoints of the first mouse drag after the
			// pad moved the UI. A release can land outside the viewport.
			bool primary = e.type != SDL_MOUSEMOTION && e.button.button == SDL_BUTTON_LEFT;
			position_click_ = pad_positioned_ && (e.type == SDL_MOUSEBUTTONDOWN || (primary && mouse_down_));
			if (primary) mouse_down_ = e.type == SDL_MOUSEBUTTONDOWN;
			if (!mouse_down_) pad_positioned_ = false;
			follow_mouse_ = true;
			controller_pointer_ = navigation_ = false;
		}
	}
	if (e.type == SDL_MOUSEWHEEL) {
		cursor_ = controller_pointer_ = navigation_ = return_focus_ = false;
		selections_.clear();
	}
	return false;
}

bool Menu::open_settings(Gamepad &pad, AppManager &app) {
	if (editing() || !hint_ || !visible(app) || pad.waiting() || !settings_page(app)) return false;
	if (!pad.connected()) {
		connection_help_ = true;
		return true;
	}
	// A shortcut may arrive between two controller samples. Flush any
	// pending button taps before handing control of the draft to this pad.
	pad.sample(false);
	begin_edit(pad, app, false);
	return true;
}

void Menu::begin_edit(Gamepad &pad, AppManager &app, bool dpad) {
	release();
	if (const auto *target = choice(*app.current, false)) move(app, cx(*target), cy(*target));
	cursor_ = controls_focus_ = connection_help_ = false;
	editing_ = pad.bindings;
	if (glance_) draft_glance_ = *glance_;
	device_calibration_ = pad.device_calibration();
	draft_note_.clear();
	panel_ = Mapping;
	wait_neutral_ = dpad;
	row_ = 0;
	owner_ = pad.number();
	pad.lock_editor(true);
	first_paint_ = true;
	fprintf(stderr, "[pad] settings opened for pad %d on %s\n", owner_, app.current->name.c_str());
}

void Menu::move(AppManager &app, float x, float y) {
	pad_positioned_ = true;
	controller_pointer_ = true;
	follow_mouse_ = false;
	x_ = std::clamp(x, 0.f, 0.9999f);
	y_ = std::clamp(y, 0.f, 0.9999f);
	cursor_ = true;
	app.mouse_move(x_, y_);
	app.world.mouse_x = x_;
	app.world.mouse_y = 1 - y_;
}

void Menu::pointer(AppManager &app, const Frame &f, uint32_t elapsed_ms) {
	if (follow_mouse_) {
		x_ = std::clamp(app.mouse_x(), 0.f, 1.f);
		y_ = std::clamp(app.mouse_y(), 0.f, 1.f);
	}
	navigation_ = false;
	if (app.current->gui && !app.current->gui->popup_open()) return_focus_ = false;
	float dt = std::min(elapsed_ms, 50u) * .001f;
	float aspect = float(std::max(1, app.view_w)) / std::max(1, app.view_h);
	move(app, x_ + f.rx * dt, y_ + f.ry * dt * aspect);
}

void Menu::focus_widget(AppManager &app, Ctl &c) {
	auto &g = c.gui;
	if (auto *v = scroll_parent(c)) v->scroll_to(c.y0-v->page->y0, c.y1-v->page->y0);
	auto *list = dynamic_cast<List *>(&c);
	if (list && list->selected < 0) list->key_selection(SDLK_DOWN, !g.popup_open());
	g.layout();
	float x = (c.x0+c.x1)*.5f, y = (c.y0+c.y1)*.5f;
	if (auto *slider = dynamic_cast<Slider *>(&c)) x = slider->grab_x();
	if (list) {
		float top, bottom;
		if (!list->controller_row(top, bottom)) return;
		x = list->viewer->cx0 + .94f * (list->viewer->cx1-list->viewer->cx0);
		y = (top+bottom)*.5f;
	}
	g.set_focus(&c);
	move(app, x/g.W, y/g.H);
	navigation_ = true;
}

bool Menu::activate_widget(AppManager &app) {
	auto *g=app.current->gui.get();
	if (!g || (cursor_ && !navigation_)) return false;
	Ctl *c=g->focused();
	auto choices=targets(*app.current);
	auto it=std::find_if(choices.begin(),choices.end(),[&](const Target &t) { return t.widget && t.widget==c; });
	if (it==choices.end()) return false;
	if (!g->modal() && navigation_) {
		return_x_ = x_;
		return_y_ = y_;
		return_focus_ = dynamic_cast<Combo *>(c) || dynamic_cast<Button *>(c);
	}
	if (auto *combo=dynamic_cast<Combo *>(c)) {
		combo->open();
		if (g->popup_open() && g->focused()) focus_widget(app,*g->focused());
	}
	else if (auto *button=dynamic_cast<Button *>(c)) {
		auto page=app.current;
		button->click();
		if (app.current == page && page->gui.get() == g) {
			if (!g->modal()) return_focus_ = false;
			if (g->focused() != c || c->disabled) {
				cursor_ = false;
				auto rows = targets(*page);
				for (auto &row : rows) if (row.widget && row.widget == g->focused()) {
					focus_widget(app,*row.widget);
					return true;
				}
				if (page->open_tab() && !g->modal()) for (auto &row : rows) if (row.widget) {
					focus_widget(app,*row.widget);
					break;
				}
			}
		}
	}
	else if (auto *list=dynamic_cast<List *>(c)) {
		if (list->selected >= 0 && size_t(list->selected) < list->rows.size() && list->rows[size_t(list->selected)].check) {
			auto &check=*list->rows[size_t(list->selected)].check;
			check=!check;
		} else if (app.current->name == "SessionSettings" || app.current->name == "Options") {
			// Drill into the value without accidentally taking the page's Next shortcut.
			if (!navigation_ && app.current->name == "SessionSettings") return false;
			direction(app,1,0);
		} else return false;
	} else if (dynamic_cast<Canvas *>(c)) {
		app.mouse_button(true);
		app.mouse_button(false);
		if (app.current->name == "SessionSettings") direction(app,0,0);
	} else if (g->modal() && dynamic_cast<Edit *>(c)) g->key(SDLK_RETURN);
	return true;
}

bool Menu::audio_focus(AppManager &app, int index) {
	auto &page = *app.current;
	auto *g = page.gui.get();
	if (!g || g->modal() || page.audio_rows.empty() || g->W <= 0 || g->H <= 0) return false;
	g->layout();
	if (index < 0) index = int(page.audio_rows.size())-1;
	auto *row = page.audio_rows.at(size_t(index));
	auto *slider = dynamic_cast<Slider *>(row);
	move(app, (slider ? slider->grab_x() : (row->x0+row->x1)*.5f)/g->W,
	     (row->y0+row->y1)*.5f/g->H);
	if (std::getenv("OPENBG_DEBUG_UI"))
		std::fprintf(stderr,"[pad] audio row %d / %zu, hover %d\n",index+1,page.audio_rows.size(),g->hovered()==row);
	return true;
}

void Menu::direction(AppManager &app, int dx, int dy, bool section) {
	const auto page = app.current;
	Gui *g = page->gui.get();
	auto choices = targets(*page);
	if (choices.empty()) return;
	const Target *from = nullptr;
	if (g) for (const auto &t : choices) {
		if (t.widget && g->focused() == t.widget && (navigation_ || !cursor_ || t.contains(x_,y_))) from = &t;
	}
	if (!from && cursor_) for (const auto &t : choices) if (t.contains(x_,y_)) from = &t;
	if (!from) for (const auto &t : choices) if (t.actor && t.actor == choice(*page,false)) from = &t;
	if (!from) from = &choices.front();
	const bool options = page->name == "Options" && g && !g->modal();
	const bool rules = page->name == "SessionSettings" && g && !g->modal();
	const bool chooser = rules || page->folder == "ChooserListNextBack" || page->folder == "MatchBrowser" ||
	                     page->name == "ChooseFighterModelPicker";
	auto focus = [&](const Target &t) {
		if (t.widget) focus_widget(app,*t.widget);
		else {
			if (g) g->set_focus(nullptr);
			move(app,t.x(),t.y());
			navigation_ = true;
		}
	};
	// Use construction order within the active panel. The 3D Next/Back
	// actors are a separate footer, not geometric neighbours of each row.
	std::vector<const Target *> rows, icons, tabs;
	for (const auto &t : choices) {
		if (rules && dynamic_cast<Canvas *>(t.widget)) icons.push_back(&t);
		else if (t.widget) rows.push_back(&t);
		else tabs.push_back(&t);
	}
	if (options) {
		std::stable_sort(tabs.begin(),tabs.end(),[](auto a, auto b) { return a->y() < b->y(); });
	}
	if (chooser) rows.insert(rows.end(),tabs.begin(),tabs.end());
	auto cycle = [&](const auto &items, int delta) {
		auto it = std::find(items.begin(),items.end(),from);
		if (it == items.end()) return;
		const int count = int(items.size());
		focus(*items[size_t((int(it-items.begin()) + delta + count) % count)]);
	};
	if (rules && !rows.empty() && (section || dynamic_cast<Canvas *>(from->widget))) {
		if (section) {
			// Bumpers skip the potentially long arena checklist.
			if (dynamic_cast<Canvas *>(from->widget)) from = rows.front();
			cycle(rows,dy);
		} else if (dx) cycle(icons,dx);
		else focus(*rows.front());
		return;
	}
	if (options && !from->widget) {
		if (dy) cycle(tabs,dy);
		else if (dx > 0 && from->actor == page->open_tab() && !rows.empty()) focus(*rows.front());
		return;
	}
	if (auto *list=dynamic_cast<List *>(from->widget)) {
		if (dx && list->controller_branch(dx)) {
			focus_widget(app,*list);
			return;
		}
		if (rules && from == rows.front() && dx > 0) {
			if (list->selected < 0) {
				// on_select constructs the nested button panel. Re-enumerate
				// after that callback, as it can replace every button.
				focus_widget(app,*list);
				if (list->selected >= 0) direction(app,1,0);
			} else if (!icons.empty()) {
				auto active = std::find_if(icons.begin(),icons.end(),[](auto *t) {
					return static_cast<Canvas *>(t->widget)->controller_selected;
				});
				focus(active == icons.end() ? *icons.front() : **active);
			}
			return;
		}
		if (dy) {
			int previous = list->selected;
			list->key_selection(dy < 0 ? SDLK_UP : SDLK_DOWN,true);
			if (list->selected != previous) {
				focus_widget(app,*list);
				return;
			}
		}
	}
	if (dx) if (auto *slider=dynamic_cast<Slider *>(from->widget)) {
		float value=std::clamp(slider->value+.05f*dx,0.f,1.f);
		if (value != slider->value) {
			slider->value=value;
			if (slider->bound) *slider->bound=value;
			if (slider->on_change) slider->on_change(value);
		}
		focus_widget(app,*slider);
		return;
	}
	if (chooser || options || (g && g->modal())) {
		if (dx < 0 && options && !rows.empty() && rows.front() == from && page->open_tab()) {
			for (auto *t : tabs) if (t->actor == page->open_tab()) focus(*t);
		} else if (dx && chooser && from->actor && tabs.size() > 1) cycle(tabs,dx);
		else cycle(rows,dy ? dy : dx);
		return;
	}
	const Target *best = from;
	float score = 1e6f;
	for (const auto &c : choices) {
		if (&c == from) continue;
		float x = c.x()-from->x(), y=c.y()-from->y();
		float along = x * dx + y * dy, across = std::abs(y * dx - x * dy);
		// Prefer another button on this row/column. Wrap at its edge.
		if (std::abs(along) < 0.001f) continue;
		float cost = (along > 0 ? along : 1.5f + along) + 2.5f * across;
		if (cost < score) score = cost, best = &c;
	}
	focus(*best);
}

void Menu::select(AppManager &app, bool back) {
	const auto page = app.current;
	Gui *g = page->gui.get();
	const int sym = back ? SDLK_ESCAPE : SDLK_RETURN;
	// Use page-local shortcuts only. A synthetic keyboard event would also
	// fire global game impulses or be captured by the keyboard Assign dialog.
	app.last_scancode = 0;
	if (g && g->key(sym)) return;
	if (page->key(app, sym)) return;
	if (const Control *c = choice(*page, back)) {
		move(app, cx(*c), cy(*c));
		app.mouse_button(true);
		app.mouse_button(false);
		cursor_ = false;
		navigation_ = false;
		if (!back && app.current == page && page->open_tab()) {
			for (auto &t : targets(*page)) if (t.widget) {
				focus_widget(app,*t.widget);
				break;
			}
		}
	}
}

void Menu::edit(Gamepad &pad, const Frame &f, bool step, uint32_t elapsed_ms) {
	preview_ = f;
	if (panel_ == Slots) {
		if (wait_neutral_) {
			wait_neutral_ = f.dpad;
			step = false;
		}
		if (profiles_.tick(f, step, *editing_, device_calibration_, draft_note_)) {
			panel_ = Mapping;
			wait_neutral_ = true;
		}
		return;
	}
	if (panel_ != Guide && f.hit(SDL_CONTROLLER_BUTTON_START)) {
		if (panel_ == Test) panel_ = previous_;
		else {
			previous_ = panel_;
			panel_ = Test;
			comparison_ = {};
			comparison_.update(f, *editing_, elapsed_ms, draft_glance_ == Glance::Mode::Evade);
		}
		wait_neutral_ = true;
		return;
	}
	// Every gameplay control is live here, including the normal UI buttons.
	if (panel_ == Test) {
		comparison_.update(f, *editing_, elapsed_ms, draft_glance_ == Glance::Mode::Evade);
		return;
	}
	if (wait_neutral_) {
		wait_neutral_ = f.dpad;
		step = false;
	}
	bool back = f.hit(SDL_CONTROLLER_BUTTON_B);
	bool accept = f.hit(SDL_CONTROLLER_BUTTON_A);
	bool select = f.hit(SDL_CONTROLLER_BUTTON_BACK);
	bool shoulder = f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) || f.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
	if (panel_ == Guide) {
		if (shoulder || back || select) panel_ = Mapping, wait_neutral_ = true;
	} else if (panel_ == Tune) {
		if (accept || back || select) {
			if (back) editing_->calibration = original_;
			panel_ = Mapping;
			wait_neutral_ = true;
		} else if (f.hit(SDL_CONTROLLER_BUTTON_X)) editing_->calibration = Calibration{};
		else if (step && f.y) tuning_row_ = (tuning_row_ + f.y + Calibration::Count) % Calibration::Count;
		else if (step) editing_->calibration.adjust(tuning_row_, 2 * f.x);
	} else if (select) {
		original_ = editing_->calibration;
		tuning_row_ = 0;
		panel_ = Tune;
		wait_neutral_ = true;
	} else if (f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) {
		profiles_.open();
		panel_ = Slots;
		wait_neutral_ = true;
	} else if (shoulder) {
		panel_ = Guide;
	} else if (back || accept) {
		if (!back) {
			pad.apply(*editing_, device_calibration_);
			if (glance_) *glance_ = draft_glance_;
			profile_notice_.clear();
		}
		editing_.reset();
		pad.sample(false);
	} else if (f.hit(SDL_CONTROLLER_BUTTON_X) || f.hit(SDL_CONTROLLER_BUTTON_Y) ||
	           f.hit(SDL_CONTROLLER_BUTTON_LEFTSTICK)) {
		auto calibration = editing_->calibration;
		editing_ = f.hit(SDL_CONTROLLER_BUTTON_X) ? Bindings{} :
		           f.hit(SDL_CONTROLLER_BUTTON_Y) ? Bindings::split() : Bindings::pairs();
		editing_->calibration = calibration;
	} else if (step && f.y) {
		const int rows = Bindings::count + int(glance_ != nullptr);
		row_ = (row_ + f.y + rows) % rows;
	} else if (step && glance_ && row_ == Bindings::count) {
		using Mode = Glance::Mode;
		constexpr Mode choices[] = {Mode::Off,Mode::Fixed18,Mode::Fixed25,Mode::Capped,Mode::Evade,Mode::Flick,Mode::Swivel};
		const auto at = std::find(std::begin(choices), std::end(choices), draft_glance_) - std::begin(choices);
		const int size = int(std::size(choices));
		draft_glance_ = choices[(int(at) + size + f.x) % size];
	} else if (step) editing_->cycle(row_, f.x);
}

void Menu::tick(Gamepad &pad, AppManager &app, uint32_t elapsed_ms) {
	look_ = {};
	trial_frame_ = {};
	bool notice = !app.notifications.empty();
	bool mouse_busy = mouse_down_ && (notice || app.current);
	bool setup = settings_page(app);
	bool changed = page_.lock() != app.current;
	if (owner_ != pad.number()) {
		if (editing_ && device_calibration_) profile_notice_ = "Controller changed. Calibration reset.";
		profiles_ = {};
		original_ = {};
		preview_ = {};
		draft_note_.clear();
		device_calibration_ = false;
	}
	if (changed || !setup || pad.waiting() || owner_ != pad.number()) {
		editing_.reset();
		connection_help_ = controls_focus_ = false;
	}
	auto *gui = app.current ? app.current->gui.get() : nullptr;
	bool modal = gui && gui->directional_dialog();
	if (modal && (pad.waiting() || (dialog_ && pad.owner_epoch() != dialog_owner_))) {
		gui->key(SDLK_ESCAPE);
		modal = false;
	}
	bool restore = dialog_ && !modal && !changed;
	if (dialog_ != modal) {
		dialog_neutral_ = true;
		dialog_ = modal;
		dialog_owner_ = pad.owner_epoch();
		dir_ = 0;
	}
	pad.lock_editor(editing_.has_value() || (modal && pad.connected()));
	Frame f = pad.sample(!mouse_busy && (notice || ready(app)), editing_ ? &*editing_ : nullptr, setup && !changed);
	owner_ = pad.number();
	if (!pad.connected()) controller_pointer_ = false;
	if (changed || !pad.connected()) return_focus_ = false;
	if (changed || notice) entering_ = true;
	if (notice && !changed && cursor_ && navigation_ && app.current && app.current->folder != "ChooserListNextBack") {
		// A warning above a 3D actor must not leave that actor lit while
		// the next confirm would activate a different page default.
		return_x_ = x_;
		return_y_ = y_;
		return_focus_ = true;
	}
	if (!pad.connected() || !app.current) selections_.clear();
	available_ = pad.available();
	unsupported_ = pad.unsupported();
	hint_ = setup && !pad.waiting() && (available_ || unsupported_);
	if (hint_) {
		if (!pad.profile_notice().empty()) profile_notice_ = pad.profile_notice();
		else if (editing_) profile_notice_.clear();
		top_button_ = pad.top_button();
		confirm_button_ = top_button_ == "Triangle" ? "Cross" : top_button_ == "Top button" ? "Bottom" : "A";
		char label[21];
		SDL_utf8strlcpy(label, pad.name().c_str(), sizeof(label));
		owner_label_ = "Pad " + std::to_string(owner_) + "   " + label;
		blocker_ = pad.blocker();
	}
	recovery_ = hint_ && owner_ && !f.ready;
	if (!f.ready || changed || notice || !app.current) {
		release();
		if (!hint_) {
			editing_.reset();
			connection_help_ = controls_focus_ = false;
			pad.lock_editor(modal && pad.connected());
		}
		cursor_ = navigation_ = false;
		if (!editing_) dir_ = 0;
		page_ = app.current;
	}
	if (!f.ready && !(hint_ && f.can_edit)) {
		if (editing_) preview_ = pad.raw();
		return;
	}
	bool start = f.hit(SDL_CONTROLLER_BUTTON_START);
	bool back = f.hit(SDL_CONTROLLER_BUTTON_B) || f.hit(SDL_CONTROLLER_BUTTON_BACK);
	bool accept = f.hit(SDL_CONTROLLER_BUTTON_A);
	const bool west = f.hit(SDL_CONTROLLER_BUTTON_X);
	if ((notice || app.current) && (f.x || f.y || f.rx || f.ry || accept || back || start || west))
		controller_pointer_ = true;
	using Vcr = AppManager::Vcr;
	if (notice) {
		if (back || accept || start) {
			if (Gui *g = app.notification_gui()) g->key(back ? SDLK_ESCAPE : SDLK_RETURN);
			pad.sample(false);
		}
		return;
	}
	if (!app.current) {
		if (start && app.in_game_menu_impulse()) pad.sample(false);
		else if (west && app.vcr_input(Vcr::Open)) pad.sample(false);
		else {
			look_ = pad::look(f, &pad.bindings);
			trial_frame_ = f;
			pad.merge(f, app.world.input);
		}
		return;
	}
	// Stock selectors rebuild their lists (and reset to row zero) when
	// returning from the model viewer, a child page or a lock notice.
	// Restore only a controller-originated selection on that same page.
	if (f.ready && entering_) {
		entering_ = false;
		if (controller_pointer_ && gui && app.current->folder == "ChooserListNextBack" &&
		    app.current->name != "SessionSettings") {
			for (auto &t : targets(*app.current)) if (auto *list = dynamic_cast<List *>(t.widget)) {
				for (const auto &old : selections_) if (old.page.lock() == app.current) {
					for (size_t i = 0; i < list->rows.size(); ++i) {
						const auto &row = list->rows[i];
						if (row.selectable && !row.cells.empty() && row.cells.front() == old.label) {
							if (list->selected != int(i)) list->select(int(i));
							break;
						}
					}
				}
				if (list->selected >= 0) focus_widget(app,*list);
				break;
			}
		}
	}
	if ((accept || start) && navigation_ && gui && !gui->modal() && !gui->popup_open() &&
	    app.current->folder == "ChooserListNextBack" && app.current->name != "SessionSettings") {
		selections_.erase(std::remove_if(selections_.begin(),selections_.end(),[&](const Selection &s) {
			return s.page.expired() || s.page.lock() == app.current;
		}),selections_.end());
		for (auto &t : targets(*app.current)) if (auto *list = dynamic_cast<List *>(t.widget)) {
			if (list->selected >= 0 && size_t(list->selected) < list->rows.size()) {
				const auto &cells = list->rows[size_t(list->selected)].cells;
				if (!cells.empty()) selections_.push_back({app.current,cells.front()});
			}
			break;
		}
	}
	if (restore && f.ready && !audio_focus(app, -1)) {
		for (auto &c : app.current->controls)
			if (usable(c) && c.text == "Audio") { move(app, cx(c), cy(c)); break; }
	}
	// A direction held over a page boundary cannot edit a setting or
	// advance from the first option to Save before the user releases it.
	if (dialog_neutral_) {
		if (changed) dialog_neutral_ = false;
		else if (f.x || f.y || f.held || f.pressed) return;
		else dialog_neutral_ = false;
	}
	// Only navigation repeats. Never issue a burst after a long frame.
	int dir = editing_ && !f.dpad ? 0 : (f.y ? 2 * f.y : f.x);
	delay_ = std::max(0, delay_ - int(std::min(elapsed_ms, 100u)));
	bool step = dir && (dir != dir_ || !delay_);
	if (step) delay_ = dir == dir_ ? 100 : 340;
	dir_ = dir;
	if (editing_) {
		edit(pad, f, step, elapsed_ms);
		pad.lock_editor(editing_.has_value());
		return;
	}
	if (auto *g = gui; modal) {
		// A modal page owns the whole input. A cancel always wins, including
		// over a simultaneous confirm. Never click the page behind it.
		release();
		cursor_ = false;
		if (back) g->key(SDLK_ESCAPE);
		else if (step) g->key(f.y < 0 ? SDLK_UP : f.y > 0 ? SDLK_DOWN : f.x < 0 ? SDLK_LEFT : SDLK_RIGHT);
		else if (accept) g->key(SDLK_RETURN);
		else if (f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) g->key(SDLK_PAGEUP);
		else if (f.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) g->key(SDLK_PAGEDOWN);
		return;
	}
	// Re-resolve the opener after popup/dialog teardown. Never keep a
	// widget pointer across a callback that may rebuild an entire panel.
	if (return_focus_ && (!gui || (!gui->popup_open() && !gui->modal()))) {
		return_focus_ = false;
		for (const auto &t : targets(*app.current)) if (t.contains(return_x_,return_y_)) {
			if (t.widget) focus_widget(app,*t.widget);
			else {
				move(app,t.x(),t.y());
				navigation_ = true;
			}
			break;
		}
	}
	if (gui && gui->popup_open()) {
		release();
		if (back) gui->controller_popup_key(SDLK_ESCAPE);
		else if (step && f.y) gui->controller_popup_key(f.y < 0 ? SDLK_UP : SDLK_DOWN);
		else if (f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) gui->controller_popup_key(SDLK_PAGEUP);
		else if (f.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) gui->controller_popup_key(SDLK_PAGEDOWN);
		else if (accept && (navigation_ || !cursor_)) gui->controller_popup_key(SDLK_RETURN);
		else {
			if (f.rx || f.ry) pointer(app, f, elapsed_ms);
			if (accept) { app.mouse_button(true); app.mouse_button(false); }
		}
		if (gui->popup_open() && (step || f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) ||
		    f.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) && gui->focused())
			focus_widget(app,*gui->focused());
		if (!gui->popup_open()) dialog_neutral_ = true;
		return;
	}
	if (gui && gui->modal()) {
		release();
		app.last_scancode = 0;
		if (back) gui->key(SDLK_ESCAPE);
		else if (step) direction(app,f.y ? 0 : f.x,f.y);
		else if (f.rx || f.ry) pointer(app,f,elapsed_ms);
		if (!back && !step && (accept || start)) {
			if (!cursor_ || navigation_) {
				if (!activate_widget(app)) gui->key(SDLK_RETURN);
			} else { app.mouse_button(true); app.mouse_button(false); }
		}
		if (!gui->modal()) dialog_neutral_ = true;
		return;
	}
	if (navigation_ && gui && app.current->open_tab() && gui->focused() && gui->focused()->disabled) {
		for (const auto &t : targets(*app.current)) if (t.widget) {
			focus_widget(app,*t.widget);
			break;
		}
	}
	if (app.current->name == "VCRControls" && gui && !gui->modal()) {
		// Zero asks whether the card is open. Negative symbols are single
		// controller actions and have no matching keyboard release.
		if (app.replay_review_key && app.replay_review_key(0)) {
			release();
			cursor_ = false;
			if (back || accept) {
				app.replay_review_key(back ? -SDLK_ESCAPE : -SDLK_RETURN);
				pad.sample(false);
			}
			return;
		}
		// A speed/observer popup owns the pointer and Back. Keep the
		// regular right-stick cursor and slider capture available too.
		if (back || west) {
			release();
			if (!gui->key(SDLK_ESCAPE) && app.vcr_input(Vcr::Close)) pad.sample(false);
			return;
		}
		// Once the player points, A is exclusively a click, including over
		// gaps or disabled pins. Never play the tape on a missed click.
		if (f.rx || f.ry) cursor_ = true;
		if (drag_.expired() && !dynamic_cast<List *>(gui->focused())) {
			const bool earlier = f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
			const bool later = f.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
			if (earlier || later) {
				if (earlier != later && !(f.down(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) && f.down(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)))
					app.vcr_input(earlier ? Vcr::Earlier : Vcr::Later);
				cursor_ = false;
				return;
			}
			if (f.hit(SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || f.hit(SDL_CONTROLLER_BUTTON_DPAD_UP)) {
				if (f.x == 1 && f.y == 0) app.vcr_input(Vcr::Step);
				cursor_ = false;
				return;
			}
			if (accept && !cursor_) {
				app.vcr_input(Vcr::PlayPause);
				return;
			}
		}
	}
	if (!back && !start && drag_.expired() && app.current->name == "Options" &&
	    f.hit(SDL_CONTROLLER_BUTTON_X) && app.current->key(app, SDLK_x)) {
		pad.lock_editor(gui && gui->directional_dialog() && pad.connected());
		cursor_ = false;
		return;
	}
	if (hint_ && f.hit(SDL_CONTROLLER_BUTTON_Y)) {
		begin_edit(pad, app, f.dpad);
		return;
	}
	// An extra row above Single Player or Resume. It belongs to the
	// overlay, so its confirm must never click the button behind it.
	if (hint_ && drag_.expired()) {
		auto *first = choice(*app.current, false);
		bool at_first = !cursor_ || (first && first->contains(x_, y_));
		if (step && f.y < 0 && at_first && (f.ready || f.dpad)) {
			controls_focus_ = true;
			move(app, 0.21f, 0.05f);
			cursor_ = false;
		}
		if (controls_focus_) {
			if (back || start || (step && (f.y > 0 || f.x))) {
				controls_focus_ = false;
				if (first) move(app, cx(*first), cy(*first));
			} else if (accept) begin_edit(pad, app, f.dpad);
			else if (f.ready && (f.rx || f.ry)) controls_focus_ = false;
			else return;
			if (back || start || accept || step) return;
		}
	}
	if (!f.ready) return;
	if (!f.down(SDL_CONTROLLER_BUTTON_A)) release();
	if (gui && !gui->modal() && drag_.expired() && app.current->name == "Options") {
		auto &rows = app.current->audio_rows;
		auto *hover = cursor_ ? gui->hovered() : nullptr;
		auto it = std::find(rows.begin(), rows.end(), hover);
		if (it != rows.end()) {
			auto *slider = dynamic_cast<Slider *>(*it);
			if (back || start || (step && !slider && f.x < 0 && !f.y)) {
				for (auto &c : app.current->controls)
					if (usable(c) && c.text == "Audio") { move(app, cx(c), cy(c)); break; }
				dialog_neutral_ = true;
				return;
			}
			if (step && f.y) {
				const int count = int(rows.size());
				audio_focus(app, (int(it-rows.begin())+f.y+count)%count);
				return;
			}
			if (slider && step && f.x) {
				const float value = std::clamp(slider->value + .05f*f.x, 0.f, 1.f);
				if (value != slider->value) {
					slider->value = value;
					if (slider->bound) *slider->bound = value;
					if (slider->on_change) slider->on_change(value);
				}
				audio_focus(app, int(it-rows.begin()));
				return;
			}
			if (accept) {
				if (slider) audio_focus(app, -1);
				else if (auto *button = dynamic_cast<Button *>(*it)) {
					button->click();
					pad.lock_editor(gui->directional_dialog() && pad.connected());
					cursor_ = false;
				}
				return;
			}
		} else if (!back && !start && cursor_ && (accept || (step && f.x > 0 && !f.y))) {
			for (auto &c : app.current->controls) {
				if (!usable(c) || c.text != "Audio" || !c.contains(x_,y_)) continue;
				// Confirm enters the panel. Focus the optional action directly,
				// or the first volume when playing without an extension.
				if (rows.empty()) app.current->click(app, c);
				audio_focus(app, rows.size() > 2 ? -1 : 0);
				dialog_neutral_ = true;
				return;
			}
		}
	}
	if (back || start) {
		release();
		if (back && navigation_ && gui && app.current->name == "SessionSettings" && dynamic_cast<Canvas *>(gui->focused())) {
			direction(app,0,0);
			return;
		}
		if (back && navigation_ && gui && gui->focused()) if (const auto *tab=app.current->open_tab()) {
			gui->set_focus(nullptr);
			move(app,cx(*tab),cy(*tab));
			return;
		}
		select(app, back);
		return;
	}
	if (app.current->name == "SessionSettings" && drag_.expired()) {
		bool prev = f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER), next = f.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
		if (prev || next) {
			if (prev != next) direction(app,0,prev ? -1 : 1,true);
			return;
		}
	}
	if (f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) app.wheel(1);
	if (f.hit(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) app.wheel(-1);
	if (step && drag_.expired()) direction(app, f.y ? 0 : f.x, f.y);
	// A simultaneous first nudge and confirm belongs to the focused
	// button. Do not click wherever the pointer last happened to be.
	if ((f.rx || f.ry) && !(accept && !cursor_)) pointer(app, f, elapsed_ms);
	if (accept) {
		if (hint_ && cursor_ && controls_hit(x_, y_)) {
			begin_edit(pad, app, f.dpad);
		} else if (activate_widget(app)) {
			return;
		} else if (!cursor_ || app.current->folder == "SinglePlayerLoading" ||
		           (navigation_ && gui && dynamic_cast<List *>(gui->focused()))) {
			select(app, false);
		} else {
			auto page = app.current;
			bool slider = page->gui && dynamic_cast<Slider *>(page->gui->hovered());
			app.mouse_button(true);
			// Only a slider needs capture across frames. All ordinary clicks
			// finish here, even when the physical button stays down.
			if (slider && f.down(SDL_CONTROLLER_BUTTON_A)) drag_ = page;
			else {
				app.mouse_button(false);
				if (navigation_ && app.current == page && page->gui) {
					const auto *tab = page->open_tab();
					if (tab && tab->contains(x_,y_)) {
						for (const auto &t : targets(*page)) if (t.widget) {
							focus_widget(app,*t.widget);
							break;
						}
					}
				}
			}
		}
	}
}

bool Menu::visible(const AppManager &app) const {
	return app.current && page_.lock() == app.current && app.notifications.empty() && ready(app) &&
	       (cursor_ || hint_ || (controller_pointer_ && app.current->name == "SessionSettings"));
}

namespace {
struct PanelPainter {
	std::vector<DrawItem> &out;

	void panel(float l, float t, float r, float b, bool highlight) {
		DrawItem d;
		d.x0 = l, d.y0 = t, d.x1 = r, d.y1 = b;
		d.rgba[0] = 0.02f, d.rgba[1] = highlight ? 0.32f : 0.06f, d.rgba[2] = highlight ? 0.42f : 0.10f, d.rgba[3] = 0.96f;
		out.push_back(d);
	}
	void text(float x, float y, float pixels, const std::string &s, bool cyan = false) {
		DrawItem d;
		d.kind = DrawItem::Text;
		d.text = s;
		d.x0 = x, d.y0 = y, d.size = pixels / 600.f, d.centered = true;
		if (cyan) d.rgba[0] = 0.25f;
		out.push_back(d);
	}
	void block(float x, float y, float w, float h, float r, float g, float b) {
		DrawItem d;
		d.x0 = x - w / 2, d.x1 = x + w / 2;
		d.y0 = y - h / 2, d.y1 = y + h / 2;
		d.rgba[0] = r, d.rgba[1] = g, d.rgba[2] = b;
		out.push_back(d);
	}
};

std::string percent(float value) {
	return std::to_string(int(std::lround(100.f * std::clamp(value, 0.f, 1.f)))) + "%";
}
}  // namespace

void Menu::diagnostic(std::vector<DrawItem> &out) const {
	PanelPainter ui{out};
	const auto &cal = editing_->calibration;
	auto raw = [&](int axis) { return preview_.raw[axis] / 32768.f; };
	float lx = raw(SDL_CONTROLLER_AXIS_LEFTX), ly = raw(SDL_CONTROLLER_AXIS_LEFTY);
	float rx = raw(SDL_CONTROLLER_AXIS_RIGHTX), ry = raw(SDL_CONTROLLER_AXIS_RIGHTY);
	float lt = raw(SDL_CONTROLLER_AXIS_TRIGGERLEFT), rt = raw(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
	ui.panel(0.08f, 0.06f, 0.92f, 0.94f, false);
	if (panel_ == Tune) {
		ui.text(0.5f, 0.115f, 22, "CALIBRATION", true);
		ui.text(0.5f, 0.18f, 14, "D-pad up/down selects a setting. Left/right adjusts it.");
		static const char *labels[] = {"Move at", "Stop below", "Trigger press", "Trigger release", "Cursor dead zone"};
		for (int i = 0; i < Calibration::Count; ++i) {
			float y = 0.255f + 0.075f * i;
			float fill = 0.215f * cal.percent(i) / 100.f;
			if (tuning_row_ == i) ui.panel(0.14f, y - 0.033f, 0.86f, y + 0.033f, true);
			ui.text(0.29f, y, 16, labels[i]);
			ui.block(0.5575f, y, 0.215f, 0.014f, 0.13f, 0.22f, 0.28f);
			ui.block(0.45f + fill / 2, y, fill, 0.014f, 0.31f, 0.97f, 0.91f);
			ui.text(0.76f, y, 16, std::to_string(cal.percent(i)) + "%", tuning_row_ == i);
		}
		ui.text(0.5f, 0.635f, 14, "Release stays at least five percentage points below activation.");
		ui.text(0.5f, 0.70f, 15, "Live travel      Left stick  " + percent(std::hypot(lx, ly)) +
		        "     Right stick  " + percent(std::hypot(rx, ry)) + "     LT  " + percent(lt) + "     RT  " + percent(rt), true);
		ui.text(0.5f, 0.785f, 16, "Start  Test inputs       X  Reset thresholds");
		ui.text(0.5f, 0.86f, 15, "A  Keep edits       B  Undo       Apply in Gamepad to finish", true);
		return;
	}
	ui.text(0.29f, 0.115f, 20, "TEST INPUTS", true);
	ui.text(0.695f, 0.115f, 18, comparison_.name(), true);
	auto stick = [&](float x, float u, float v, const char *name) {
		ui.text(x, 0.18f, 14, std::string(name) + "  " + percent(std::hypot(u, v)));
		ui.block(x, 0.315f, 0.16f, 0.21f, 0.06f, 0.14f, 0.20f);
		ui.block(x, 0.315f, 0.15f, 0.002f, 0.22f, 0.36f, 0.44f);
		ui.block(x, 0.315f, 0.002f, 0.20f, 0.22f, 0.36f, 0.44f);
		ui.block(x + u * 0.073f, 0.315f + v * 0.096f, 0.012f, 0.016f, 0.35f, 1.f, 0.90f);
	};
	stick(0.245f, lx, ly, "Left stick");
	stick(0.755f, rx, ry, "Right stick");
	static const char *directions[] = {"Forward left", "Forward", "Forward right", "Left", "Neutral", "Right",
	                                   "Back left", "Back", "Back right"};
	ui.text(0.50f, 0.18f, 15, directions[(preview_.y + 1) * 3 + preview_.x + 1], true);
	for (int x = -1; x <= 1; ++x)
		for (int y = -1; y <= 1; ++y) {
			bool selected = x == preview_.x && y == preview_.y;
			ui.block(0.5f + x * 0.052f, 0.315f + y * 0.07f, 0.047f, 0.063f,
			         selected ? 0.35f : 0.06f, selected ? 1.f : 0.14f, selected ? 0.90f : 0.20f);
		}
	auto trigger = [&](float x, const char *name, float travel) {
		ui.text(x, 0.475f, 14, std::string(name) + "  " + percent(travel));
		ui.block(x, 0.52f, 0.20f, 0.016f, 0.13f, 0.22f, 0.28f);
		if (travel > 0) ui.block(x + 0.1f * (travel - 1), 0.52f, 0.2f * travel, 0.016f, 0.31f, 0.97f, 0.91f);
		for (auto option : {Calibration::TriggerEnter, Calibration::TriggerRelease})
			ui.block(x - 0.10f + 0.002f * cal.percent(option), 0.52f, 0.003f, 0.035f, 1.f, 0.76f, 0.39f);
	};
	trigger(0.29f, "LT", lt);
	trigger(0.71f, "RT", rt);
	bool experimental = comparison_.layout >= Comparison::Stick;
	if (experimental) {
		std::string state = comparison_.role == Comparison::Return ? "Centre stick" :
		                    comparison_.role == Comparison::Look ? "Look" : "Strike";
		ui.text(0.50f, 0.585f, 14, state + "      Wait  " + std::to_string(comparison_.wait_ms) +
		        " ms      Attacks  " + std::to_string(comparison_.activations), true);
	} else if (comparison_.layout == Comparison::Draft && draft_glance_ == Glance::Mode::Evade) {
		using Move = StickMoves::Move;
		auto m = comparison_.move;
		ui.text(0.50f, 0.585f, 14, m == Move::Left ? "RS   Evade left" : m == Move::Right ? "RS   Evade right" :
		        m == Move::Crouch ? "RS   Crouch" : m == Move::Jump ? "RS   Jump" :
		        "RS   Left / right evade     Down crouch     Up jump", m != Move::None);
	} else ui.text(0.50f, 0.585f, 14, "Buttons    " + preview_.active_buttons());
	const auto &in = comparison_.input;
	bool active[] = {in.left_punch, in.jump, in.right_punch, in.left_kick, in.duck_evade(), in.right_kick};
	static const char *actions[] = {"Left punch", "Jump", "Right punch", "Left kick", "Duck / evade", "Right kick"};
	for (int i = 0; i < 6; ++i) {
		float x = 0.26f + 0.24f * (i % 3), y = 0.665f + 0.075f * (i / 3);
		ui.block(x, y, 0.22f, 0.062f, 0.06f, active[i] ? 0.38f : 0.14f, active[i] ? 0.47f : 0.20f);
		ui.text(x, y, 16, actions[i], active[i]);
	}
	if (!blocker_.empty()) ui.text(0.5f, 0.825f, 14, "Combat blocked    " + blocker_);
	else if (experimental) ui.text(0.5f, 0.825f, 14, "Preview only. Upper corners punch, lower corners kick. Centre to reset.");
	else {
		const auto analog = StickPreview::read(preview_, cal);
		auto signed_percent = [](float axis) {
			int amount = int(std::lround(100 * axis));
			return (amount > 0 ? "+" : "") + std::to_string(amount) + "%";
		};
		ui.text(0.5f, 0.825f, 14, "Stick preview    Turn " + signed_percent(analog.turn) +
		        "    Forward " + signed_percent(analog.advance) + (preview_.dpad ? "    D-pad has priority" : "    Digital in fights"));
	}
	ui.text(0.5f, 0.885f, 16, "Back / Select   Compare layouts        Start   Return", true);
}

void Menu::paint(std::vector<DrawItem> &out, int width, int height) const {
	if (width <= 0 || height <= 0) return;
	PanelPainter ui{out};
	auto panel = [&](float l, float t, float r, float b, bool highlight) { ui.panel(l, t, r, b, highlight); };
	auto text = [&](float x, float y, float pixels, const std::string &s, bool cyan = false) { ui.text(x, y, pixels, s, cyan); };
	if (connection_help_) {
		panel(0.12f, 0.28f, 0.88f, 0.72f, false);
		text(0.50f, 0.36f, 22, "GAMEPAD SETTINGS", true);
		text(0.50f, 0.45f, 16, std::to_string(available_) + " mapped     " + std::to_string(unsupported_) + " unavailable");
		text(0.50f, 0.53f, 16, available_ ? "Press the top face button on the pad you want to edit." :
		     "Connect a supported controller or configure an SDL mapping.");
		text(0.50f, 0.64f, 15, "Press any key or click to return", true);
		return;
	}
	if (editing_ && panel_ == Slots) {
		profiles_.draw(ui);
		return;
	}
	if (editing_ && (panel_ == Test || panel_ == Tune)) {
		diagnostic(out);
		return;
	}
	if (editing_ && panel_ == Guide) {
		using game::Input;
		const auto lp = editing_->buttons_for(&Input::left_punch), rp = editing_->buttons_for(&Input::right_punch);
		const auto lk = editing_->buttons_for(&Input::left_kick), rk = editing_->buttons_for(&Input::right_kick);
		const auto pp = editing_->buttons_for(&Input::left_punch, &Input::right_punch);
		const auto kk = editing_->buttons_for(&Input::left_kick, &Input::right_kick);
		panel(0.08f, 0.06f, 0.92f, 0.94f, false);
		text(0.5f, 0.12f, 22, "MOVE GUIDE", true);
		text(0.5f, 0.18f, 15, "Stick or D-pad    Up moves forward. Down backs up. Left/right turn.");
		text(0.5f, 0.23f, 14, "Use + together. A comma means then. A slash means either button.");
		auto row = [&](float y, const char *name, const std::string &command) {
			text(0.285f, y, 15, name);
			text(0.695f, y, command.size() > 35 ? 11 : 14, command, true);
		};
		row(0.31f, "Left side strike", "Left + " + lp);
		row(0.37f, "Right side strike", "Right + " + rp);
		row(0.43f, "Close throw", "Forward + " + (pp == "unbound" ? lp + " + " + rp : pp));
		row(0.49f, "Sidestep", "Left/right + " + editing_->buttons_for(&Input::evade));
		row(0.55f, "Jaguar   Concussion bolt", "Back, forward + " + lp);
		row(0.61f, "Jaguar   Laser", "Back, forward + " + rk);
		row(0.67f, "Jaguar   Leap", "Forward, forward + " + rp);
		row(0.73f, "Warlord   Both weapons", "Double-tap a direction + " + (kk == "unbound" ? lk + " + " + rk : kk));
		text(0.5f, 0.81f, 14, "Examples use the bindings shown in the editor. Moves depend on the robot.");
		text(0.5f, 0.88f, 16, "LB / RB / B   Back to bindings", true);
		return;
	}
	if (editing_) {
		if (first_paint_) {
			fprintf(stderr, "[pad] settings panel drawn for pad %d at %dx%d\n", owner_, width, height);
			first_paint_ = false;
		}
		panel(0.10f, 0.07f, 0.90f, 0.95f, false);
		text(0.25f, 0.135f, 18, "GAMEPAD", true);
		text(0.50f, 0.20f, 14, !blocker_.empty() ? blocker_ + "    Held  " + preview_.active_buttons() :
		     glance_ && row_ == Bindings::count && draft_glance_ == Glance::Mode::Evade ?
		         "Left / right evade. Down crouches. Up jumps. Centre to rearm." :
		     glance_ && row_ == Bindings::count && draft_glance_ == Glance::Mode::Swivel ?
		         "Move the stick to look. Hold unbound RS click for rear view." :
		     glance_ && row_ == Bindings::count ? "Look sideways. Release to return. Movement and attacks stay the same." :
		     draft_note_.empty() ? "D-pad up/down selects a row. Left/right changes the setting." : draft_note_);
		for (int i = 0; i < Bindings::count + int(glance_ != nullptr); ++i) {
			float y = glance_ ? 0.252f + i * 0.047f : 0.27f + i * 0.05f;
			if (i == Bindings::count) {
				if (i == row_) panel(0.21f, y - 0.023f, 0.79f, y + 0.023f, true);
				text(0.35f, y, 16, "Right stick");
				text(0.65f, y, 16, draft_glance_ == Glance::Mode::Off ? "Original view" :
				                   draft_glance_ == Glance::Mode::Evade ? "Evade / Jump" :
				                   draft_glance_ == Glance::Mode::Swivel ? "Swivel / Rear view" :
				                   draft_glance_ == Glance::Mode::Flick ? "Flick look" :
				                   draft_glance_ == Glance::Mode::Fixed18 ? "Glance 18 deg" :
				                   draft_glance_ == Glance::Mode::Fixed25 ? "Glance 25 deg" :
				                   draft_glance_ == Glance::Mode::Capped ? "Glance by FOV" : "Study mode", i == row_);
				continue;
			}
			if (i == row_) panel(0.21f, y - 0.024f, 0.79f, y + 0.024f, true);
			text(0.35f, y, 16, editing_->button_name(i));
			text(0.65f, y, 16, editing_->action_name(i), i == row_);
		}
		text(0.5f, 0.79f, 15, "X Standard    Y Split    L3 Pairs    LB Profiles    RB Move guide", true);
		text(0.5f, 0.845f, 15, "Start  Test inputs       Back / Select  Calibrate", true);
		text(0.5f, 0.90f, 15, "A  Apply for this session       B  Cancel");
		text(0.62f, 0.135f, 14, owner_label_, true);
		return;
	}
	if (hint_) {
		bool selected = controls_focus_ || (cursor_ && controls_hit(x_, y_));
		panel(0.015f, 0.02f, 0.405f, 0.08f, selected);
		if (selected) ui.block(0.022f, 0.05f, 0.008f, 0.052f, 0.40f, 1.f, 0.90f);
		text(0.102f, 0.05f, 16, "Controls", !selected);
		if (owner_) text(0.278f, 0.05f, top_button_ == "Pad Y" ? 11 : 10,
		                 selected ? confirm_button_ + "   Open" : "Up then " + confirm_button_ + "  /  " + top_button_, true);
		else text(0.285f, 0.05f, 13, available_ ? "Top button" : "Connection help", true);
		panel(0.015f, 0.08f, 0.405f, 0.135f, false);
		auto count = std::to_string(available_) + " mapped";
		text(0.21f, 0.1075f, 11, owner_ ? owner_label_ + "    " + count :
		     available_ ? count + "    Start selects a pad" : "No mapped controllers");
		if (recovery_) {
			panel(0.015f, 0.135f, 0.405f, 0.169f, false);
			text(0.21f, 0.152f, 13, blocker_, true);
		} else if (!profile_notice_.empty()) {
			panel(0.015f, 0.135f, 0.405f, 0.169f, false);
			text(0.21f, 0.152f, 12, profile_notice_, true);
		} else if (unsupported_) {
			panel(0.015f, 0.135f, 0.405f, 0.185f, false);
			text(0.21f, 0.16f, 13, std::to_string(unsupported_) + " without a usable mapping");
		}
	}
	if (auto page = page_.lock(); page && page->name == "SessionSettings" && controller_pointer_ && page->gui) {
		auto *g = page->gui.get();
		auto *list = dynamic_cast<List *>(g->focused());
		const char *hint = g->popup_open() ? "Up/Down  Browse     A  Apply     B  Cancel" :
		                   dynamic_cast<Canvas *>(g->focused()) ? "Left/Right  Browse     A  Apply     B  Cancel" :
		                   list && list->controller_checks_only ? "A  Toggle arena     LB/RB  Section" :
		                   list ? "Up/Down  Rules     Right  Values     LB/RB  Section" :
		                   "A  Select     LB/RB  Section";
		if (!g->modal() && (navigation_ || !cursor_)) {
			panel(.18f,.056f,.82f,.103f,false);
			text(.5f,.079f,14,hint,true);
		}
	}
	if (!cursor_) return;
	// A row-sized focus ring distinguishes the controller's destination
	// from permanent selection (blue list row / cyan equipped icon).
	if (auto page = page_.lock(); navigation_ && page && page->gui && page->audio_rows.empty()) {
		auto &g = *page->gui;
		auto *c = g.focused();
		if (c && g.W > 0 && g.H > 0 && c->contains(x_*g.W,y_*g.H) && c->shown()) {
			float left = c->x0, right = c->x1, top = c->y0, bottom = c->y1;
			if (auto *list = dynamic_cast<List *>(c)) {
				if (!list->controller_row(top,bottom)) return;
				left = list->viewer->cx0;
				right = list->viewer->cx1;
			}
			auto line = [&](float x0, float y0, float x1, float y1) {
				DrawItem d;
				d.x0 = x0/g.W; d.x1 = x1/g.W;
				d.y0 = y0/g.H; d.y1 = y1/g.H;
				d.rgba[0] = 1.f; d.rgba[1] = .82f; d.rgba[2] = .24f;
				out.push_back(d);
			};
			const float edge = std::max(2.f, g.H/360.f);
			line(left,top,right,top+edge);
			line(left,bottom-edge,right,bottom);
			line(left,top,left+edge,bottom);
			line(right-edge,top,right,bottom);
			return;
		}
	}
	if (auto page=page_.lock(); page && page->gui && !page->gui->modal()) {
		auto *g = page->gui.get();
		for (auto *row : page->audio_rows) if (g->hovered() == row) {
			DrawItem d;
			d.x0 = row->x0/g->W; d.x1 = row->x1/g->W;
			d.y0 = row->y1/g->H; d.y1 = d.y0 + 3.f/std::max(1, height);
			d.rgba[0] = 1.f; d.rgba[1] = .82f; d.rgba[2] = .24f;
			out.push_back(d);
		}
	}
	// Open centre leaves the target visible. Contrast on both bright and
	// dark surfaces, in the same viewport as the original control markers.
	float scale = std::max(1.f, height / 600.f);
	float dx = scale / width, dy = scale / height;
	auto rect = [&](int x, int y, int w, int h, bool inner) {
		DrawItem d;
		d.x0 = x_ + x * dx, d.x1 = d.x0 + w * dx;
		d.y0 = y_ + y * dy, d.y1 = d.y0 + h * dy;
		d.rgba[0] = inner ? 0.25f : 0.f;
		d.rgba[1] = d.rgba[2] = inner ? 1.f : 0.f;
		out.push_back(d);
	};
	for (int start : {-10, 3}) {
		rect(start, -2, 7, 4, false);
		rect(-2, start, 4, 7, false);
		rect(start + 1, -1, 5, 2, true);
		rect(-1, start + 1, 2, 5, true);
	}
}

}  // namespace pad

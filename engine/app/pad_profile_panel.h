#pragma once
#include "pad_profiles.h"

namespace pad {

// A controller-only draft editor. File writes and applying to the fighter
// are separate decisions. The selected part also applies when saving.
class ProfilePanel {
public:
	void open() {
		store_.refresh();
		mode_ = Select;
		part_ = Profiles::Both;
		status_.clear();
	}

	bool tick(const Frame &f, bool step, Bindings &draft, bool &local, std::string &notice) {
		bool accept = f.hit(SDL_CONTROLLER_BUTTON_A);
		bool back = f.hit(SDL_CONTROLLER_BUTTON_B) || f.hit(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
		bool x = f.hit(SDL_CONTROLLER_BUTTON_X);
		auto &slot = store_.slot(selected_);
		if (back) {
			if (mode_ == Select) return true;
			mode_ = mode_ == Confirm ? Name : Select;
			status_.clear();
			return false;
		}
		if (!store_.enabled()) return false;
		if (mode_ == Confirm) {
			if (accept) {
				bool saved = store_.save(selected_, part_, clean_name(), draft);
				status_ = saved ? "Saved. Cancel in Controls keeps this file." : "Save failed. Reopen Profiles to check the slot.";
				mode_ = Select;
			}
			return false;
		}
		if (mode_ == Name) {
			if (step || x || f.hit(SDL_CONTROLLER_BUTTON_Y)) status_.clear();
			if (accept) {
				if (!clean_name().empty()) mode_ = Confirm;
				else status_ = "Choose a name first.";
			} else if (x) name_[cursor_] = ' ';
			else if (f.hit(SDL_CONTROLLER_BUTTON_Y)) {
				name_.assign(Profiles::letters, ' ');
				cursor_ = 0;
			}
			else if (step && f.y) {
				auto chars = Profiles::alphabet;
				int value = int(chars.find(name_[cursor_]));
				name_[cursor_] = chars[(value + int(chars.size()) - f.y) % int(chars.size())];
			} else if (step) cursor_ = (cursor_ + f.x + Profiles::letters) % Profiles::letters;
			return false;
		}
		if (accept || x) {
			if (slot.invalid) status_ = "Unreadable slot. Choose a different one.";
			else if (accept) {
				if (!store_.load(selected_, part_, draft)) status_ = "Empty slot. Save a draft first.";
				else {
					if (part_ != Profiles::Layout) local = true;
					notice = "Draft   " + slot.name + "   /   " + part_name() + "   /   A to apply";
					return true;
				}
			} else if (!slot.occupied() && part_ != Profiles::Both) status_ = "Use Both for a new slot.";
			else {
				name_ = slot.occupied() ? slot.name : "PAD " + std::to_string(selected_ + 1);
				name_.resize(Profiles::letters, ' ');
				cursor_ = 0;
				mode_ = Name;
				status_.clear();
			}
		} else if (step) {
			status_.clear();
			if (f.y) selected_ = (selected_ + f.y + Profiles::count) % Profiles::count;
			else part_ = Profiles::Part((int(part_) + f.x + 3) % 3);
		}
		return false;
	}

	template <class Painter> void draw(Painter &ui) const {
		ui.panel(0.08f, 0.075f, 0.92f, 0.925f, false);
		ui.text(0.5f, 0.135f, 22, "LOCAL PROFILES", true);
		if (!store_.enabled()) {
			ui.text(0.5f, 0.415f, 17, "Session controls are available. Local saves are off.");
			ui.text(0.5f, 0.49f, 15, "For local saves, set OPENBG_PROFILE_DIR to an absolute folder.");
			ui.text(0.5f, 0.78f, 16, "B   Return", true);
			return;
		}
		auto &slot = store_.slot(selected_);
		if (mode_ == Select) {
			ui.text(0.5f, 0.206f, 15, "Up/down selects a slot. Left/right chooses what to load or save.");
			for (int i = 0; i < Profiles::count; ++i) {
				auto &s = store_.slot(i);
				float y = 0.29f + i * 0.072f;
				if (i == selected_) ui.panel(0.17f, y - 0.032f, 0.83f, y + 0.032f, true);
				ui.text(0.25f, y, 16, std::to_string(i + 1));
				ui.text(0.445f, y, 16, s.invalid ? "Unreadable" : s.occupied() ? s.name : "Empty", i == selected_);
				if (s.occupied()) {
					const auto &cal = s.bindings.calibration;
					ui.text(0.68f, y, 13, "Move " + std::to_string(cal.percent(Calibration::StickEnter)) +
					        "%    Trigger " + std::to_string(cal.percent(Calibration::TriggerEnter)) + "%");
				}
			}
			for (auto part : {Profiles::Both, Profiles::Layout, Profiles::Tuning}) {
				float x = 0.25f + 0.25f * int(part);
				ui.panel(x - 0.12f, 0.553f, x + 0.12f, 0.627f, part == part_);
				ui.text(x, 0.59f, 15, label(part), part == part_);
			}
			ui.text(0.5f, 0.67f, 15, "Loaded calibration applies only to this connected controller.");
			ui.text(0.5f, 0.74f, 15, status_.empty() ? "Apply the draft in Controls. Saving does not apply it." : status_, true);
			ui.text(0.5f, 0.845f, 16, "A   Load into draft      X   Save draft      B   Return");
			return;
		}
		ui.text(0.5f, 0.26f, 18, "Slot " + std::to_string(selected_ + 1) + "    /    " + part_name());
		if (mode_ == Name) {
			for (int i = 0; i < Profiles::letters; ++i) {
				float x = 0.2525f + 0.055f * i;
				ui.panel(x - 0.024f, 0.356f, x + 0.024f, 0.444f, cursor_ == i);
				ui.text(x, 0.40f, 20, std::string(1, name_[i] == ' ' ? '_' : name_[i]), cursor_ == i);
			}
			ui.text(0.5f, 0.54f, 15, "Left/right moves the cursor. Up/down changes the character.");
			ui.text(0.5f, 0.61f, 15, "X   Space      Y   Clear name");
			ui.text(0.5f, 0.70f, 15, status_, true);
			ui.text(0.5f, 0.81f, 16, "A   Review save      B   Cancel", true);
		} else {
			ui.text(0.5f, 0.39f, 20, slot.occupied() ? "Replace " + slot.name + " with " + clean_name() + "?" : "Save " + clean_name() + "?", true);
			ui.text(0.5f, 0.52f, 15, part_ == Profiles::Layout ? "Keep the saved calibration." :
			        part_ == Profiles::Tuning ? "Keep the saved button layout." : "Save the current layout and calibration.");
			ui.text(0.5f, 0.61f, 15, "Cancelling the draft later will leave this file in place.");
			ui.text(0.5f, 0.80f, 16, "A   Confirm save      B   Back", true);
		}
	}

private:
	Profiles store_;
	enum Mode { Select, Name, Confirm } mode_ = Select;
	Profiles::Part part_ = Profiles::Both;
	int selected_ = 0, cursor_ = 0;
	std::string name_, status_;

	static const char *label(Profiles::Part part) {
		return part == Profiles::Both ? "Both" : part == Profiles::Layout ? "Layout only" : "Calibration only";
	}
	const char *part_name() const { return label(part_); }
	std::string clean_name() const {
		auto first = name_.find_first_not_of(' ');
		return first == name_.npos ? "" : name_.substr(first, name_.find_last_not_of(' ') - first + 1);
	}
};

} // namespace pad

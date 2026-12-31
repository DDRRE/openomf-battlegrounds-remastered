// Player-named local slots. Saving is explicit. Hardware identifiers and
// the game's registry, progress and account data never enter this module.
#pragma once

#include "gamepad.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace pad {

class Profiles {
public:
	static constexpr int count = 4, letters = 10;
	static constexpr std::string_view alphabet = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
	enum Part { Both, Layout, Tuning };
	struct Slot {
		std::string name;
		Bindings bindings;
		bool invalid = false;
		bool occupied() const { return !name.empty(); }

		std::string text() const {
			if (name.empty()) return {};
			std::string out = "OpenBG-Pad 1\n" + name + "\n" + bindings.layout() + "\n";
			for (int i = 0; i < Calibration::Count; ++i) {
				if (i) out += ' ';
				out += std::to_string(bindings.calibration.percent(i));
			}
			return out + "\n";
		}
	};

	void refresh() {
		dir_.clear();
		slots_ = {};
#ifdef _WIN32
		auto root = _wgetenv(L"OPENBG_PROFILE_DIR");
#else
		auto root = std::getenv("OPENBG_PROFILE_DIR");
#endif
		if (!root || !*root || !Path(root).is_absolute()) return;
		dir_ = Path(root) / "Gamepads";
		for (int i = 0; i < count; ++i) slots_[i] = read(path(i));
	}
	bool enabled() const { return !dir_.empty(); }
	const Slot &slot(int index) const { return slots_.at(index); }
	const Slot *startup(std::string_view key) const {
		if (!enabled() || key.size() != 1 || key[0] < '1' || key[0] >= '1' + count) return nullptr;
		auto &s = slot(key[0] - '1');
		return s.occupied() ? &s : nullptr;
	}

	bool load(int index, Part part, Bindings &draft) const {
		auto &s = slot(index);
		if (!s.occupied()) return false;
		auto cal = part == Layout ? draft.calibration : s.bindings.calibration;
		if (part != Tuning) draft = s.bindings;
		draft.calibration = cal;
		return true;
	}

	bool save(int index, Part part, const std::string &name, const Bindings &draft) {
		if (!enabled() || index < 0 || index >= count || !valid_name(name)) return false;
		auto &old = slots_[index];
		if (old.invalid || (!old.occupied() && part != Both)) return false;
		Slot next{name, part == Tuning ? old.bindings : draft};
		next.bindings.calibration = part == Layout ? old.bindings.calibration : draft.calibration;

		// An exclusive staging directory per slot prevents two processes
		// from writing the same temporary file. Never overwrite a stale
		// selection, a damaged slot or a future format.
		std::error_code ec;
		std::filesystem::create_directories(dir_, ec);
		if (ec) return false;
		auto target = path(index);
		auto stage = target;
		stage += ".saving";
		if (!std::filesystem::create_directory(stage, ec)) return false;
		const auto temp = stage / "new";
		bool ok = false;
		auto current = read(target);
		if (!current.invalid && old.text() == current.text()) {
			std::ofstream out(temp, std::ios::binary);
			out << next.text();
			out.close();
			if (out && read(temp).text() == next.text()) {
				std::filesystem::rename(temp, target, ec);
				ok = !ec;
			}
		}
		if (ok) old = next;
		else std::filesystem::remove(temp, ec);
		std::filesystem::remove(stage, ec);
		return ok;
	}

private:
	using Path = std::filesystem::path;
	Path dir_;
	std::array<Slot, count> slots_;
	Path path(int index) const { return dir_ / ("slot-" + std::to_string(index + 1) + ".txt"); }
	static bool valid_name(const std::string &s) {
		return !s.empty() && s.size() <= letters && s.front() != ' ' && s.back() != ' ' &&
		       s.find_first_not_of(alphabet) == std::string::npos;
	}
	static Slot read(const Path &file) {
		std::error_code ec;
		if (!std::filesystem::exists(file, ec) && !ec) return {};
		Slot invalid;
		invalid.invalid = true;
		if (ec || !std::filesystem::is_regular_file(file, ec) || ec) return invalid;
		std::ifstream in(file, std::ios::binary);
		char buffer[256];
		in.read(buffer, sizeof(buffer));
		if (!in.eof() || in.bad() || !in.gcount()) return invalid;
		std::string contents(buffer, size_t(in.gcount()));
		std::istringstream lines(contents);
		std::string version, layout, values;
		Slot result;
		if (!std::getline(lines, version) || version != "OpenBG-Pad 1" ||
		    !std::getline(lines, result.name) || !valid_name(result.name) ||
		    !std::getline(lines, layout) || !result.bindings.configure(layout) ||
		    !std::getline(lines, values) || !Calibration::parse(values, result.bindings.calibration) ||
		    result.text() != contents) return invalid;
		return result;
	}
};

} // namespace pad

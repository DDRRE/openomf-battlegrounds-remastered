#pragma once

#include <SDL.h>

#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <SDL_syswm.h>
#include <shellapi.h>
#endif

namespace game_icon {

// The original icon is read from the installed game, never embedded in OpenBG.
class WindowIcon {
public:
	WindowIcon() = default;
	WindowIcon(const WindowIcon &) = delete;
	WindowIcon &operator=(const WindowIcon &) = delete;

	void set(SDL_Window *window, const std::filesystem::path &data_directory) {
#ifdef _WIN32
		SDL_SysWMinfo info{};
		SDL_VERSION(&info.version);
		if (window_ || !SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS) return;

		if (const wchar_t *path = _wgetenv(L"OPENBG_WINDOW_ICON"); path && *path) load_file(path);
		std::error_code error;
		const auto root = std::filesystem::absolute(data_directory / "..", error).lexically_normal();
		if (!error && !large_ && !small_) {
			const auto original = root / "Engine" / "OMFBG.exe";
			// Read the resource directly, without loading the original game as code.
			ExtractIconExW(original.c_str(), 0, &large_, &small_, 1);
		}
		if (!error && !large_ && !small_) load_file(root / "BGIcon.ico");
		if (!large_ && !small_) return;

		window_ = info.info.win.window;
		if (large_) previous_large_ = SendMessageW(window_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(large_));
		if (small_) previous_small_ = SendMessageW(window_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small_));
#else
		(void)window;
		(void)data_directory;
#endif
	}

	~WindowIcon() {
#ifdef _WIN32
		if (window_ && IsWindow(window_)) {
			if (large_) SendMessageW(window_, WM_SETICON, ICON_BIG, previous_large_);
			if (small_) SendMessageW(window_, WM_SETICON, ICON_SMALL, previous_small_);
		}
		if (large_) DestroyIcon(large_);
		if (small_ && small_ != large_) DestroyIcon(small_);
#endif
	}

private:
#ifdef _WIN32
	void load_file(const std::filesystem::path &path) {
		large_ = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON,
		                                     GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_LOADFROMFILE));
		small_ = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON,
		                                     GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_LOADFROMFILE));
	}

	HWND window_ = nullptr;
	HICON large_ = nullptr, small_ = nullptr;
	LRESULT previous_large_ = 0, previous_small_ = 0;
#endif
};

}  // namespace game_icon

// SPDX-License-Identifier: MIT
#pragma once
#include "audio_settings.h"
#include "audio_ab_binding.h"
namespace game::ui { class AppManager; }

namespace audio {
// Call with the player GL context current, after opening the mixer.
// The player must release the returned texture before deleting the context.
unsigned attach_options(game::ui::AppManager &, SettingsSource, ABBinding &);
} // namespace audio

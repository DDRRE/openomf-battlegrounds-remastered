// SPDX-License-Identifier: MIT
#include "audio_panel.h"

#include "game/ui.h"
#include "gl_api.h"
#include <SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace audio {
namespace {
using namespace game::ui;

std::string short_caption(std::string s, size_t limit) {
	for (auto &ch : s)
		if (ch < 32 || ch > 126) ch = ' ';
	if (s.size() > limit) s = s.substr(0, limit - 3) + "...";
	return s;
}

// Player textures in the overlay have the lower row first. Flip once at
// upload time. The artwork never needs to be installed in the game data.
GLuint load_badge(const OpenBGAudioBadgeV1 *badge) {
	if (!badge) return 0;
	std::vector<uint8_t> bytes(badge->byte_count);
	const auto stride = size_t(badge->width) * 4;
	for (uint32_t i = 0; i < badge->height; ++i)
		std::memcpy(bytes.data() + stride * i, badge->rgba + stride * (badge->height - 1 - i), stride);
	GLint bound = 0;
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
	GLuint tex = 0;
	glGenTextures(1, &tex);
	if (tex) {
		glBindTexture(GL_TEXTURE_2D, tex);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, int(badge->width), int(badge->height),
		             0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glGenerateMipmap(GL_TEXTURE_2D);
		glBindTexture(GL_TEXTURE_2D, GLuint(bound));
	}
	return tex;
}

std::string active(const SettingsSource &source) {
	std::string line = source.channels == 8 ? "7.1" : "Stereo";
	if (*source.status.effective) line += "    " + short_caption(source.status.effective, 42);
	return line;
}

// A modal editor inside Options > Audio. Input is interpreted by this
// player only. The library has no drawing, action or file-picker hooks.
class Editor final : public Ctl {
	static constexpr int visible_rows = 7;
	static constexpr float first = .207f, last = .747f, actions = .851f, bottom = .965f;
	static constexpr float minus_left = .521f, minus_right = .575f;
	static constexpr float plus_left = .905f, plus_right = .961f;
	static constexpr float footer_stride = .31f, footer_start = .035f, gutter = .006f;
	static constexpr int footer_index = 3 * visible_rows;
	SettingsSource source_;
	SettingsDraft draft_;
	Dialog &dialog_;
	GLuint badge_;
	std::string notice_;
	uint32_t live_;
	std::vector<LiveMix::Field> levels_;
	std::array<int,LiveMix::Count> initial_levels_{};
	int selected_ = 0, scroll_ = 0, button_ = 2, pressed_ = -1;
	bool conflict_ = false, previewed_ = false;
	int count() const { return draft_.count()+int(levels_.size()); }
	int rows() const { return std::min(count(),visible_rows); }
	bool session_row(int row) const { return row>=draft_.count() && row<count(); }
	LiveMix::Field field(int row) const { return levels_[row-draft_.count()]; }
	bool live_row(int row) const { return session_row(row) || draft_.live(row,live_); }
	void focus_row(int row) {
		selected_ = row;
		if (row == count()) return;
		scroll_ = std::clamp(scroll_, row - rows() + 1, row);
	}
	void adjust(int dir, bool coarse = false) {
		if (selected_ == count()) {
			button_ = (button_ + 3 + dir) % 3;
		} else if (session_row(selected_)) {
			const auto id=field(selected_);
			source_.mix->set(id,source_.mix->get(id)+dir*(coarse ? 10 : 5));
			if (!conflict_) notice_.clear();
		} else {
			draft_.adjust(selected_, dir, coarse);
			if (!conflict_) notice_.clear();
			if (draft_.live(selected_,live_)) preview(selected_);
		}
	}
	void preview(int row=-1) {
		const auto mask=draft_.preview(source_);
		if (mask) {
			previewed_=true;
			if (row>=0 && !draft_.live(row,mask)) notice_="Save to apply this choice next launch.";
			else if (row>=0) std::fprintf(stderr,"[audio] live setting %s = %s\n",draft_.item(row).label,draft_.display(row).c_str());
		} else notice_="Live preview unavailable. Save for next launch.";
	}
	void confirm() {
		if (selected_ != count()) { adjust(1); return; }
		if (button_ == 0) {
			draft_.defaults();
			for (auto id : levels_) source_.mix->set(id,100);
			if (!conflict_) notice_ = "Defaults selected. Save to keep them.";
			if (live_) preview();
			return;
		}
		if (button_ == 1) { cancel(); return; }
		if (conflict_) return;
		using Result = SettingsDraft::Result;
		const auto result = draft_.save(source_);
		if (result == Result::Saved || result == Result::Unchanged) {
			if (result == Result::Saved) std::fprintf(stderr, "[audio] settings saved%s\n",live_ ? "; live rows already applied" : " for next launch");
			dialog_.close();
		} else {
			conflict_ = result == Result::Stale;
			notice_ = conflict_ ? "File changed. Cancel and reopen settings." : "Save failed. Check file permissions.";
		}
	}
	int hit_action(float x, float y) const {
		if (w() <= 0 || h() <= 0) return -1;
		float u = (x - x0) / w(), v = (y - y0) / h();
		if (u < footer_start || u >= 1.f - footer_start) return -1;
		if (v >= actions && v < bottom) {
			const int button = std::clamp(int((u - footer_start) / footer_stride), 0, 2);
			const float local = u - footer_start - button * footer_stride;
			return local >= gutter && local < footer_stride - gutter ? footer_index + button : -1;
		}
		if (v < first || v >= last || !rows()) return -1;
		const float height = (last - first) / rows();
		const int row = std::min(rows() - 1, int((v - first) / height));
		if (v >= first + (row + 1) * height - .004f) return -1;
		const int part = u >= minus_left && u < minus_right ? 1 : u >= plus_left && u < plus_right ? 2 : 0;
		return 3 * row + part;
	}
public:
	Editor(Gui &g, SettingsSource source, SettingsDraft draft, Dialog &dialog, GLuint badge)
		: Ctl(g), source_(source), draft_(draft), dialog_(dialog), badge_(badge), live_(draft.live_mask(source)) {
		if (draft_.page()<0 && source_.mix) for (int i=0;i<LiveMix::Count;++i) {
			if (!(source_.mix_fields & (1u<<i))) continue;
			const auto id=LiveMix::Field(i);
			levels_.push_back(id);
			initial_levels_[id]=source_.mix->get(id);
		}
	}
	void cancel() {
		if (previewed_) draft_.revert(source_);
		for (auto id : levels_) source_.mix->set(id,initial_levels_[id]);
		dialog_.close();
	}
	bool takes_mouse() const override { return true; }
	void mouse_down(float x, float y, int) override {
		pressed_ = hit_action(x, y);
	}
	void mouse_up(float x, float y, bool over) override {
		const int action = pressed_;
		pressed_ = -1;
		if (!over || action < 0 || action != hit_action(x, y)) return;
		if (action >= footer_index) {
			button_ = action - footer_index;
			focus_row(count());
			confirm();
		} else {
			focus_row(scroll_ + action / 3);
			const int part = action % 3;
			if (part) adjust(part == 2 ? 1 : -1);
		}
	}
	bool wheel(int dy) override {
		pressed_ = -1;
		if (dy) focus_row(std::clamp(selected_ - (dy > 0 ? 1 : -1), 0, count()));
		return true;
	}
	bool key(int sym) override {
		pressed_ = -1;
		switch (sym) {
		case SDLK_ESCAPE: cancel(); break;
		case SDLK_UP: focus_row(selected_ ? selected_ - 1 : count()); break;
		case SDLK_DOWN: case SDLK_TAB: focus_row((selected_ + 1) % (count() + 1)); break;
		case SDLK_PAGEUP: case SDLK_LEFT: adjust(-1, sym == SDLK_PAGEUP); break;
		case SDLK_PAGEDOWN: case SDLK_RIGHT: adjust(1, sym == SDLK_PAGEDOWN); break;
		case SDLK_KP_ENTER: case SDLK_RETURN: confirm(); break;
		}
		return true;
	}
	void paint_self(Painter &p) override {
		const Rgba bg{.018f,.032f,.056f,1}, tint{.025f,.059f,.088f,1}, focus{.06f,.24f,.32f,1};
		const Rgba ink{.97f,.98f,1,1}, muted{.67f,.8f,.84f,1}, accent{1,.79f,.24f,1};
		auto x = [&](float r) { return x0 + r * w(); };
		auto y = [&](float r) { return y0 + r * h(); };
		auto text = [&](std::string str, float u, float v, float size, Rgba color, bool center = false) {
			p.text(str, x(u), y(v), h() * size, color, center);
		};
		p.rect(x0,y0,x1,y1,bg);
		p.rect(x0,y0,x1,y(.184f),tint);
		float tx = .052f;
		if (badge_) {
			p.texture(badge_,x(.045f),y(.018f),x(.045f)+.145f*h(),y(.163f));
			tx += .165f*h()/w();
		}
		text(short_caption(draft_.title(), 22), tx, .021f, .056f, ink);
		text("Active    " + short_caption(active(source_), 40), tx, .097f, .033f, muted);
		text(live_ || !levels_.empty() ? "LIVE TUNER" : "NEXT LAUNCH",.825f,.036f,.029f,accent,true);
		constexpr const char *level_names[]={"Room return","Crowd level","Announcer level","Rush level"};
		for (int i = 0; i < rows(); ++i) {
			const int index = scroll_ + i;
			const float top = first + i * (last - first) / rows();
			const float end = first + (i + 1) * (last - first) / rows();
			const bool selected = selected_ == index;
			p.rect(x(.034f), y(top), x(.966f), y(end-.004f), selected ? focus : tint);
			if (selected) p.rect(x(.034f),y(top),x(.041f),y(end-.004f),accent);
			const float line = (top+end) * .5f - .023f;
			const bool session=session_row(index);
			const auto id=session ? field(index) : LiveMix::Room;
			text(short_caption(session ? level_names[id] : draft_.item(index).label,22),.062f,line,.039f,ink);
			if (live_row(index)) text("LIVE",.485f,line+.006f,.024f,accent,true);
			p.rect(x(minus_left),y(top+.009f),x(minus_right),y(end-.013f),selected ? tint : bg);
			p.rect(x(plus_left),y(top+.009f),x(plus_right),y(end-.013f),selected ? tint : bg);
			text("-",(minus_left+minus_right)*.5f,line,.039f,muted,true);
			const auto value=session ? std::to_string(source_.mix->get(id))+"%" : draft_.display(index);
			const bool modified=session ? source_.mix->get(id)!=initial_levels_[id] : draft_.modified(index);
			text(short_caption(value,17),.743f,line,.039f,modified ? accent : ink,true);
			text("+",(plus_left+plus_right)*.5f,line,.039f,muted,true);
		}
		std::string footer = notice_;
		if (footer.empty()) {
			if (selected_ == count())
				footer=live_ || !levels_.empty() ? "Save keeps edits. Cancel restores previous values." : "Save for next launch. Cancel discards edits.";
			else if (session_row(selected_))
				footer="Applies now for this session    LB / RB faster";
			else if (live_)
				footer=draft_.live(selected_,live_) ? "Applies now    Save to keep    LB / RB faster" : "Applies next launch    LB / RB faster";
			else footer="Adjust with arrows    LB / RB faster    B / Esc cancel";
			if (count() > rows() && selected_ < count())
				footer = std::to_string(selected_+1) + " / " + std::to_string(count()) + "    " + footer;
		}
		const float info_size = .032f;
		const float info_width = gui.text_width(footer,h()*info_size);
		text(footer,.50f,.772f,info_size*std::min(1.f,.91f*w()/std::max(1.f,info_width)),
		     notice_.empty() ? muted : accent,true);
		const char *names[] = {"Defaults", "Cancel", "Save"};
		for (int i = 0; i < 3; ++i) {
			const bool hot = selected_ == count() && i == button_;
			const float start = footer_start + i * footer_stride;
			p.rect(x(start+gutter),y(actions),x(start+footer_stride-gutter),y(bottom), hot ? accent : focus);
			text(names[i],start+footer_stride*.5f,.885f,.042f,hot ? bg : ink,true);
		}
	}
};

void open_editor(Gui &g,SettingsSource source,GLuint badge,SettingsDraft draft) {
	auto *dialog = g.open_dialog("",std::min(g.W*.846f,g.H*1.06f),g.H*.81f);
	dialog->directional=true;
	auto *editor=dialog->body->add<Editor>(source,draft,*dialog,badge);
	dialog->on_key=[editor](int key){return editor->key(key);};
	dialog->on_close=[editor]{editor->cancel();};
	std::fprintf(stderr,"[audio] settings opened (%d controls) %s\n",draft.count(),draft.title());
}

void open_mix(Gui &g,SettingsSource source,GLuint badge,SettingsDraft base,ABBinding &ab) {
	std::vector<SettingsDraft> pages{base};
	if(const auto *extra=source.mix_pages()) {
		const auto count=std::min(extra->page_count(source.effect),OPENBG_MIX_MAX_PAGES);
		for(uint32_t index=0;index<count;++index) {
			SettingsDraft draft;
			if(draft.read(source,int(index)))pages.push_back(draft);
		}
	}
	auto *chooser=g.open_dialog(short_caption(base.title(),26) + " Tuner",std::min(g.W*.72f,g.H*.91f),g.H*.63f);
	chooser->directional=true;
	chooser->body->set_fill({.018f,.032f,.056f,1.f});
	const float space=.90f/float(pages.size()+1);
	std::vector<Button *> buttons;
	for(size_t i=0;i<pages.size();++i) {
		const auto page=pages[i];
		auto *button=chooser->body->add<Button>(i?short_caption(page.title(),32):"Listening and levels",Button::Push);
		button->scale(.075f,.05f+i*space,.925f,.05f+(i+.82f)*space);
		button->on_click=[&g,chooser,source,badge,index=page.page()] {
			chooser->close();
			SettingsDraft draft;
			if (draft.read(source,index)) open_editor(g,source,badge,draft);
			else g.user_information("Audio settings", "Settings unavailable. Check the file and try again.", {}, [] {});
		};
		buttons.push_back(button);
	}
	auto *shortcut=chooser->body->add<Button>(std::string("A/B shortcut  ")+ab.label(),Button::Push);
	const float top=.05f+float(pages.size())*space;
	shortcut->scale(.075f,top,.925f,top+.82f*space);
	shortcut->on_click=[&g,shortcut,&ab] {
		ab.cycle();
		g.app.set_registry_string(ABBinding::registry_key,ab.label());
		shortcut->label=std::string("A/B shortcut  ")+ab.label();
	};
	buttons.push_back(shortcut);
	buttons.front()->label_color={.49f,.90f,1.f,1.f};
	chooser->on_key=[chooser,buttons=std::move(buttons),selected=size_t{0}](int key) mutable {
		if (key==SDLK_ESCAPE) { chooser->close(); return true; }
		if (key==SDLK_RETURN || key==SDLK_KP_ENTER) { buttons[selected]->click(); return true; }
		if (key!=SDLK_UP && key!=SDLK_DOWN && key!=SDLK_TAB) return false;
		buttons[selected]->label_color=theme::kText;
		selected=(selected+(key==SDLK_UP ? buttons.size()-1 : 1))%buttons.size();
		buttons[selected]->label_color={.49f,.90f,1.f,1.f};
		return true;
	};
	std::fprintf(stderr,"[audio] tuner categories %zu\n",pages.size());
}

Button *add_controls(Ctl &card, const SettingsSource &source, GLuint badge, const std::string &title, ABBinding &ab) {
	auto *picture = card.add<Canvas>();
	picture->on_paint = [picture,source,badge](Painter &p) {
		auto &g = picture->gui;
		const float x = picture->x0, y = picture->y0, w = picture->w(), h = picture->h();
		const float icon = badge ? std::min(h*.61f,w*.24f) : 0.f;
		p.rect(x,y,x+w,y+h*.82f,{.012f,.028f,.045f,.84f});
		if (badge) p.texture(badge,x+w*.025f,y+h*.41f-icon/2,x+w*.025f+icon,y+h*.41f+icon/2);
		const float cx = x+(w+icon)*.5f;
		p.text(short_caption(active(source),36),cx,y+h*.085f,g.vy(14),theme::kText,true);
		if (*source.status.reason)
			p.text(short_caption(source.status.reason,44),cx,y+h*.622f,g.vy(12),theme::kText,true);
	};
	auto *button = card.add<Button>(short_caption(title,20) + " settings", Button::Push);
	button->keys = {SDLK_x};
	button->scale(badge ? .302f : .095f, .275f, .947f, .57f);
	button->on_click = [source,badge,&g=card.gui,&ab] {
		SettingsDraft draft;
		if (!draft.read(source)) {
			g.user_information("Audio settings", "Settings unavailable. Check the file and try again.", {}, [] {});
			return;
		}
		open_mix(g,source,badge,draft,ab);
	};
	return button;
}
} // namespace

unsigned attach_options(game::ui::AppManager &app, SettingsSource source, ABBinding &ab) {
	SettingsDraft initial;
	if (!initial.read(source)) return 0;
	const auto badge = load_badge(openbg_badge_v1(source.api));
	app.extend_audio = [source,badge,title=std::string(initial.title()),&ab](game::ui::Ctl &body) {
		return add_controls(body,source,badge,title,ab);
	};
	return badge;
}
} // namespace audio

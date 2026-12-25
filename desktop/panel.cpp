#include "panel.hpp"

#include <cstdio>
#include <fstream>

namespace vat::desktop {
namespace {

// Keep roughly the last dozen turns; the log file keeps the full history.
// Layout cost grows with the label length, so keep the text modest.
constexpr std::size_t maxPanelChars = 2000;
constexpr std::size_t maxStreamChars = 700;

} // namespace

Panel::Panel(lv_obj_t* screen, const std::string& fontPath) {
    // tiny_ttf reads memory buffers directly; the lv_fs path would need a
    // registered stdio drive, so load the font bytes ourselves instead.
    // The glyph, bitmap and kerning caches are disabled (size 0): the pinned
    // LVGL snapshot's rb-cache can hand back a NULL entry while streaming text
    // updates, which crashes the app. tiny_ttf's no-cache mode computes glyphs
    // directly, which is affordable for one panel and keeps rendering stable.
    std::ifstream file(fontPath, std::ios::binary);
    if (file) {
        file.seekg(0, std::ios::end);
        const auto size = file.tellg();
        file.seekg(0, std::ios::beg);
        fontData_.resize(static_cast<std::size_t>(size));
        if (!fontData_.empty() && file.read(reinterpret_cast<char*>(fontData_.data()),
                                            static_cast<std::streamsize>(fontData_.size()))) {
            font_ = lv_tiny_ttf_create_data_ex(fontData_.data(), fontData_.size(), 14,
                                               LV_FONT_KERNING_NORMAL, 0);
        }
    }
    if (!font_) {
        std::fprintf(stderr, "Could not load the diagnostics font: %s\n", fontPath.c_str());
        fontData_.clear();
    }

    auto* divider = lv_obj_create(screen);
    lv_obj_remove_style_all(divider);
    lv_obj_set_pos(divider, 0, 240);
    lv_obj_set_size(divider, 320, 1);
    lv_obj_set_style_bg_color(divider, lv_color_hex(0x213643), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(divider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_scrollable(divider, false);

    box_ = lv_obj_create(screen);
    lv_obj_set_pos(box_, 0, 241);
    lv_obj_set_size(box_, 320, 159);
    lv_obj_set_style_bg_color(box_, lv_color_hex(0x0a1119), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(box_, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_border_width(box_, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(box_, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(box_, 6, LV_PART_MAIN);
    lv_obj_set_scrollbar_mode(box_, LV_SCROLLBAR_MODE_AUTO);

    label_ = lv_label_create(box_);
    lv_obj_set_width(label_, 308);
    lv_label_set_long_mode(label_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_color(label_, lv_color_hex(0xa7bcc4), LV_PART_MAIN);
    if (font_) lv_obj_set_style_text_font(label_, font_, LV_PART_MAIN);
    lv_label_set_text(label_, "");
}

Panel::~Panel() {
    if (font_) lv_tiny_ttf_destroy(font_);
}

std::string Panel::bounded(const std::string& text, std::size_t limit) {
    if (text.size() <= limit) return text;
    std::size_t cut = text.size() - limit;
    while (cut < text.size() && (text[cut] & 0xC0) == 0x80) ++cut;
    return "…" + text.substr(cut);
}

void Panel::redraw() {
    // Only snap to the bottom when the reader already stayed at the bottom;
    // dragging the scrollbar up must not be yanked back by new content.
    const bool atBottom = lv_obj_get_scroll_top(box_) <= 0;
    lv_label_set_text(label_, bounded(text_ + preview_, maxPanelChars).c_str());
    lv_obj_update_layout(label_);
    if (atBottom) lv_obj_scroll_to_y(box_, LV_COORD_MAX, LV_ANIM_OFF);
}

void Panel::commit(const std::string& block) {
    preview_.clear();
    text_ += block;
    if (text_.size() > maxPanelChars) {
        const std::size_t cut = text_.size() - maxPanelChars;
        text_.erase(0, cut);
        while (!text_.empty() && (text_[0] & 0xC0) == 0x80) text_.erase(0, 1);
    }
    redraw();
}

void Panel::heard(const std::string& text) {
    header_ = "◆ 听到「" + text + "」";
    preview_.clear();
    redraw();
}

void Panel::imagery(const std::string& text) {
    if (header_.empty()) header_ = "◆ ";
    header_ += " · 联想 " + text;
    redraw();
}

void Panel::streaming(const std::string& partial) {
    if (header_.empty()) header_ = "◆ ";
    preview_ = "\n[回应] " + bounded(partial, maxStreamChars) + "\n";
    redraw();
}

void Panel::turn(const DialogueTrace& trace) {
    std::string block = (header_.empty() ? std::string("◆ ") : header_) +
        " · " + trace.outcome + " " + std::to_string(trace.elapsedMs) + " ms\n";
    if (!trace.thinking.empty()) {
        block += "[思考] " + trace.thinking + "\n";
    }
    block += "[输出] " + (trace.output.empty() ? "（没有回答）" : trace.output) + "\n" +
        "[输入] " + trace.prompt + "\n";
    header_.clear();
    commit(block);
}

void Panel::note(const std::string& text) {
    std::string block = (header_.empty() ? std::string("◆ ") : header_ + " · ") + text + "\n";
    header_.clear();
    commit(block);
}

} // namespace vat::desktop

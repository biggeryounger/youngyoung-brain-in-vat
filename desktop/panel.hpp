#pragma once

#include "dialogue.hpp"

#include <lvgl.h>

#include <cstdint>
#include <string>
#include <vector>

namespace vat::desktop {

// The diagnostics panel below the tank. It shows what the player said, which
// imagery the association hit, and the local model's input, thinking, output
// or fallback reason. Panel content is presentation only and never persisted
// into the nurture snapshot.
class Panel {
public:
    Panel(lv_obj_t* screen, const std::string& fontPath);
    ~Panel();
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;

    bool ready() const { return font_ != nullptr; }

    // Starts the header of the current turn with the recognized text.
    void heard(const std::string& text);
    // Adds the association hint to the pending header.
    void imagery(const std::string& text);
    // Live preview of the in-flight model completion (thinking stream).
    void streaming(const std::string& partial);
    // Commits the finished turn with thinking, output, outcome and elapsed time.
    void turn(const DialogueTrace& trace);
    // Commits a line explaining why the model was not called this turn.
    void note(const std::string& text);

private:
    void commit(const std::string& block);
    void redraw();
    static std::string bounded(const std::string& text, std::size_t limit);

    lv_obj_t* box_;
    lv_obj_t* label_;
    std::vector<std::uint8_t> fontData_;  // must outlive font_
    lv_font_t* font_ = nullptr;
    std::string text_;      // committed history, oldest lines trimmed away
    std::string header_;    // pending "heard / imagery" header of this turn
    std::string preview_;   // transient streaming preview
};

} // namespace vat::desktop

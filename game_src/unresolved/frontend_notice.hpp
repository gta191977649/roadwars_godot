#pragma once
#include "game_src/unresolved/frontend_dialog.hpp"
#include <algorithm>
#include <cctype>

namespace roadwars {
// Modern failure text presented using the original RoadWars notice assets/layout.
inline Result draw_frontend_notice(FrontendCanvas& canvas, std::string_view title,
                                    std::string_view detail, std::string& error) {
    FrontendDialogLayout layout;
    const auto result = frontend_dialog_layout(canvas, true, layout);
    if (result != Result::ok) {
        error = "RoadWars notice assets unavailable";
        return result;
    }
    canvas.sprite(layout.panel_sprite, layout.panel, layout.panel_alpha);
    std::string message(title);
    if (!detail.empty()) {
        message += ": ";
        message += detail;
    }
    for (auto& character : message)
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    const int available_width = std::max(1, layout.panel.width - 32);
    const int top = layout.panel.y + 8;
    const int available_height = std::max(1, layout.buttons[0].y - top - 4);
    float scale = 1;
    std::vector<std::string> lines;
    for (;;) {
        lines.clear();
        for (std::size_t at = 0; at < message.size();) {
            std::size_t count = 1;
            while (at + count < message.size() &&
                   canvas.text_width(FrontendFont::small, message.substr(at, count + 1), scale) <=
                       available_width)
                ++count;
            if (at + count < message.size()) {
                const auto space = message.rfind(' ', at + count - 1);
                if (space != std::string::npos && space > at)
                    count = space - at;
            }
            lines.push_back(message.substr(at, count));
            at += count;
            while (at < message.size() && message[at] == ' ')
                ++at;
        }
        const float line_height = canvas.font_height(FrontendFont::small) * scale + 1;
        if (line_height * lines.size() <= available_height || scale <= .2f)
            break;
        scale *= .85f;
    }
    const float line_height = canvas.font_height(FrontendFont::small) * scale + 1;
    const float block_height = std::max(0.f, line_height * lines.size() - 1);
    const float first_y = std::clamp(
        static_cast<float>(layout.message_y - static_cast<int>(block_height / 2)),
        static_cast<float>(top), std::max(static_cast<float>(top), top + available_height - block_height));
    for (std::size_t line = 0; line < lines.size(); ++line)
        canvas.text(FrontendFont::small, static_cast<float>(layout.message_x),
                    first_y + line * line_height, lines[line], true, scale);
    canvas.sprite(layout.button_sprite, layout.buttons[0]);
    canvas.text(FrontendFont::small, static_cast<float>(layout.button_centers[0][0]),
                static_cast<float>(layout.button_centers[0][1]), "OK", true, 1, 0xff00ff00,
                0xff00ff14, FrontendVerticalAlign::center);
    return Result::ok;
}
} // namespace roadwars

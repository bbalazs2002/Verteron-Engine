// Spire: the HUD texts (timer, targets, messages) and the result line of the finish page.

#include "components.h"

namespace spire {

namespace {

// "mm:ss.t"
void AppendTime(char* out, size_t capacity, size_t& length, float seconds) {
    const int32_t tenths = static_cast<int32_t>(seconds * 10.0f);
    AppendNumber(out, capacity, length, tenths / 600, 2);
    if (length + 1 < capacity) {
        out[length++] = ':';
    }
    AppendNumber(out, capacity, length, (tenths / 10) % 60, 2);
    if (length + 1 < capacity) {
        out[length++] = '.';
    }
    AppendNumber(out, capacity, length, tenths % 10, 1);
}

void AppendText(char* out, size_t capacity, size_t& length, const char* text) {
    while (*text != '\0' && length + 1 < capacity) {
        out[length++] = *text++;
    }
    out[length] = '\0';
}

} // namespace

void HudSystem(vt::SystemContext& ctx) {
    const Game* game = ctx.Read<Game>(First<Game>(ctx));
    if (game == nullptr) {
        return;
    }
    ctx.Each<const HudText, vt::UiText>([&](const HudText& field, vt::UiText& ui) {
        char text[128];
        size_t length = 0;
        text[0] = '\0';
        switch (static_cast<HudField>(field.field)) {
        case HudField::Timer: AppendTime(text, sizeof(text), length, game->time); break;
        case HudField::Targets:
            AppendText(text, sizeof(text), length, "Targets ");
            AppendNumber(text, sizeof(text), length, game->destroyed);
            AppendText(text, sizeof(text), length, " / ");
            AppendNumber(text, sizeof(text), length, game->total);
            break;
        case HudField::Message:
            if (game->messageTime > 0.0f) {
                AppendText(text, sizeof(text), length, game->message.CStr());
            }
            break;
        case HudField::Result:
            AppendText(text, sizeof(text), length, "Time ");
            AppendTime(text, sizeof(text), length, game->time);
            AppendText(text, sizeof(text), length, "   Targets ");
            AppendNumber(text, sizeof(text), length, game->destroyed);
            AppendText(text, sizeof(text), length, " / ");
            AppendNumber(text, sizeof(text), length, game->total);
            if (game->total > 0 && game->destroyed == game->total) {
                AppendText(text, sizeof(text), length, "   100 %");
            }
            break;
        }
        if (!SameText(ui.text.CStr(), text)) {
            ui.text.Set(text);
        }
    });
}

} // namespace spire

#include "ui/UiSystem.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace vt {
namespace {

struct Node {
    Entity entity;
    UiRect rect;
};

bool Contains(const UiElement& e, glm::vec2 p) {
    return p.x >= e.min.x && p.x < e.max.x && p.y >= e.min.y && p.y < e.max.y;
}

// Catches the pointer: elements that draw a background.
bool HitTestable(const World& world, Entity e) {
    return world.Has<UiPanel>(e) || world.Has<UiButton>(e) || world.Has<UiSlider>(e);
}

glm::vec4 Faded(glm::vec4 color) {
    return {color.r, color.g, color.b, color.a * 0.45f};
}

void Solid(UiDrawList& out, glm::vec2 min, glm::vec2 max, glm::vec4 color, f32 radius) {
    if (color.a <= 0.0f || max.x <= min.x || max.y <= min.y) {
        return;
    }
    UiQuad quad;
    quad.min = min;
    quad.max = max;
    quad.color = color;
    quad.radius = std::min(radius, 0.5f * std::min(max.x - min.x, max.y - min.y));
    out.quads.push_back(quad);
}

// An opaque background hides the scene behind its inner rectangle (rounded corners excluded).
void Occluder(UiDrawList& out, glm::vec2 min, glm::vec2 max, glm::vec4 color, f32 radius, glm::vec2 screen) {
    if (color.a < 0.999f) {
        return;
    }
    const glm::vec2 lo = glm::max(min + glm::vec2(radius), glm::vec2(0.0f));
    const glm::vec2 hi = glm::min(max - glm::vec2(radius), screen);
    if (hi.x > lo.x && hi.y > lo.y) {
        out.occluders.emplace_back(lo.x, lo.y, hi.x, hi.y);
    }
}

void Text(UiDrawList& out, const UiFont& font, const UiText& text, const UiElement& e, f32 scale) {
    const std::string_view line = text.text.View();
    if (line.empty() || text.color.a <= 0.0f) {
        return;
    }
    const f32 em = text.size * scale; // pixels per em
    const f32 width = font.Measure(line) * em;
    f32 x = e.min.x;
    if (text.align == static_cast<u32>(UiAlign::Center)) {
        x = 0.5f * (e.min.x + e.max.x - width);
    } else if (text.align == static_cast<u32>(UiAlign::Right)) {
        x = e.max.x - width;
    }
    const f32 box = (font.Ascent() + font.Descent()) * em;
    const f32 baseline = 0.5f * (e.min.y + e.max.y - box) + font.Ascent() * em;
    for (usize i = 0; i < line.size();) {
        const UiGlyph& glyph = font.Glyph(UiFont::NextCodepoint(line, i));
        if (glyph.size.x > 0.0f) {
            UiQuad quad;
            quad.kind = UiQuad::Glyph;
            quad.min = glm::vec2(x, baseline) + glyph.offset * em;
            quad.max = quad.min + glyph.size * em;
            quad.uvMin = glyph.uvMin;
            quad.uvMax = glyph.uvMax;
            quad.color = text.color;
            out.quads.push_back(quad);
        }
        x += glyph.advance * em;
    }
}

} // namespace

bool UiDrawList::operator==(const UiDrawList& other) const {
    // Plain data with zeroed padding: compared bytewise.
    return quads.size() == other.quads.size() && occluders.size() == other.occluders.size() &&
           (quads.empty() || std::memcmp(quads.data(), other.quads.data(), quads.size() * sizeof(UiQuad)) == 0) &&
           (occluders.empty() ||
            std::memcmp(occluders.data(), other.occluders.data(), occluders.size() * sizeof(glm::vec4)) == 0);
}

std::vector<UiElement> LayoutUi(const World& world, glm::vec2 screen, VisibilityView view) {
    World& w = const_cast<World&>(world); // Select over const components only reads
    std::vector<Node> nodes;
    w.Select<const UiRect>().EachWithEntity([&](Entity e, const UiRect& rect) { nodes.push_back({e, rect}); });
    std::unordered_map<Entity, std::vector<usize>> children;
    std::vector<usize> roots;
    for (usize i = 0; i < nodes.size(); ++i) {
        const Parent* parent = world.GetConst<Parent>(nodes[i].entity);
        if (parent != nullptr && world.IsAlive(parent->entity) && world.Has<UiRect>(parent->entity) &&
            parent->entity != nodes[i].entity) {
            children[parent->entity].push_back(i);
        } else {
            roots.push_back(i);
        }
    }
    const auto byLayer = [&](usize a, usize b) {
        if (nodes[a].rect.layer != nodes[b].rect.layer) {
            return nodes[a].rect.layer < nodes[b].rect.layer;
        }
        return nodes[a].entity.index < nodes[b].entity.index;
    };
    const f32 scale = UiScale(screen);
    std::vector<UiElement> out;
    out.reserve(nodes.size());
    // Depth-first; the depth bound stops a parent cycle (its members are never roots, so they are skipped).
    const auto visit = [&](auto&& self, usize index, glm::vec2 parentMin, glm::vec2 parentMax, u32 depth) -> void {
        const Node& node = nodes[index];
        if (depth > 64 || IsHidden(world.GetConst<Visibility>(node.entity), view)) {
            return;
        }
        const UiRect& r = node.rect;
        const glm::vec2 size = glm::max(r.size, glm::vec2(0.0f)) * scale;
        const glm::vec2 at = parentMin + (parentMax - parentMin) * r.anchor + r.offset * scale;
        const glm::vec2 min = at - size * r.pivot;
        out.push_back({node.entity, min, min + size});
        if (const auto it = children.find(node.entity); it != children.end()) {
            std::vector<usize> list = it->second;
            std::sort(list.begin(), list.end(), byLayer);
            for (const usize child : list) {
                self(self, child, min, min + size, depth + 1);
            }
        }
    };
    std::sort(roots.begin(), roots.end(), byLayer);
    for (const usize root : roots) {
        visit(visit, root, glm::vec2(0.0f), screen, 0);
    }
    return out;
}

bool UpdateUiInput(World& world, const std::vector<UiElement>& elements, const UiPointer& pointer, UiInputState& state) {
    // The topmost element under the pointer that catches it.
    const UiElement* top = nullptr;
    if (pointer.inside) {
        for (auto it = elements.rbegin(); it != elements.rend(); ++it) {
            if (Contains(*it, pointer.position) && HitTestable(world, it->entity)) {
                top = &*it;
                break;
            }
        }
    }
    const Entity hover = top != nullptr ? top->entity : kNullEntity;
    // Edges from the events (a whole click between two frames counts), or from the level if a caller gives none.
    const bool pressEdge = pointer.pressed || (pointer.down && !state.wasDown);
    const bool releaseEdge = pointer.released || (!pointer.down && state.wasDown);
    state.wasDown = pointer.down;

    // Per-frame state of every button and slider, also of those not laid out (hidden): a button that hid its own
    // page when clicked would otherwise report the click in every later frame.
    world.Select<UiButton>().Each([](UiButton& button) {
        button.hovered = false;
        button.pressed = false;
        button.clicked = false;
    });
    world.Select<UiSlider>().Each([](UiSlider& slider) {
        slider.changed = false;
        slider.dragging = false;
    });

    if (pressEdge && !hover.IsNull()) {
        if (const UiButton* button = world.GetConst<UiButton>(hover); button != nullptr && button->interactable) {
            state.pressed = hover;
        }
        if (const UiSlider* slider = world.GetConst<UiSlider>(hover); slider != nullptr && slider->interactable) {
            state.dragging = hover;
        }
    }
    for (const UiElement& e : elements) {
        if (UiButton* button = world.Get<UiButton>(e.entity)) {
            const bool over = e.entity == hover && button->interactable;
            button->hovered = over && (state.pressed.IsNull() || state.pressed == e.entity);
            button->pressed = over && pointer.down && state.pressed == e.entity;
            button->clicked = releaseEdge && over && state.pressed == e.entity;
            if (button->clicked) {
                ++button->clicks;
            }
        }
        if (UiSlider* slider = world.Get<UiSlider>(e.entity)) {
            slider->changed = false;
            slider->dragging = pointer.down && state.dragging == e.entity && slider->interactable;
            if (slider->dragging && e.max.x > e.min.x) {
                const f32 t = std::clamp((pointer.position.x - e.min.x) / (e.max.x - e.min.x), 0.0f, 1.0f);
                const f32 value = slider->min + t * (slider->max - slider->min);
                slider->changed = value != slider->value;
                slider->value = value;
            }
        }
    }
    if (!pointer.down) {
        state.pressed = kNullEntity;
        state.dragging = kNullEntity;
    }
    return !hover.IsNull();
}

void BuildUiDraws(const World& world, const std::vector<UiElement>& elements, glm::vec2 screen, const UiFont* font,
                  UiDrawList& out) {
    out.Clear();
    const f32 scale = UiScale(screen);
    for (const UiElement& e : elements) {
        if (const UiPanel* panel = world.GetConst<UiPanel>(e.entity)) {
            Solid(out, e.min, e.max, panel->color, panel->cornerRadius * scale);
            Occluder(out, e.min, e.max, panel->color, panel->cornerRadius * scale, screen);
        }
        if (const UiButton* button = world.GetConst<UiButton>(e.entity)) {
            glm::vec4 color = button->pressed ? button->pressedColor : button->hovered ? button->hoverColor : button->color;
            if (!button->interactable) {
                color = Faded(button->color);
            }
            Solid(out, e.min, e.max, color, button->cornerRadius * scale);
            Occluder(out, e.min, e.max, color, button->cornerRadius * scale, screen);
        }
        if (const UiSlider* slider = world.GetConst<UiSlider>(e.entity)) {
            const f32 height = e.max.y - e.min.y;
            const f32 mid = 0.5f * (e.min.y + e.max.y);
            const f32 track = std::max(2.0f, height * 0.3f);
            const f32 range = slider->max - slider->min;
            const f32 t = range != 0.0f ? std::clamp((slider->value - slider->min) / range, 0.0f, 1.0f) : 0.0f;
            const f32 x = e.min.x + t * (e.max.x - e.min.x);
            const auto tint = [&](glm::vec4 c) { return slider->interactable ? c : Faded(c); };
            Solid(out, {e.min.x, mid - 0.5f * track}, {e.max.x, mid + 0.5f * track}, tint(slider->trackColor), track);
            Solid(out, {e.min.x, mid - 0.5f * track}, {x, mid + 0.5f * track}, tint(slider->fillColor), track);
            const f32 knob = 0.5f * height;
            Solid(out, {x - knob, mid - knob}, {x + knob, mid + knob}, tint(slider->handleColor), knob);
        }
        if (const UiText* text = world.GetConst<UiText>(e.entity); text != nullptr && font != nullptr && font->IsLoaded()) {
            Text(out, *font, *text, e, scale);
        }
    }
}

} // namespace vt

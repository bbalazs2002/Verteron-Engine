#include <gtest/gtest.h>

#include <fstream>
#include <iterator>

#include "ecs/World.h"
#include "scene/SceneComponents.h"
#include "ui/UiFont.h"
#include "ui/UiSystem.h"

namespace vt {
namespace {

const glm::vec2 kScreen(1920.0f, 1080.0f); // UI pixels == screen pixels

class UiTest : public ::testing::Test {
protected:
    UiTest() : world(registry) { RegisterSceneComponents(registry); }

    Entity Element(UiRect rect, Entity parent = kNullEntity) {
        const Entity e = world.Create();
        world.Add(e, rect);
        if (!parent.IsNull()) {
            world.Add(e, Parent{parent});
        }
        return e;
    }
    static UiRect Rect(glm::vec2 anchor, glm::vec2 pivot, glm::vec2 offset, glm::vec2 size, i32 layer = 0) {
        UiRect r;
        r.anchor = anchor;
        r.pivot = pivot;
        r.offset = offset;
        r.size = size;
        r.layer = layer;
        return r;
    }
    const UiElement* Find(const std::vector<UiElement>& elements, Entity e) {
        for (const UiElement& element : elements) {
            if (element.entity == e) {
                return &element;
            }
        }
        return nullptr;
    }

    ComponentRegistry registry;
    World world;
};

TEST_F(UiTest, LaysOutAnchorsPivotsParentsAndLayers) {
    const Entity corner = Element(Rect({1, 0}, {1, 0}, {-10, 10}, {100, 50})); // top right, 10 px in
    const Entity panel = Element(Rect({0.5f, 0.5f}, {0.5f, 0.5f}, {0, 0}, {400, 200}, 5));
    const Entity child = Element(Rect({0, 1}, {0, 1}, {0, 0}, {40, 20}), panel); // bottom left of the panel
    const Entity low = Element(Rect({0.5f, 0.5f}, {0.5f, 0.5f}, {0, 0}, {10, 10}, -1));
    const std::vector<UiElement> elements = LayoutUi(world, kScreen, VisibilityView::Game);
    ASSERT_EQ(elements.size(), 4u);
    EXPECT_EQ(Find(elements, corner)->min, glm::vec2(1810, 10));
    EXPECT_EQ(Find(elements, panel)->min, glm::vec2(760, 440));
    EXPECT_EQ(Find(elements, child)->min, glm::vec2(760, 620));
    EXPECT_EQ(elements.front().entity, low);  // lowest layer first
    EXPECT_EQ(elements.back().entity, child); // children after (over) their parent

    // Half the height: everything scales by one half.
    const std::vector<UiElement> small = LayoutUi(world, kScreen * 0.5f, VisibilityView::Game);
    EXPECT_EQ(Find(small, panel)->max - Find(small, panel)->min, glm::vec2(200, 100));

    // Hidden in the game: the subtree goes.
    world.Add(panel, Visibility{false, true});
    EXPECT_EQ(LayoutUi(world, kScreen, VisibilityView::Game).size(), 2u);
    EXPECT_EQ(LayoutUi(world, kScreen, VisibilityView::Editor).size(), 4u);
}

TEST_F(UiTest, ButtonsClickAndSlidersDrag) {
    const Entity button = Element(Rect({0, 0}, {0, 0}, {100, 100}, {200, 50}));
    world.Add(button, UiButton{});
    const Entity slider = Element(Rect({0, 0}, {0, 0}, {100, 300}, {200, 20}));
    world.Add(slider, UiSlider{});
    const Entity label = Element(Rect({0, 0}, {0, 0}, {100, 100}, {200, 50})); // text over the button
    world.Add(label, UiText{});
    UiInputState state;
    auto step = [&](glm::vec2 at, bool down) {
        return UpdateUiInput(world, LayoutUi(world, kScreen, VisibilityView::Game), UiPointer{at, down, true}, state);
    };
    EXPECT_TRUE(step({150, 120}, false)); // text does not catch the pointer: the button below does
    EXPECT_TRUE(world.Get<UiButton>(button)->hovered);
    step({150, 120}, true);
    EXPECT_TRUE(world.Get<UiButton>(button)->pressed);
    EXPECT_FALSE(world.Get<UiButton>(button)->clicked);
    step({150, 120}, false);
    EXPECT_TRUE(world.Get<UiButton>(button)->clicked);
    EXPECT_EQ(world.Get<UiButton>(button)->clicks, 1u);
    step({150, 120}, false);
    EXPECT_FALSE(world.Get<UiButton>(button)->clicked); // one frame only

    // Pressed on the button, released outside: no click.
    step({150, 120}, true);
    step({50, 50}, false);
    EXPECT_EQ(world.Get<UiButton>(button)->clicks, 1u);
    EXPECT_FALSE(step({50, 50}, false)); // not over the UI

    // The slider follows the drag, also outside its rectangle (clamped).
    step({110, 310}, true);
    step({200, 310}, true);
    EXPECT_NEAR(world.Get<UiSlider>(slider)->value, 0.5f, 1e-5f);
    EXPECT_TRUE(world.Get<UiSlider>(slider)->changed);
    step({900, 900}, true);
    EXPECT_FLOAT_EQ(world.Get<UiSlider>(slider)->value, 1.0f);
    step({900, 900}, false);
    EXPECT_FALSE(world.Get<UiSlider>(slider)->dragging);

    // A whole click between two frames (press and release edges from the events, the button up again).
    UiPointer quick{{150, 120}, false, true};
    quick.pressed = true;
    quick.released = true;
    UpdateUiInput(world, LayoutUi(world, kScreen, VisibilityView::Game), quick, state);
    EXPECT_TRUE(world.Get<UiButton>(button)->clicked);
    EXPECT_EQ(world.Get<UiButton>(button)->clicks, 2u);

    // A button that hides itself when clicked (a menu page's Play) does not stay clicked in the next frames.
    world.Add(button, Visibility{false, true});
    step({150, 120}, false);
    EXPECT_FALSE(world.Get<UiButton>(button)->clicked);
    EXPECT_EQ(world.Get<UiButton>(button)->clicks, 2u);
}

TEST_F(UiTest, OpaqueBackgroundsBecomeOccluders) {
    const Entity opaque = Element(Rect({0, 0}, {0, 0}, {0, 0}, {300, 100}));
    UiPanel solid;
    solid.color = glm::vec4(0.1f, 0.1f, 0.1f, 1.0f);
    solid.cornerRadius = 10.0f;
    world.Add(opaque, solid);
    const Entity glass = Element(Rect({0, 0}, {0, 0}, {400, 0}, {300, 100}));
    world.Add(glass, UiPanel{}); // translucent by default
    UiDrawList draws;
    BuildUiDraws(world, LayoutUi(world, kScreen, VisibilityView::Game), kScreen, nullptr, draws);
    EXPECT_EQ(draws.quads.size(), 2u);
    ASSERT_EQ(draws.occluders.size(), 1u); // only the opaque panel, inset by its corner radius
    EXPECT_EQ(draws.occluders[0], glm::vec4(10, 10, 290, 90));
    UiDrawList again;
    BuildUiDraws(world, LayoutUi(world, kScreen, VisibilityView::Game), kScreen, nullptr, again);
    EXPECT_TRUE(again == draws);
}

TEST(UiFont, BakesLatinGlyphsAndLaysOutText) {
#ifdef __EMSCRIPTEN__
    GTEST_SKIP() << "the source tree is not visible from the WebAssembly tests (the native build covers this)";
#endif
    std::ifstream file(VT_UI_FONT_FILE, std::ios::binary);
    ASSERT_TRUE(file) << VT_UI_FONT_FILE;
    const std::vector<u8> ttf((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    UiFont font;
    ASSERT_TRUE(font.Load(ttf));
    EXPECT_FALSE(font.Load(std::vector<u8>{1, 2, 3}));
    ASSERT_TRUE(font.Load(ttf));
    EXPECT_GE(font.AtlasSize(), 256u);
    EXPECT_GT(font.Glyph('A').size.x, 0.0f);
    EXPECT_GT(font.Glyph(0x0151).size.x, 0.0f); // ő
    EXPECT_EQ(font.Glyph(' ').size.x, 0.0f);    // blank, but it advances
    EXPECT_GT(font.Glyph(' ').advance, 0.0f);
    EXPECT_NEAR(font.Measure("AA"), 2.0f * font.Glyph('A').advance, 1e-6f);
    usize index = 0;
    EXPECT_EQ(UiFont::NextCodepoint("\xC5\x91", index), 0x0151u);
    EXPECT_EQ(index, 2u);
    index = 0;
    EXPECT_EQ(UiFont::NextCodepoint("\xC5", index), 0xFFFDu); // cut sequence

    ComponentRegistry registry;
    World world(registry);
    RegisterSceneComponents(registry);
    const Entity e = world.Create();
    UiRect rect;
    rect.size = {600, 80};
    world.Add(e, rect);
    UiText text;
    text.text = "Hi ő";
    world.Add(e, text);
    UiDrawList draws;
    BuildUiDraws(world, LayoutUi(world, kScreen, VisibilityView::Game), kScreen, &font, draws);
    ASSERT_EQ(draws.quads.size(), 3u); // H, i, ő (the space draws nothing)
    for (const UiQuad& quad : draws.quads) {
        EXPECT_EQ(quad.kind, UiQuad::Glyph);
        EXPECT_GT(quad.min.y, 500.0f); // around the screen's middle line
        EXPECT_LT(quad.max.y, 580.0f);
    }
    EXPECT_TRUE(draws.occluders.empty()); // text never occludes
}

} // namespace
} // namespace vt

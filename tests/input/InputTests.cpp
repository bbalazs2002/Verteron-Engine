// Input state, action evaluation, input names and the bindings file (docs/Architecture.md 11.6).
#include <gtest/gtest.h>

#include "core/serialization/Json.h"
#include "input/InputActions.h"
#include "input/InputState.h"

namespace vt {
namespace {

TEST(InputState, PressedAndReleasedLastOneFrameAndRepeatsAreIgnored) {
    InputState input;
    input.SetKey('W', true);
    EXPECT_TRUE(input.KeyDown('W'));
    EXPECT_TRUE(input.KeyPressed('W'));
    input.EndFrame();
    input.SetKey('W', true); // a key repeat
    EXPECT_FALSE(input.KeyPressed('W'));
    EXPECT_TRUE(input.KeyDown('W'));
    input.SetKey('W', false);
    EXPECT_TRUE(input.KeyReleased('W'));
    EXPECT_FALSE(input.KeyDown('W'));
    input.EndFrame();
    EXPECT_FALSE(input.KeyReleased('W'));
    EXPECT_FALSE(input.KeyDown(100000)); // out of range: never down

    input.SetMouseButton(InputMouseButton::Right, true);
    input.AddMouseDelta({3.0f, -1.0f});
    input.AddMouseDelta({1.0f, 1.0f});
    input.AddWheel({0.0f, 2.0f});
    EXPECT_TRUE(input.MousePressed(InputMouseButton::Right));
    EXPECT_EQ(input.MouseDelta(), glm::vec2(4.0f, 0.0f));
    EXPECT_EQ(input.Wheel().y, 2.0f);
    input.EndFrame();
    EXPECT_EQ(input.MouseDelta(), glm::vec2(0.0f));
    EXPECT_TRUE(input.MouseDown(InputMouseButton::Right));
    input.Clear(); // focus lost: everything up
    EXPECT_FALSE(input.MouseDown(InputMouseButton::Right));
}

TEST(InputActions, ButtonsAndAxesCombineTheirBindings) {
    InputState input;
    const std::vector<InputBinding> move{{InputSource::Key, 'D', 1.0f}, {InputSource::Key, 'A', -1.0f},
                                         {InputSource::Key, 39, 1.0f}, {InputSource::MouseAxis, 0, 0.5f}};
    input.SetKey('D', true);
    input.SetKey(39, true); // D and Right together still give 1
    EXPECT_FLOAT_EQ(EvaluateAction(InputActionKind::Axis, move, input).value, 1.0f);
    input.AddMouseDelta({2.0f, 0.0f});
    EXPECT_FLOAT_EQ(EvaluateAction(InputActionKind::Axis, move, input).value, 2.0f); // + mouse 0.5 * 2
    input.SetKey('A', true);
    input.SetKey(39, false);
    input.EndFrame();
    EXPECT_FLOAT_EQ(EvaluateAction(InputActionKind::Axis, move, input).value, 0.0f);

    const std::vector<InputBinding> fire{{InputSource::Key, 32, 1.0f}, {InputSource::MouseButton, 0, 1.0f}};
    input.SetMouseButton(InputMouseButton::Left, true);
    InputActionValue v = EvaluateAction(InputActionKind::Button, fire, input);
    EXPECT_TRUE(v.down && v.pressed);
    EXPECT_FLOAT_EQ(v.value, 1.0f);
    input.EndFrame();
    input.SetMouseButton(InputMouseButton::Left, false);
    v = EvaluateAction(InputActionKind::Button, fire, input);
    EXPECT_FALSE(v.down);
    EXPECT_TRUE(v.released);
}

TEST(InputActions, NamesRoundTrip) {
    EXPECT_EQ(InputName(InputSource::Key, 'A'), "A");
    EXPECT_EQ(InputName(InputSource::Key, 32), "Space");
    EXPECT_EQ(InputName(InputSource::Key, 116), "F5");
    EXPECT_EQ(InputName(InputSource::MouseButton, 0), "Mouse Left");
    EXPECT_EQ(InputName(InputSource::MouseAxis, 2), "Wheel");
    for (u32 key = 0; key < kInputKeys; ++key) {
        const std::optional<InputBinding> parsed = ParseInputName(InputName(InputSource::Key, key));
        ASSERT_TRUE(parsed.has_value()) << key;
        EXPECT_EQ(parsed->code, key);
    }
    EXPECT_EQ(ParseInputName("Mouse X")->source, InputSource::MouseAxis);
    EXPECT_FALSE(ParseInputName("Banana").has_value());
}

TEST(InputActions, InputMapRoundTripsAndToleratesBadEntries) {
    InputMap map;
    map.actions["Jump"] = InputAction{InputActionKind::Button, "Jump up", {{InputSource::Key, 'J', 1.0f}, {InputSource::MouseButton, 1, 1.0f}}};
    map.actions["Look X"] = InputAction{InputActionKind::Axis, "", {{InputSource::MouseAxis, 0, 0.02f}}};
    map.actions["Wave"] = InputAction{}; // no binding at all
    const std::string text = WriteJson(SaveInputMap(map));
    JsonValue json;
    std::string error;
    ASSERT_TRUE(ParseJson(text, json, error)) << error;
    InputMap loaded;
    ASSERT_TRUE(LoadInputMap(json, loaded, error)) << error;
    EXPECT_EQ(loaded, map);
    ASSERT_NE(loaded.Find("Look X"), nullptr);
    EXPECT_EQ(loaded.Find("Look X")->kind, InputActionKind::Axis);
    EXPECT_EQ(loaded.Find("Missing"), nullptr);

    // Unknown inputs and kinds are skipped with a warning; a wrong format fails.
    ASSERT_TRUE(ParseJson(R"({"format":"verteron.input","version":1,"actions":{"Jump":{"kind":"stick",
                          "bindings":[{"input":"Banana"},{"input":"K"}]}, "Bad": 3}})",
                          json, error));
    std::vector<std::string> warnings;
    ASSERT_TRUE(LoadInputMap(json, loaded, error, &warnings)) << error;
    ASSERT_NE(loaded.Find("Jump"), nullptr);
    EXPECT_EQ(loaded.Find("Jump")->bindings.size(), 1u);
    EXPECT_EQ(loaded.Find("Jump")->kind, InputActionKind::Button);
    EXPECT_EQ(loaded.Find("Bad"), nullptr);
    EXPECT_EQ(warnings.size(), 3u);
    ASSERT_TRUE(ParseJson(R"({"format":"verteron.scene"})", json, error));
    EXPECT_FALSE(LoadInputMap(json, loaded, error));
}

} // namespace
} // namespace vt

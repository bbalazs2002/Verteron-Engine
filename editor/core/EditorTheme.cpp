#include "core/EditorTheme.h"

#include "core/IconsVerteron.h"
#include "core/VerteronWordmark.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <string>

#include <imgui_internal.h>

#include "asset/FileReader.h"
#include "core/Log.h"

namespace vt::editor {

namespace {
EditorFonts g_fonts;
f32 g_scale = 1.0f;

// `merge`: adds the glyphs to the font loaded just before (the icon font into each UI font).
ImFont* LoadFont(ImFontAtlas& atlas, const std::string& path, f32 size, bool merge = false) {
    NativeFileReader files;
    const std::optional<std::string> bytes = files.ReadText(path);
    if (!bytes || bytes->empty()) {
        VT_LOG_WARN("editor: font {} not found, using the built-in font", path);
        return nullptr;
    }
    // The atlas takes ownership of an ImGui allocation (freed with the atlas).
    void* data = IM_ALLOC(bytes->size());
    std::memcpy(data, bytes->data(), bytes->size());
    ImFontConfig config;
    config.FontDataOwnedByAtlas = true;
    config.OversampleH = 2;
    config.OversampleV = 1;
    if (merge) {
        // Icons sit on the text's centre line and keep a fixed advance, so labels with icons line up.
        config.MergeMode = true;
        config.GlyphOffset = ImVec2(0.0f, size * 0.12f);
        config.GlyphMinAdvanceX = size * 1.15f;
    }
    std::strncpy(config.Name, path.substr(path.find_last_of('/') + 1).c_str(), sizeof(config.Name) - 1);
    return atlas.AddFontFromMemoryTTF(data, static_cast<int>(bytes->size()), size, &config);
}
} // namespace

namespace Palette {
ImVec4 ToVec4(ImU32 color) {
    return ImGui::ColorConvertU32ToFloat4(color);
}
} // namespace Palette

void EditorTheme::Apply(f32 dpiScale) {
    using namespace Palette;
    g_scale = dpiScale;
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle();
    ImVec4* c = style.Colors;
    auto set = [&](ImGuiCol index, ImU32 color) { c[index] = ToVec4(color); };
    auto withAlpha = [](ImU32 color, f32 alpha) {
        ImVec4 v = ToVec4(color);
        v.w = alpha;
        return v;
    };

    set(ImGuiCol_Text, Text);
    set(ImGuiCol_TextDisabled, TextDim);
    set(ImGuiCol_WindowBg, Surface);
    set(ImGuiCol_ChildBg, Surface);
    set(ImGuiCol_PopupBg, Elevated);
    set(ImGuiCol_Border, Border);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    set(ImGuiCol_FrameBg, Bg);
    set(ImGuiCol_FrameBgHovered, Elevated);
    set(ImGuiCol_FrameBgActive, Bg);
    set(ImGuiCol_TitleBg, Bg);
    set(ImGuiCol_TitleBgActive, Bg);
    set(ImGuiCol_TitleBgCollapsed, Bg);
    set(ImGuiCol_MenuBarBg, Surface);
    set(ImGuiCol_ScrollbarBg, Bg);
    set(ImGuiCol_ScrollbarGrab, Border);
    set(ImGuiCol_ScrollbarGrabHovered, TextDim);
    set(ImGuiCol_ScrollbarGrabActive, Beam);
    set(ImGuiCol_CheckMark, Beam);
    set(ImGuiCol_SliderGrab, Beam);
    set(ImGuiCol_SliderGrabActive, BeamHover);
    set(ImGuiCol_Button, Elevated);
    set(ImGuiCol_ButtonHovered, Elevated);
    set(ImGuiCol_ButtonActive, BeamSoft);
    set(ImGuiCol_Header, BeamSoft);
    set(ImGuiCol_HeaderHovered, Elevated);
    set(ImGuiCol_HeaderActive, BeamSoft);
    set(ImGuiCol_Separator, Border);
    set(ImGuiCol_SeparatorHovered, Beam);
    set(ImGuiCol_SeparatorActive, Beam);
    set(ImGuiCol_ResizeGrip, Beam);
    set(ImGuiCol_ResizeGripHovered, Beam);
    set(ImGuiCol_ResizeGripActive, Beam);
    set(ImGuiCol_InputTextCursor, BeamHover);
    set(ImGuiCol_Tab, Bg);
    set(ImGuiCol_TabDimmed, Bg);
    set(ImGuiCol_TabHovered, Elevated);
    set(ImGuiCol_TabSelected, Surface);
    set(ImGuiCol_TabDimmedSelected, Surface);
    set(ImGuiCol_TabSelectedOverline, Beam);
    set(ImGuiCol_TabDimmedSelectedOverline, Border);
    c[ImGuiCol_DockingPreview] = withAlpha(Beam, 0.4f);
    set(ImGuiCol_DockingEmptyBg, Bg);
    set(ImGuiCol_PlotLines, Particle);
    set(ImGuiCol_PlotLinesHovered, ParticleHover);
    set(ImGuiCol_PlotHistogram, Beam);
    set(ImGuiCol_PlotHistogramHovered, BeamHover);
    set(ImGuiCol_TableHeaderBg, Elevated);
    set(ImGuiCol_TableBorderStrong, BorderBeam);
    set(ImGuiCol_TableBorderLight, Border);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = withAlpha(Elevated, 0.35f);
    set(ImGuiCol_TextLink, AccentSky);
    c[ImGuiCol_TextSelectedBg] = withAlpha(Particle, 0.35f);
    set(ImGuiCol_TreeLines, Border);
    set(ImGuiCol_DragDropTarget, Beam);
    c[ImGuiCol_DragDropTargetBg] = withAlpha(Beam, 0.12f);
    set(ImGuiCol_NavCursor, ParticleHover);
    c[ImGuiCol_NavWindowingHighlight] = withAlpha(Text, 0.7f);
    c[ImGuiCol_NavWindowingDimBg] = withAlpha(Bg, 0.6f);
    c[ImGuiCol_ModalWindowDimBg] = withAlpha(Bg, 0.7f);

    style.WindowRounding = 0.0f;
    style.ChildRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 6.0f;
    style.TabRounding = 5.0f;
    style.GrabRounding = 4.0f;
    style.ScrollbarRounding = 6.0f;
    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.TabBarOverlineSize = 2.0f;
    style.TabBorderSize = 0.0f;
    style.ItemSpacing = ImVec2(6.0f, 6.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    style.FramePadding = ImVec2(6.0f, 4.0f);
    style.WindowPadding = ImVec2(8.0f, 8.0f);
    style.CellPadding = ImVec2(6.0f, 3.0f);
    style.IndentSpacing = 14.0f;
    style.ScrollbarSize = 11.0f;
    style.GrabMinSize = 9.0f;
    style.DockingSeparatorSize = 4.0f;
    style.WindowMenuButtonPosition = ImGuiDir_None;
    style.TreeLinesFlags = ImGuiTreeNodeFlags_DrawLinesToNodes;
    style.TreeLinesSize = 1.0f;
    style.ScaleAllSizes(dpiScale);
    style.FontSizeBase = FontSize::Ui;
    style.FontScaleDpi = dpiScale;
}

EditorFonts EditorTheme::LoadFonts(const std::string& directory, f32 dpiScale) {
    (void)dpiScale; // fonts are rasterized on demand at the scaled size (ImGui dynamic fonts)
    ImFontAtlas& atlas = *ImGui::GetIO().Fonts;
    // Each UI font gets the icons (IconsVerteron.h) merged in.
    const std::string icons = directory + "/" + ICON_VT_FONT_FILE;
    g_fonts.ui = LoadFont(atlas, directory + "/Inter-Regular.ttf", FontSize::Ui);
    if (g_fonts.ui != nullptr) {
        LoadFont(atlas, icons, FontSize::Ui, true);
    }
    g_fonts.uiBold = LoadFont(atlas, directory + "/Inter-SemiBold.ttf", FontSize::Ui);
    if (g_fonts.uiBold != nullptr) {
        LoadFont(atlas, icons, FontSize::Ui, true);
    }
    g_fonts.mono = LoadFont(atlas, directory + "/JetBrainsMono-Regular.ttf", FontSize::Mono);
    if (g_fonts.mono != nullptr) {
        LoadFont(atlas, icons, FontSize::Mono, true);
    }
    if (g_fonts.ui == nullptr) {
        g_fonts.ui = atlas.AddFontDefault();
    }
    if (g_fonts.uiBold == nullptr) {
        g_fonts.uiBold = g_fonts.ui;
    }
    if (g_fonts.mono == nullptr) {
        g_fonts.mono = g_fonts.ui;
    }
    ImGui::GetIO().FontDefault = g_fonts.ui;
    return g_fonts;
}

const EditorFonts& EditorTheme::Fonts() {
    return g_fonts;
}

f32 EditorTheme::Scale() {
    return g_scale;
}

void EditorTheme::SectionTitle(const char* text) {
    char upper[96];
    usize i = 0;
    for (; text[i] != '\0' && i + 1 < sizeof(upper); ++i) {
        upper[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])));
    }
    upper[i] = '\0';
    ImGui::PushFont(g_fonts.uiBold, FontSize::Micro);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::BeamHover);
    ImGui::TextUnformatted(upper);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void EditorTheme::Notice(const char* tag, const char* text) {
    const f32 s = g_scale;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::BeamSoft);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::BorderBeam);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * s, 5.0f * s));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 4.0f * s);
    const ImGuiChildFlags flags = ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding;
    if (ImGui::BeginChild(ImGui::GetID(text), ImVec2(0.0f, 0.0f), flags, ImGuiWindowFlags_NoScrollbar)) {
        ImGui::PushFont(g_fonts.mono, FontSize::Micro);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::Beam);
        ImGui::TextUnformatted(tag);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::SameLine(0.0f, 8.0f * s);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::TextMuted);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void EditorTheme::TypeTag(const char* text, bool gpu, f32 rightInset) {
    ImGui::PushFont(g_fonts.mono, FontSize::Micro);
    const f32 width = ImGui::CalcTextSize(text).x;
    ImGui::SameLine();
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const f32 right = cursor.x + ImGui::GetContentRegionAvail().x - rightInset;
    ImGui::SetCursorScreenPos(ImVec2(std::max(cursor.x, right - width - 4.0f * g_scale), cursor.y));
    ImGui::PushStyleColor(ImGuiCol_Text, gpu ? Palette::ParticleHover : Palette::Beam);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

bool EditorTheme::PrimaryButton(const char* label, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, Palette::Beam);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::BeamHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, Palette::BeamHover);
    ImGui::PushStyleColor(ImGuiCol_Text, Palette::Bg);
    ImGui::PushStyleColor(ImGuiCol_Border, Palette::Beam);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f * g_scale);
    ImGui::PushFont(g_fonts.uiBold, 0.0f);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    return pressed;
}

bool EditorTheme::ToolButton(const char* label, bool active, ImVec2 size) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, Palette::BeamSoft);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Palette::BeamSoft);
        ImGui::PushStyleColor(ImGuiCol_Border, Palette::Beam);
        ImGui::PushStyleColor(ImGuiCol_Text, Palette::BeamHover);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f * g_scale);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    if (active) {
        ImGui::PopStyleColor(4);
    }
    return pressed;
}

f32 EditorTheme::WordmarkWidth(f32 height) {
    return wordmark::kWidth * height;
}

void EditorTheme::DrawWordmark(ImDrawList* draw, ImVec2 origin, f32 height, ImU32 color) {
    ImVec2 points[64];
    for (const wordmark::Shape& shape : wordmark::kShapes) {
        const int count = std::min<int>(shape.count, IM_ARRAYSIZE(points));
        for (int i = 0; i < count; ++i) {
            const f32* p = wordmark::kPoints[shape.first + i];
            points[i] = ImVec2(origin.x + p[0] * height, origin.y + p[1] * height);
        }
        if (shape.fill) {
            // Own triangulation (ImGui's concave fill gives up on the N's long curved edge), without
            // anti-aliasing inside, then a thin anti-aliased outline for smooth edges.
            const int indices = shape.triangleCount * 3;
            draw->PrimReserve(indices, count);
            const ImVec2 uv = draw->_Data->TexUvWhitePixel;
            const auto base = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
            for (int i = 0; i < count; ++i) {
                draw->PrimWriteVtx(points[i], uv, color);
            }
            for (int t = 0; t < shape.triangleCount; ++t) {
                for (const u8 index : wordmark::kTriangles[shape.triangles + t]) {
                    draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + index));
                }
            }
            draw->AddPolyline(points, count, color, 1.0f, ImDrawFlags_Closed);
        } else {
            draw->AddPolyline(points, count, color, wordmark::kStroke * height,
                              ImDrawFlags_JoinMiter | (shape.closed ? ImDrawFlags_Closed : ImDrawFlags_None)); // the logo: miter, butt
        }
    }
}

void EditorTheme::DrawIcon(ImDrawList* draw, const ImRect& rect, const char* icon, ImU32 color) {
    // Centred by the glyph's own box, not by its advance and the line height: an icon is wider than a
    // square button's inner area, and text centring would push it to the right and down.
    ImFont* font = ImGui::GetFont();
    const f32 size = ImGui::GetFontSize();
    unsigned int codepoint = 0;
    ImTextCharFromUtf8(&codepoint, icon, nullptr);
    const ImFontGlyph* glyph = font->GetFontBaked(size)->FindGlyph(static_cast<ImWchar>(codepoint));
    if (glyph == nullptr) {
        return;
    }
    const ImVec2 centre = rect.GetCenter();
    const ImVec2 pos(IM_ROUND(centre.x - (glyph->X0 + glyph->X1) * 0.5f), IM_ROUND(centre.y - (glyph->Y0 + glyph->Y1) * 0.5f));
    const char* end = icon;
    while (*end != '\0' && !(end[0] == '#' && end[1] == '#')) {
        ++end;
    }
    draw->AddText(font, size, pos, color, icon, end);
}

bool EditorTheme::IconButton(const char* label, const char* tooltip, bool active, bool primary) {
    // Square (Play a little wider); the frame is a button without text, the icon is drawn centred on it.
    const f32 side = ImGui::GetFrameHeight();
    const std::string id = std::string("##") + label;
    const bool pressed = primary ? PrimaryButton(id.c_str(), ImVec2(side * 1.25f, side)) : ToolButton(id.c_str(), active, ImVec2(side, side));
    const ImRect rect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    const ImU32 color = primary ? Palette::Bg : active ? Palette::BeamHover : ImGui::GetColorU32(ImGuiCol_Text);
    if (primary) {
        ImGui::PushFont(g_fonts.uiBold, 0.0f);
    }
    DrawIcon(ImGui::GetWindowDrawList(), rect, label, ImGui::GetColorU32(color)); // GetColorU32: disabled alpha
    if (primary) {
        ImGui::PopFont();
    }
    if (tooltip != nullptr && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("%s", tooltip);
    }
    return pressed;
}

} // namespace vt::editor

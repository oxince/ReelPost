#include "ui.h"
#include "emoji.h"
#include "host.h"
#include "imgui_internal.h"
#include <climits>
#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>

namespace ui {

Fonts F;
float Scale = 1.0f;

static bool g_animating = false;

static ImVec4 V4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

static ImU32 Mix(ImU32 a, ImU32 b, float t) {
    const ImVec4 x = V4(a), y = V4(b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t, x.w + (y.w - x.w) * t));
}

void ApplyTheme(float scale) {
    Scale = scale;
    ImGuiStyle style; // frisch, damit ScaleAllSizes nicht doppelt wirkt
    style.WindowPadding = ImVec2(0, 0);
    style.WindowBorderSize = 0;
    style.WindowRounding = 0;
    style.ChildRounding = 12;
    style.ChildBorderSize = 1;
    style.PopupRounding = 8;
    style.PopupBorderSize = 1;
    style.FramePadding = ImVec2(12, 10);
    style.FrameRounding = 6;
    style.FrameBorderSize = 1;
    style.ItemSpacing = ImVec2(8, 8);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.ScrollbarSize = 8;
    style.ScrollbarRounding = 4;
    style.GrabRounding = 4;
    style.DisabledAlpha = 0.45f;

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = V4(col::Text);
    c[ImGuiCol_TextDisabled] = V4(col::Text3);
    c[ImGuiCol_WindowBg] = V4(col::Bg);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = ImVec4(0.065f, 0.065f, 0.065f, 1.0f);
    c[ImGuiCol_Border] = V4(col::LineHi);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = V4(WhiteA(0.03f));
    c[ImGuiCol_FrameBgHovered] = V4(WhiteA(0.045f));
    c[ImGuiCol_FrameBgActive] = V4(WhiteA(0.045f));
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = V4(WhiteA(0.14f));
    c[ImGuiCol_ScrollbarGrabHovered] = V4(WhiteA(0.24f));
    c[ImGuiCol_ScrollbarGrabActive] = V4(WhiteA(0.24f));
    c[ImGuiCol_TextSelectedBg] = V4(WhiteA(0.22f));
    c[ImGuiCol_InputTextCursor] = V4(col::Text);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0); // das Abdunkeln zeichnet die App selbst (Milchglas)
    c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_Separator] = V4(col::Line);

    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
    style.FontSizeBase = 14.0f;
    ImGui::GetStyle() = style;
}

// ---------------------------------------------------------------- Animation

void Animate() { g_animating = true; }

bool TakeAnimating() {
    const bool a = g_animating;
    g_animating = false;
    return a;
}

float Smooth(ImGuiID id, float target, float speed) {
    float* v = ImGui::GetStateStorage()->GetFloatRef(id, target);
    const float d = target - *v;
    const float eps = fabsf(target) <= 1.0f && fabsf(*v) <= 1.0f ? 0.004f : 0.4f; // Anteile oder Pixel
    if (fabsf(d) < eps) {
        *v = target;
    } else {
        const float dt = ImMin(ImGui::GetIO().DeltaTime, 1.0f / 30.0f);
        *v += d * (1.0f - expf(-speed * dt));
        Animate();
    }
    return *v;
}

// ---------------------------------------------------------------- Text

// Alle Textfunktionen zeichnen Emojis als Bilder: emoji::Display bringt den Text dafür in die innere Schreibweise.
ImVec2 Measure(ImFont* f, float size, const char* text) {
    return f->CalcTextSizeA(size * Scale, FLT_MAX, 0.0f, emoji::Display(text));
}

void Text(ImFont* f, float size, ImU32 color, const char* text) {
    ImGui::PushFont(f, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextUnformatted(emoji::Display(text));
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void TextWrapped(ImFont* f, float size, ImU32 color, const char* text) {
    ImGui::PushFont(f, size);
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(emoji::Display(text));
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void TextAt(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 color, const char* text) {
    dl->AddText(f, size * Scale, ImVec2((float)(int)pos.x, (float)(int)pos.y), color, emoji::Display(text));
}

void TextAtEllipsis(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 color, const char* text, float maxWidth) {
    if (Measure(f, size, text).x <= maxWidth) {
        TextAt(dl, f, size, pos, color, text);
        return;
    }
    const float dots = Measure(f, size, "\xe2\x80\xa6").x;
    std::string s(emoji::Display(text)); // innen ist jedes Emoji ein Zeichen – so wird keines zerschnitten
    while (!s.empty()) {
        // ein UTF-8-Zeichen abschneiden
        size_t cut = s.size() - 1;
        while (cut > 0 && ((unsigned char)s[cut] & 0xC0) == 0x80) cut--;
        s.resize(cut);
        if (Measure(f, size, s.c_str()).x + dots <= maxWidth) break;
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    s += "\xe2\x80\xa6";
    TextAt(dl, f, size, pos, color, s.c_str());
}

void Label(const char* text, ImU32 color) { Text(F.label, LabelSize, color, text); }

void LabelAt(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 color) { TextAt(dl, F.label, LabelSize, pos, color, text); }

void Gap(float h) { ImGui::Dummy(ImVec2(0, S(h))); }

// ---------------------------------------------------------------- Flächen

void Hairline(ImDrawList* dl, float x0, float x1, float y, ImU32 color) {
    const float py = (float)(int)y;
    dl->AddRectFilled(ImVec2(x0, py), ImVec2(x1, py + 1.0f), color);
}

// Multipliziert die Deckkraft der Vertices [v0, v1) mit einem senkrechten Verlauf.
static void ShadeAlphaY(ImDrawList* dl, int v0, int v1, float y0, float y1, float a0, float a1) {
    const float span = y1 - y0;
    for (int i = v0; i < v1; i++) {
        ImDrawVert& v = dl->VtxBuffer.Data[i];
        float t = span > 0 ? (v.pos.y - y0) / span : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        const float a = (a0 + (a1 - a0) * t) * (float)((v.col >> 24) & 0xFF);
        v.col = (v.col & 0x00FFFFFF) | ((ImU32)(a + 0.5f) << 24);
    }
}

void Glass(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float fill, float edge) {
    if (fill > 0) {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(a, b, IM_COL32_WHITE, rounding);
        ShadeAlphaY(dl, v0, dl->VtxBuffer.Size, a.y, b.y, 0.070f * fill, 0.026f * fill);
    }
    if (edge > 0) {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRect(a, b, IM_COL32_WHITE, rounding, 0, 1.0f);
        ShadeAlphaY(dl, v0, dl->VtxBuffer.Size, a.y, b.y, ImMin(0.24f * edge, 1.0f), ImMin(0.075f * edge, 1.0f));
    }
}

void Scrim(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float alphaTop, float alphaBottom) {
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 255), rounding, ImDrawFlags_RoundCornersBottom);
    ShadeAlphaY(dl, v0, dl->VtxBuffer.Size, a.y, b.y, alphaTop, alphaBottom);
}

void Frost(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float dim) {
    void* tex = host::CaptureBlur(dl);
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (tex && ds.x > 0 && ds.y > 0)
        dl->AddImageRounded(ImTextureRef((ImTextureID)(intptr_t)tex), a, b, ImVec2(a.x / ds.x, a.y / ds.y), ImVec2(b.x / ds.x, b.y / ds.y), IM_COL32_WHITE, rounding);
    dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, (int)(dim * 255.0f)), rounding);
}

// ---------------------------------------------------------------- Linien-Icons

void Icon(ImDrawList* dl, ImVec2 c, float size, ImU32 color, Ico icon, float thickness) {
    const float h = size * Scale * 0.5f;
    const float th = thickness * Scale;
    auto P = [&](float x, float y) { return ImVec2(c.x + x * h, c.y + y * h); };
    auto Poly = [&](std::initializer_list<ImVec2> pts, bool closed = false) {
        dl->AddPolyline(pts.begin(), (int)pts.size(), color, closed ? ImDrawFlags_Closed : 0, th);
    };
    // Für waagrechte/senkrechte 1-px-Linien auf Pixelmitte legen
    const ImVec2 s((float)(int)c.x + 0.5f, (float)(int)c.y + 0.5f);
    const float hi = (float)(int)(h + 0.5f);
    const float px = ImMax(1.0f, (float)(int)(Scale + 0.5f));
    switch (icon) {
    case Ico::None: break;
    case Ico::Plus:
        dl->AddLine(ImVec2(s.x - hi, s.y), ImVec2(s.x + hi, s.y), color, th);
        dl->AddLine(ImVec2(s.x, s.y - hi), ImVec2(s.x, s.y + hi), color, th);
        break;
    case Ico::Check: Poly({P(-0.80f, 0.05f), P(-0.25f, 0.60f), P(0.80f, -0.55f)}); break;
    case Ico::Close:
        dl->AddLine(P(-0.72f, -0.72f), P(0.72f, 0.72f), color, th);
        dl->AddLine(P(-0.72f, 0.72f), P(0.72f, -0.72f), color, th);
        break;
    case Ico::ArrowRight:
        dl->AddLine(P(-0.85f, 0), P(0.80f, 0), color, th);
        Poly({P(0.15f, -0.65f), P(0.82f, 0), P(0.15f, 0.65f)});
        break;
    case Ico::ArrowUpRight:
        dl->AddLine(P(-0.65f, 0.65f), P(0.62f, -0.62f), color, th);
        Poly({P(-0.30f, -0.65f), P(0.65f, -0.65f), P(0.65f, 0.30f)});
        break;
    case Ico::Upload:
        dl->AddLine(P(0, 0.30f), P(0, -0.85f), color, th);
        Poly({P(-0.48f, -0.38f), P(0, -0.87f), P(0.48f, -0.38f)});
        Poly({P(-0.90f, 0.30f), P(-0.90f, 0.88f), P(0.90f, 0.88f), P(0.90f, 0.30f)});
        break;
    case Ico::Image:
        dl->AddRect(P(-0.92f, -0.76f), P(0.92f, 0.76f), color, h * 0.22f, 0, th);
        Poly({P(-0.88f, 0.48f), P(-0.28f, -0.08f), P(0.18f, 0.36f), P(0.44f, 0.12f), P(0.88f, 0.52f)});
        dl->AddCircle(P(0.38f, -0.32f), h * 0.15f, color, 12, th);
        break;
    case Ico::ChevronDown: Poly({P(-0.62f, -0.30f), P(0, 0.34f), P(0.62f, -0.30f)}); break;
    case Ico::ChevronRight: Poly({P(-0.30f, -0.62f), P(0.34f, 0), P(-0.30f, 0.62f)}); break;
    case Ico::ChevronLeft: Poly({P(0.30f, -0.62f), P(-0.34f, 0), P(0.30f, 0.62f)}); break;
    case Ico::Sparkle: // vierzackiger Stern mit kleinem Begleiter – steht für KI
        Poly({P(-0.18f, -0.95f), P(0.02f, -0.22f), P(0.72f, 0.00f), P(0.02f, 0.22f), P(-0.18f, 0.95f), P(-0.38f, 0.22f), P(-1.00f, 0.00f), P(-0.38f, -0.22f)}, true);
        Poly({P(0.70f, -0.98f), P(0.78f, -0.72f), P(1.02f, -0.64f), P(0.78f, -0.56f), P(0.70f, -0.30f), P(0.62f, -0.56f), P(0.38f, -0.64f), P(0.62f, -0.72f)}, true);
        break;
    case Ico::Minimize: dl->AddLine(ImVec2(s.x - hi, s.y), ImVec2(s.x + hi, s.y), color, px); break;
    case Ico::Maximize: dl->AddRect(ImVec2(s.x - hi, s.y - hi), ImVec2(s.x + hi, s.y + hi), color, 0, 0, px); break;
    case Ico::Restore: {
        const float o = (float)(int)(hi * 0.4f + 0.5f);
        dl->AddRect(ImVec2(s.x - hi, s.y - hi + o), ImVec2(s.x + hi - o, s.y + hi), color, 0, 0, px);
        const ImVec2 pts[4] = {ImVec2(s.x - hi + o, s.y - hi + o), ImVec2(s.x - hi + o, s.y - hi), ImVec2(s.x + hi, s.y - hi), ImVec2(s.x + hi, s.y + hi - o)};
        dl->AddPolyline(pts, 4, color, 0, px);
        dl->AddLine(ImVec2(s.x + hi, s.y + hi - o), ImVec2(s.x + hi - o, s.y + hi - o), color, px);
        break;
    }
    case Ico::Bag: // Einkaufstasche
        dl->AddRect(P(-0.78f, -0.38f), P(0.78f, 0.90f), color, h * 0.22f, 0, th);
        dl->PathArcTo(P(0, -0.38f), h * 0.40f, 3.14159265f, 6.2831853f, 14);
        dl->PathStroke(color, 0, th);
        break;
    case Ico::Search:
        dl->AddCircle(P(-0.14f, -0.14f), h * 0.62f, color, 24, th);
        dl->AddLine(P(0.32f, 0.32f), P(0.88f, 0.88f), color, th);
        break;
    case Ico::Refresh:
        dl->PathArcTo(P(0, 0), h * 0.78f, -0.35f, 4.45f, 22);
        dl->PathStroke(color, 0, th);
        Poly({P(0.30f, -0.78f), P(0.78f, -0.30f), P(0.92f, -0.92f)});
        break;
    case Ico::Smile:
        dl->AddCircle(P(0, 0), h * 0.92f, color, 32, th);
        dl->AddCircleFilled(P(-0.32f, -0.22f), th * 0.75f, color, 10);
        dl->AddCircleFilled(P(0.32f, -0.22f), th * 0.75f, color, 10);
        dl->PathArcTo(P(0, 0.02f), h * 0.50f, 0.42f, 2.72f, 14);
        dl->PathStroke(color, 0, th);
        break;
    case Ico::Play: {
        const ImVec2 pts[3] = {P(-0.52f, -0.86f), P(0.88f, 0), P(-0.52f, 0.86f)};
        dl->AddConvexPolyFilled(pts, 3, color);
        break;
    }
    case Ico::Pause:
        dl->AddRectFilled(P(-0.68f, -0.82f), P(-0.20f, 0.82f), color, th * 0.4f);
        dl->AddRectFilled(P(0.20f, -0.82f), P(0.68f, 0.82f), color, th * 0.4f);
        break;
    case Ico::Volume:
    case Ico::Mute: {
        // Lautsprecher: Körper links, Trichter nach rechts
        const ImVec2 pts[6] = {P(-0.95f, -0.30f), P(-0.55f, -0.30f), P(-0.05f, -0.78f), P(-0.05f, 0.78f), P(-0.55f, 0.30f), P(-0.95f, 0.30f)};
        dl->AddConvexPolyFilled(pts, 6, color);
        if (icon == Ico::Volume) {
            dl->PathArcTo(P(0.05f, 0), h * 0.42f, -0.80f, 0.80f, 10);
            dl->PathStroke(color, 0, th);
            dl->PathArcTo(P(0.05f, 0), h * 0.86f, -0.78f, 0.78f, 14);
            dl->PathStroke(color, 0, th);
        } else {
            dl->AddLine(P(0.30f, -0.36f), P(0.95f, 0.36f), color, th);
            dl->AddLine(P(0.30f, 0.36f), P(0.95f, -0.36f), color, th);
        }
        break;
    }
    case Ico::Replay:
        dl->PathArcTo(P(0, 0.04f), h * 0.80f, -1.15f, 3.95f, 22);
        dl->PathStroke(color, 0, th);
        Poly({P(-0.05f, -1.02f), P(0.42f, -0.72f), P(-0.02f, -0.34f)});
        break;
    case Ico::Clock: // Uhr: Kreis mit zwei Zeigern
        dl->AddCircle(P(0, 0), h * 0.90f, color, 32, th);
        Poly({P(0, -0.52f), P(0, 0), P(0.40f, 0.26f)});
        break;
    case Ico::Alert:
        Poly({P(0, -0.82f), P(0.92f, 0.76f), P(-0.92f, 0.76f)}, true);
        dl->AddLine(P(0, -0.26f), P(0, 0.24f), color, th);
        dl->AddCircleFilled(P(0, 0.50f), th * 0.6f, color, 8);
        break;
    }
}

// ---------------------------------------------------------------- Buttons

static const float kBtnFont = 13.5f;

float ButtonWidth(const char* label, Ico icon) {
    float w = Measure(F.medium, kBtnFont, label).x + S(14) * 2;
    if (icon != Ico::None) w += S(13) + (label[0] ? S(8) : 0);
    return w;
}

bool Button(const char* id, const char* label, Btn kind, Ico icon, float width, bool enabled) {
    const float h = S(36), r = S(6);
    const ImVec2 ts = Measure(F.medium, kBtnFont, label);
    const float iw = icon != Ico::None ? S(13) : 0;
    const float gap = (icon != Ico::None && label[0]) ? S(8) : 0;
    const float w = width > 0 ? width : ts.x + iw + gap + S(14) * 2;
    const ImVec2 p = ImGui::GetCursorScreenPos();

    ImGui::PushID(id);
    bool pressed = ImGui::InvisibleButton("##btn", ImVec2(w, h)) && enabled;
    const bool hov = enabled && ImGui::IsItemHovered();
    const bool act = enabled && ImGui::IsItemActive();
    const float t = Smooth(ImGui::GetID("##hov"), hov ? 1.0f : 0.0f, 22.0f);
    ImGui::PopID();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + w, p.y + h);
    ImU32 fg = col::Text;
    if (!enabled) {
        dl->AddRectFilled(p, q, WhiteA(0.04f), r);
        dl->AddRect(p, q, col::Line, r);
        fg = col::Text3;
    } else {
        switch (kind) {
        case Btn::Primary:
            dl->AddRectFilled(p, q, act ? IM_COL32(200, 200, 200, 255) : Mix(col::White, IM_COL32_WHITE, t), r);
            fg = IM_COL32(0, 0, 0, 255);
            break;
        case Btn::Secondary:
            Glass(dl, p, q, r, 0.7f + t * 0.9f, 0.85f + t * 0.5f);
            break;
        case Btn::Ghost:
            if (t > 0) dl->AddRectFilled(p, q, WhiteA(0.06f * t), r);
            fg = Mix(col::Text2, col::Text, t);
            break;
        case Btn::Danger:
            dl->AddRectFilled(p, q, Alpha(col::Red, 0.06f + 0.08f * t), r);
            dl->AddRect(p, q, Alpha(col::Red, 0.38f), r);
            fg = col::Red;
            break;
        }
    }
    float x = p.x + (w - (ts.x + iw + gap)) * 0.5f;
    if (icon != Ico::None) {
        Icon(dl, ImVec2(x + iw * 0.5f, p.y + h * 0.5f), 12, fg, icon);
        x += iw + gap;
    }
    TextAt(dl, F.medium, kBtnFont, ImVec2(x, p.y + (h - ts.y) * 0.5f), fg, label);
    return pressed;
}

ImVec2 LinkSize(const char* label, Ico icon) {
    const ImVec2 ts = Measure(F.medium, 13, label);
    return ImVec2(ts.x + (icon != Ico::None ? S(17) : 0), ts.y + S(8));
}

bool Link(const char* id, const char* label, ImU32 color, Ico icon) {
    const ImVec2 ts = Measure(F.medium, 13, label), sz = LinkSize(label, icon);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("##link", sz);
    const bool hov = ImGui::IsItemHovered();
    const float t = Smooth(ImGui::GetID("##hov"), hov ? 1.0f : 0.0f, 22.0f);
    ImGui::PopID();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 c = Mix(color, col::Text, t);
    TextAt(dl, F.medium, 13, ImVec2(p.x, p.y + S(4)), c, label);
    if (icon != Ico::None) {
        const bool diag = icon == Ico::ArrowUpRight;
        Icon(dl, ImVec2(p.x + ts.x + S(11) + t * S(2), p.y + sz.y * 0.5f + S(0.5f) - (diag ? t * S(1.5f) : 0)), 10, c, icon, 1.4f);
    }
    return clicked;
}

bool Toggle(const char* id, bool* value) {
    const float w = S(36), h = S(20);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    bool changed = false;
    if (ImGui::InvisibleButton(id, ImVec2(w, h))) {
        *value = !*value;
        changed = true;
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const float t = Smooth(ImGui::GetID(id), *value ? 1.0f : 0.0f, 20.0f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + w, p.y + h);
    dl->AddRectFilled(p, q, Mix(WhiteA(0.07f), col::White, t), h * 0.5f);
    if (t < 1) dl->AddRect(p, q, WhiteA(0.16f * (1 - t)), h * 0.5f);
    const float r = h * 0.5f - S(3);
    const float cx = p.x + h * 0.5f + (w - h) * t;
    dl->AddCircleFilled(ImVec2(cx, p.y + h * 0.5f), r, Mix(col::Text2, IM_COL32(0, 0, 0, 255), t), 24);
    return changed;
}

static const float kSegFont = 13.0f;

float SegmentedWidth(const char* const* labels, int count) {
    float total = S(3) * 2;
    for (int i = 0; i < count; i++) total += Measure(F.medium, kSegFont, labels[i]).x + S(13) * 2;
    return total;
}

bool Segmented(const char* id, const char* const* labels, int count, int* current, float width, float height) {
    const float h = height > 0 ? height : S(34), pad = S(3);
    const float natural = SegmentedWidth(labels, count);
    const float total = ImMax(width, natural);
    // Mehr Breite als nötig wird gleichmäßig auf die Segmente verteilt; das letzte nimmt den Rest.
    const float segPad = S(13) + (float)(int)((total - natural) / (float)(count * 2));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRect(p, ImVec2(p.x + total, p.y + h), col::Line, S(8));
    bool changed = false;
    ImGui::PushID(id);

    auto segWidth = [&](int i, float x) { return i == count - 1 ? total - pad - x : Measure(F.medium, kSegFont, labels[i]).x + segPad * 2; };

    // Position des aktiven Segments (gleitet)
    float ax = pad, aw = 0, x = pad;
    for (int i = 0; i < count; i++) {
        const float w = segWidth(i, x);
        if (i == *current) {
            ax = x;
            aw = w;
        }
        x += w;
    }
    const float sx = Smooth(ImGui::GetID("##x"), ax + 8.0f, 20.0f) - 8.0f; // +8: immer als Pixelwert behandeln
    const float sw = Smooth(ImGui::GetID("##w"), aw + 8.0f, 20.0f) - 8.0f;
    Glass(dl, ImVec2(p.x + sx, p.y + pad), ImVec2(p.x + sx + sw, p.y + h - pad), S(5.5f), 1.5f, 1.0f);

    x = pad;
    for (int i = 0; i < count; i++) {
        const ImVec2 ts = Measure(F.medium, kSegFont, labels[i]);
        const float w = segWidth(i, x);
        ImGui::SetCursorScreenPos(ImVec2(p.x + x, p.y + pad));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##seg", ImVec2(w, h - pad * 2)) && *current != i) {
            *current = i;
            changed = true;
        }
        const bool hov = ImGui::IsItemHovered();
        ImGui::PopID();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const bool on = *current == i;
        TextAt(dl, F.medium, kSegFont, ImVec2(p.x + x + (float)(int)((w - ts.x) * 0.5f), p.y + (h - ts.y) * 0.5f), on || hov ? col::Text : col::Text2, labels[i]);
        x += w;
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(total, h));
    return changed;
}

static void FocusRing(ImVec2 a, ImVec2 b, bool active, bool hovered) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = ImGui::GetStyle().FrameRounding;
    if (active) {
        const float o = S(3);
        dl->AddRect(ImVec2(a.x - o, a.y - o), ImVec2(b.x + o, b.y + o), WhiteA(0.09f), r + o, 0, S(2));
        dl->AddRect(a, b, WhiteA(0.55f), r);
    } else if (hovered) {
        dl->AddRect(a, b, WhiteA(0.26f), r);
    }
}

// Eingabefelder halten ihren Text in der inneren Emoji-Schreibweise (siehe emoji.h). Je Feld merkt sich die App,
// wo der Cursor zuletzt stand – dort fügt die Emoji-Auswahl ein.
struct FieldState {
    int cursor = -1;      // letzte Cursor-Position (Byte), -1 = ans Ende
    int setCursor = -1;   // nach dem Zurückholen des Fokus dorthin setzen
    int setUntil = 0;     // … aber nur bis zu diesem Bild (danach hat der Nutzer selbst geklickt)
    bool refocus = false; // Fokus beim nächsten Zeichnen zurückholen
};
static std::unordered_map<ImGuiID, FieldState> g_fields;

static int FieldCallback(ImGuiInputTextCallbackData* d) {
    // Ein getipptes Emoji, das aus einem einzigen Zeichen besteht, wird sofort zum inneren Zeichen
    if (d->EventFlag == ImGuiInputTextFlags_CallbackCharFilter)
        if (const unsigned in = emoji::SingleChar((unsigned)d->EventChar)) d->EventChar = (ImWchar)in;
    return 0;
}

static void FieldBefore(ImGuiID id) {
    FieldState& fs = g_fields[id];
    if (!fs.refocus) return;
    fs.refocus = false;
    fs.setUntil = ImGui::GetFrameCount() + 3;
    ImGui::SetKeyboardFocusHere();
}

// Nach dem Zeichnen: Text in die innere Schreibweise bringen und den Cursor merken.
static bool FieldAfter(ImGuiID id, char* buf, size_t size) {
    FieldState& fs = g_fields[id];
    ImGuiInputTextState* st = ImGui::GetInputTextState(id);
    if (ImGui::GetActiveID() != id || !st) return emoji::Normalize(buf, size, nullptr);
    if (fs.setCursor >= 0) {
        const int want = fs.setCursor;
        fs.setCursor = -1;
        if (ImGui::GetFrameCount() <= fs.setUntil) {
            st->WantReloadUserBuf = true; // lädt buf neu und setzt dabei den Cursor
            st->ReloadSelectionStart = st->ReloadSelectionEnd = want;
            fs.cursor = want;
            return false;
        }
    }
    int cur = st->GetCursorPos();
    bool changed = false;
    if (emoji::Normalize(buf, size, &cur)) {
        st->WantReloadUserBuf = true;
        st->ReloadSelectionStart = st->ReloadSelectionEnd = cur;
        changed = true;
    }
    fs.cursor = cur;
    return changed;
}

ImGuiID FieldId(const char* id) { return ImGui::GetID(id); }

bool InsertIntoField(ImGuiID field, char* buf, size_t size, const char* text) {
    FieldState& fs = g_fields[field];
    const size_t len = strlen(buf), add = strlen(text);
    if (len + add + 1 > size) return false;
    size_t c = fs.cursor < 0 || (size_t)fs.cursor > len ? len : (size_t)fs.cursor;
    while (c > 0 && c < len && ((unsigned char)buf[c] & 0xC0) == 0x80) c--;
    memmove(buf + c + add, buf + c, len - c + 1);
    memcpy(buf + c, text, add);
    int cur = (int)(c + add);
    emoji::Normalize(buf, size, &cur); // fügt z. B. Daumen und Hautton zusammen
    fs.cursor = fs.setCursor = cur;
    fs.setUntil = INT_MAX;
    if (ImGui::GetActiveID() == field)
        if (ImGuiInputTextState* st = ImGui::GetInputTextState(field)) {
            st->WantReloadUserBuf = true;
            st->ReloadSelectionStart = st->ReloadSelectionEnd = cur;
            fs.setCursor = -1;
        }
    return true;
}

void FocusField(ImGuiID field) { g_fields[field].refocus = true; }

bool InputLine(const char* id, const char* hint, char* buf, size_t size, float width) {
    ImGui::PushFont(F.regular, 14);
    ImGui::SetNextItemWidth(width);
    const ImGuiID fid = ImGui::GetID(id);
    FieldBefore(fid);
    bool changed = ImGui::InputTextWithHint(id, hint, buf, size, ImGuiInputTextFlags_CallbackCharFilter, FieldCallback);
    FocusRing(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::IsItemActive(), ImGui::IsItemHovered());
    changed |= FieldAfter(fid, buf, size);
    ImGui::PopFont();
    return changed;
}

bool InputArea(const char* id, const char* hint, char* buf, size_t size, ImVec2 dim, float bar) {
    ImGui::PushFont(F.regular, 14);
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + dim.x, p.y + dim.y);
    const ImGuiStyle& st = ImGui::GetStyle();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiID fid = ImGui::GetID(id);
    const bool own = bar > 0; // Rahmen selbst zeichnen: unten bleibt eine Leiste frei
    const bool over = own && ImGui::IsMouseHoveringRect(p, q);
    if (own) {
        dl->AddRectFilled(p, q, ImGui::GetColorU32(over ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), st.FrameRounding);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, 0);
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, 0);
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, 0);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    }
    FieldBefore(fid);
    bool changed = ImGui::InputTextMultiline(id, buf, size, ImVec2(dim.x, dim.y - bar), ImGuiInputTextFlags_WordWrap | ImGuiInputTextFlags_CallbackCharFilter, FieldCallback);
    const bool active = ImGui::IsItemActive();
    const bool hovered = ImGui::IsItemHovered();
    if (own) {
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        dl->AddRect(p, q, ImGui::GetColorU32(ImGuiCol_Border), st.FrameRounding);
        FocusRing(p, q, active, hovered || over);
    } else {
        FocusRing(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), active, hovered);
    }
    changed |= FieldAfter(fid, buf, size);
    if (!buf[0] && !active) TextAt(dl, F.regular, 14, ImVec2(p.x + st.FramePadding.x, p.y + st.FramePadding.y), col::Text3, hint);
    ImGui::PopFont();
    return changed;
}

// ---------------------------------------------------------------- Anzeigen

ImVec2 StatusSize(const char* text) {
    const ImVec2 ts = Measure(F.regular, 13, text);
    return ImVec2(ts.x + S(15), ts.y);
}

void StatusAt(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 color) {
    const ImVec2 ts = Measure(F.regular, 13, text);
    const ImVec2 c(pos.x + S(3.5f), pos.y + ts.y * 0.5f + S(0.5f));
    dl->AddCircleFilled(c, S(7), Alpha(color, 0.14f), 24);
    dl->AddCircleFilled(c, S(3.2f), color, 16);
    TextAt(dl, F.regular, 13, ImVec2(pos.x + S(15), pos.y), col::Text2, text);
}

ImVec2 TagSize(const char* text) {
    const ImVec2 ts = Measure(F.label, 10.0f, text);
    return ImVec2(ts.x + S(6) * 2, S(18));
}

void TagAt(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 color) {
    const ImVec2 sz = TagSize(text), ts = Measure(F.label, 10.0f, text);
    dl->AddRect(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), col::LineHi, S(4));
    TextAt(dl, F.label, 10.0f, ImVec2(pos.x + S(6), pos.y + (sz.y - ts.y) * 0.5f), color, text);
}

void Spinner(ImDrawList* dl, ImVec2 center, float radius, ImU32 color) {
    const float t = (float)ImGui::GetTime() * 5.0f;
    const float th = 1.5f * Scale;
    dl->AddCircle(center, radius, Alpha(color, 0.16f), 32, th);
    dl->PathArcTo(center, radius, t, t + 3.14159f * 0.8f, 20);
    dl->PathStroke(color, 0, th);
    Animate();
}

// ---------------------------------------------------------------- Logos

// assets\\icons\\brands.png (app\\tools\\build-icons.mjs): je Größe zwei Zeilen – farbig und Umriss –, sechs Logos nebeneinander,
// jedes Feld mit 1 px Rand. Gezeichnet wird in einer vorgerenderten Größe, damit die Logos scharf bleiben.
namespace {
struct BrandRow {
    int size, y;
};
const BrandRow kBrandRows[] = {{16, 0}, {18, 36}, {20, 76}, {22, 120}, {24, 168}, {26, 220}, {28, 276}, {30, 336}, {32, 400}, {36, 468}, {40, 544}, {48, 628}, {56, 728}, {64, 844}, {80, 976}, {96, 1140}};
Texture g_brands;
bool g_brandsTried = false;

const BrandRow& BrandRowFor(float px) {
    const BrandRow* best = &kBrandRows[0];
    for (const auto& r : kBrandRows)
        if (fabsf((float)r.size - px) < fabsf((float)best->size - px)) best = &r;
    return *best;
}
} // namespace

float BrandSize(float size) {
    const float px = size * Scale;
    const BrandRow& r = BrandRowFor(px);
    return fabsf((float)r.size - px) <= px * 0.12f ? (float)r.size : (float)(int)(px + 0.5f);
}

void BrandIcon(ImDrawList* dl, ImVec2 center, float size, int brand, bool colored, ImU32 mono) {
    if (!g_brandsTried) {
        g_brandsTried = true;
        host::LoadTexture(host::ExeDir() + L"\\assets\\icons\\brands.png", g_brands);
    }
    const float px = BrandSize(size);
    if (!g_brands.srv) { // Datei fehlt: schlichte Kachel, damit die Stelle nicht leer bleibt
        dl->AddRect(ImVec2(center.x - px * 0.5f, center.y - px * 0.5f), ImVec2(center.x + px * 0.5f, center.y + px * 0.5f), colored ? col::Text2 : mono, px * 0.24f);
        return;
    }
    // die nächstgrößere vorgerenderte Fassung nehmen (verkleinern bleibt scharf, vergrößern nicht)
    const BrandRow* row = &kBrandRows[IM_ARRAYSIZE(kBrandRows) - 1];
    for (const auto& r : kBrandRows)
        if ((float)r.size >= px) {
            row = &r;
            break;
        }
    const float cell = (float)row->size + 2.0f;
    const float u = (float)brand * cell + 1.0f, v = (float)row->y + (colored ? 0.0f : cell) + 1.0f;
    const ImVec2 a((float)(int)(center.x - px * 0.5f + 0.5f), (float)(int)(center.y - px * 0.5f + 0.5f));
    dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)g_brands.srv), a, ImVec2(a.x + px, a.y + px), ImVec2(u / (float)g_brands.w, v / (float)g_brands.h),
                 ImVec2((u + (float)row->size) / (float)g_brands.w, (v + (float)row->size) / (float)g_brands.h), colored ? IM_COL32_WHITE : mono);
}

void LogoMark(ImDrawList* dl, ImVec2 c, float size) {
    const float s = size * Scale;
    dl->AddTriangleFilled(ImVec2(c.x - s * 0.36f, c.y - s * 0.46f), ImVec2(c.x - s * 0.36f, c.y + s * 0.46f), ImVec2(c.x + s * 0.46f, c.y), IM_COL32_WHITE);
}

} // namespace ui

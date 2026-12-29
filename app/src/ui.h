// Design-System der App: reines Schwarz, Haarlinien, Glas. Farbe gibt es nur als Signal
// (Plattform-Logos und Statuspunkte) – alles andere ist einfarbig und von oben beleuchtet.
#pragma once
#include "imgui.h"
#include <string>
#include <vector>

namespace ui {

struct Fonts {
    ImFont* regular = nullptr;
    ImFont* medium = nullptr;
    ImFont* semi = nullptr;
    ImFont* display = nullptr; // Überschriften, enger gesetzt
    ImFont* mono = nullptr;    // Zahlen, Zeiten, Protokoll
    ImFont* label = nullptr;   // Versal-Beschriftungen, gesperrt
};
extern Fonts F;
extern float Scale; // DPI-Faktor des Monitors

inline float S(float v) { return (float)(int)(v * Scale + 0.5f); }
constexpr float LabelSize = 11.5f; // Versal-Beschriftungen

namespace col {
constexpr ImU32 Bg = IM_COL32(0, 0, 0, 255);
constexpr ImU32 Text = IM_COL32(237, 237, 237, 255);
constexpr ImU32 Text2 = IM_COL32(161, 161, 161, 255);
constexpr ImU32 Text3 = IM_COL32(124, 124, 124, 255);
constexpr ImU32 Line = IM_COL32(255, 255, 255, 22);   // Haarlinie
constexpr ImU32 LineHi = IM_COL32(255, 255, 255, 40); // Rahmen von Bedienelementen
constexpr ImU32 White = IM_COL32(237, 237, 237, 255);
constexpr ImU32 Green = IM_COL32(80, 227, 194, 255);
constexpr ImU32 Blue = IM_COL32(50, 145, 255, 255);
constexpr ImU32 Amber = IM_COL32(245, 166, 35, 255);
constexpr ImU32 Red = IM_COL32(255, 82, 82, 255);
} // namespace col

inline ImU32 Alpha(ImU32 c, float a) {
    return (c & 0x00FFFFFF) | ((ImU32)(((c >> 24) & 0xFF) * a) << 24);
}
inline ImU32 WhiteA(float a) { return IM_COL32(255, 255, 255, (int)(a * 255.0f + 0.5f)); }

void ApplyTheme(float scale);

// Animation: Wer etwas bewegt, meldet das, damit die App weiterzeichnet.
void Animate();
bool TakeAnimating(); // liefert, ob im letzten Bild etwas in Bewegung war, und setzt zurück
// Nähert einen gespeicherten Wert weich an target an.
float Smooth(ImGuiID id, float target, float speed = 16.0f);

// Text
ImVec2 Measure(ImFont* f, float size, const char* text);
void Text(ImFont* f, float size, ImU32 color, const char* text);
void TextWrapped(ImFont* f, float size, ImU32 color, const char* text);
void TextAt(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 color, const char* text);
// Zeichnet einzeilig und kürzt mit „…“, wenn der Text breiter als maxWidth ist.
void TextAtEllipsis(ImDrawList* dl, ImFont* f, float size, ImVec2 pos, ImU32 color, const char* text, float maxWidth);
void Label(const char* text, ImU32 color = col::Text3); // Versal-Beschriftung als Element
void LabelAt(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 color = col::Text3);
void Gap(float h);

// Flächen
void Hairline(ImDrawList* dl, float x0, float x1, float y, ImU32 color = col::Line);
// Glas: durchscheinende Fläche, deren Kante oben Licht fängt.
void Glass(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float fill = 1.0f, float edge = 1.0f);
// Abdunklung mit senkrechtem Verlauf (z. B. unter Text auf einem Bild); unten abgerundet.
void Scrim(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float alphaTop, float alphaBottom);
// Milchglas: zeichnet den weichgezeichneten Hintergrund in das Rechteck und dunkelt ihn ab.
void Frost(ImDrawList* dl, ImVec2 a, ImVec2 b, float rounding, float dim = 0.62f);

// Linien-Icons (selbst gezeichnet)
enum class Ico { None, Plus, Check, Close, ArrowRight, ArrowUpRight, Upload, Image, ChevronDown, ChevronRight, Minimize, Maximize, Restore, Alert, Bag, Search, Refresh, Sparkle, ChevronLeft, Smile, Play, Pause, Volume, Mute, Replay, Clock };
void Icon(ImDrawList* dl, ImVec2 center, float size, ImU32 color, Ico icon, float thickness = 1.5f);

// Bedienelemente
enum class Btn { Primary, Secondary, Ghost, Danger };
float ButtonWidth(const char* label, Ico icon = Ico::None);
bool Button(const char* id, const char* label, Btn kind = Btn::Secondary, Ico icon = Ico::None, float width = 0, bool enabled = true);
// Textlink; steht wie ein Element im Layout.
ImVec2 LinkSize(const char* label, Ico icon = Ico::None);
bool Link(const char* id, const char* label, ImU32 color = col::Text2, Ico icon = Ico::None);
bool Toggle(const char* id, bool* value);
float SegmentedWidth(const char* const* labels, int count);
// width/height in Pixeln; 0 = so breit wie der Inhalt bzw. Standardhöhe.
bool Segmented(const char* id, const char* const* labels, int count, int* current, float width = 0, float height = 0);
bool InputLine(const char* id, const char* hint, char* buf, size_t size, float width);
// bar > 0: unten im Feld bleibt eine Leiste dieser Höhe frei (z. B. für den Emoji-Knopf).
bool InputArea(const char* id, const char* hint, char* buf, size_t size, ImVec2 dim, float bar = 0);
// Eingabefelder führen ihren Text in der inneren Emoji-Schreibweise (emoji.h): vor dem Speichern oder
// Verschicken durch emoji::ToExternal schicken. FieldId im selben ID-Bereich wie das Feld aufrufen.
ImGuiID FieldId(const char* id);
bool InsertIntoField(ImGuiID field, char* buf, size_t size, const char* text); // an der letzten Cursor-Position
void FocusField(ImGuiID field);                                                // Fokus zurück ins Feld

// Emoji-Auswahl (picker.cpp). EmojiButton öffnet sie für ein Feld, EmojiPicker zeichnet sie – einmal je Bild
// aufrufen; liefert true, wenn ein Emoji eingefügt wurde.
// avoidMin/avoidMax: Bereich, den die Auswahl möglichst nicht verdecken soll (das Feld selbst).
bool EmojiButton(const char* id, ImVec2 pos, float size, ImGuiID field, char* buf, size_t bufSize, bool framed, ImVec2 avoidMin, ImVec2 avoidMax);
bool EmojiPicker();
// Zuletzt benutzte Emojis (echte Zeichenfolgen) und der gewählte Hautton (0 = keiner, 1–5) – zum Speichern.
std::vector<std::string>& EmojiRecent();
int& EmojiTone();

// Anzeigen
ImVec2 StatusSize(const char* text);
void StatusAt(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 color); // Punkt + Text
ImVec2 TagSize(const char* text);
void TagAt(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 color = col::Text2); // kleine Versal-Marke
void Spinner(ImDrawList* dl, ImVec2 center, float radius, ImU32 color = col::Text);

// Logos als Kacheln: 0 YouTube, 1 TikTok, 2 Instagram, 3 Facebook, 4 ChatGPT, 5 Adobe Firefly.
// size ist die Kantenlänge der Kachel; colored = false zeichnet den Umriss in der Farbe mono.
constexpr int BrandChatGPT = 4, BrandFirefly = 5;
void BrandIcon(ImDrawList* dl, ImVec2 center, float size, int brand, bool colored = true, ImU32 mono = col::Text3);
float BrandSize(float size); // tatsächliche Kantenlänge in Pixeln (auf eine vorgerenderte Größe gerastet)
void LogoMark(ImDrawList* dl, ImVec2 center, float size);

} // namespace ui

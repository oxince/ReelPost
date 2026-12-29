// Emojis als farbige Bilder.
//
// Dear ImGui kann nur einzelne Zeichen zeichnen, viele Emojis bestehen aber aus mehreren (Hautton, Flaggen,
// Familien …). Deshalb gibt es zwei Schreibweisen:
//   außen: der echte Unicode-Text, so wie er gespeichert, kopiert und an die Plattformen geschickt wird
//   innen: jedes Emoji ist genau ein Zeichen aus dem privaten Bereich (ab U+E000); nur so liegt Text in den
//          Eingabefeldern und wird gezeichnet – ein Emoji ist dadurch auch genau ein Cursor-Schritt.
// Alles, was die App verlässt, muss durch ToExternal.
#pragma once
#include <string>
#include <vector>

struct ImFont;

namespace emoji {

struct Entry {
    std::string internal; // ein Zeichen aus dem privaten Bereich (UTF-8)
    std::string external; // echte Zeichenfolge (UTF-8)
    std::string name;     // deutscher Name
    std::string keywords; // Suchwörter, klein geschrieben
    int group = 0;        // 0 Smileys … 8 Flaggen, 255 = Baustein (z. B. Hautton allein)
    int tone = 0;         // 0 = ohne, 1–5 = Hautton, 6 = gemischte Hauttöne
    int parent = -1;      // bei Hautton-Varianten: das Emoji ohne Hautton
    int tones[5] = {-1, -1, -1, -1, -1}; // Varianten mit Hautton 1–5 (-1 = gibt es nicht)
};

bool Load(const std::wstring& pakFile); // liest assets\emoji\emoji.pak (gebaut mit app\tools\build-emoji.mjs)
bool Ready();
const std::vector<Entry>& All();
void AddToFont(ImFont* font); // hängt die Emoji-Bilder an eine Schrift an

std::string ToInternal(const std::string& text);
std::string ToExternal(const std::string& text);
// Liefert den Text in innerer Schreibweise zum Zeichnen. Ohne Emojis ist das der übergebene Zeiger selbst;
// sonst ein Zwischenspeicher, der nur bis zu den nächsten Aufrufen gültig bleibt.
const char* Display(const char* text);
// Bringt den Inhalt eines Eingabefelds in die innere Schreibweise und fügt dabei zusammen, was zusammengehört
// (z. B. Daumen + Hautton). cursor (Byte-Position) wird mitgeführt. Liefert true, wenn sich etwas geändert hat.
bool Normalize(char* buf, size_t size, int* cursor);
// Ein einzelnes getipptes Zeichen: liefert das innere Zeichen, wenn es für sich schon ein Emoji ist, sonst 0.
unsigned SingleChar(unsigned codepoint);
// Nummer des Emojis, aus dem der Text besteht (innere oder äußere Schreibweise), sonst -1.
int IndexOf(const std::string& text);
// Länge in UTF-16-Einheiten der äußeren Schreibweise – so zählen die Plattformen.
int Length(const char* text);

} // namespace emoji

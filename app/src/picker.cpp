// Emoji-Auswahl: suchen, nach Gruppen blättern, Hautton wählen. Fügt in das Feld ein, für das sie geöffnet wurde.
#include "emoji.h"
#include "host.h"
#include "ui.h"

#include <windows.h>
#include <algorithm>
#include <sstream>

namespace ui {

namespace {

const int kGroups = 9;
const char* kGroupNames[kGroups] = {"SMILEYS & EMOTIONEN", "MENSCHEN & K\xc3\x96RPER", "TIERE & NATUR", "ESSEN & TRINKEN", "REISEN & ORTE", "AKTIVIT\xc3\x84TEN", "GEGENST\xc3\x84NDE", "SYMBOLE", "FLAGGEN"};
// Reiter: zuletzt benutzt, dann die neun Gruppen
const char* kTabs[kGroups + 1] = {"\xf0\x9f\x95\x98", "\xf0\x9f\x98\x80", "\xf0\x9f\x91\x8b", "\xf0\x9f\x90\xbb", "\xf0\x9f\x8d\x94", "\xf0\x9f\x9a\x97", "\xe2\x9a\xbd", "\xf0\x9f\x92\xa1", "\xf0\x9f\x94\xa3", "\xf0\x9f\x8f\x81"};
const ImU32 kToneColors[6] = {IM_COL32(255, 204, 34, 255), IM_COL32(247, 222, 206, 255), IM_COL32(243, 210, 162, 255), IM_COL32(213, 171, 136, 255), IM_COL32(175, 126, 87, 255), IM_COL32(124, 83, 62, 255)};
const char* kToneNames[6] = {"Ohne Hautton", "Helle Hautfarbe", "Mittelhelle Hautfarbe", "Mittlere Hautfarbe", "Mitteldunkle Hautfarbe", "Dunkle Hautfarbe"};
const int kRecentMax = 24;

struct Section {
    const char* title;
    const std::vector<int>* items;
    int tab;
    float y0 = 0, gridY = 0;
};

struct Picker {
    ImGuiID field = 0;
    char* buf = nullptr;
    size_t size = 0;
    ImVec2 anchorA, anchorB, avoidA, avoidB;
    bool wantOpen = false, open = false, openOnPress = false, focusSearch = false, inserted = false, built = false, searching = false;
    char query[96] = "";
    std::string searched = "\x01"; // Suchtext, zu dem hits gehört
    std::vector<int> hits, recent;
    std::vector<int> groups[kGroups];
    int jump = -1, activeTab = 1;
    std::string hoverName, note; // Name unter der Maus (je Bild neu); Hinweis, der stehen bleibt
} g;

std::vector<std::string> g_recent;
int g_tone = 0;

std::string Lower(const std::string& utf8) {
    std::wstring w = host::Wide(utf8);
    if (!w.empty()) CharLowerBuffW(w.data(), (DWORD)w.size());
    return host::Utf8(w);
}

void Build() {
    if (g.built) return;
    g.built = true;
    const auto& all = emoji::All();
    for (int i = 0; i < (int)all.size(); i++)
        if (all[i].parent < 0 && all[i].group >= 0 && all[i].group < kGroups) g.groups[all[i].group].push_back(i);
}

// Das Emoji im gewählten Hautton, falls es das gibt.
int Toned(int index) {
    const emoji::Entry& e = emoji::All()[index];
    if (g_tone >= 1 && g_tone <= 5 && e.tones[g_tone - 1] >= 0) return e.tones[g_tone - 1];
    return index;
}

void Search() {
    const std::string q = Lower(emoji::ToExternal(g.query));
    if (q == g.searched) return;
    g.searched = q;
    g.hits.clear();
    std::vector<std::string> words;
    std::istringstream in(q);
    for (std::string w; in >> w;) words.push_back(w);
    g.searching = !words.empty();
    if (words.empty()) return;
    std::vector<int> byWord, later; // Reihenfolge: Name beginnt so, ein Suchwort beginnt so, kommt irgendwo vor
    const auto& all = emoji::All();
    for (int i = 0; i < (int)all.size(); i++) {
        const emoji::Entry& e = all[i];
        if (e.parent >= 0 || e.group >= kGroups) continue;
        if (q.find(e.external) != std::string::npos) { // das Emoji selbst steht im Suchfeld
            g.hits.push_back(i);
            continue;
        }
        bool ok = true, wordStart = true;
        for (const auto& w : words) {
            const size_t at = e.keywords.find(w);
            if (at == std::string::npos) {
                ok = false;
                break;
            }
            if (at != 0 && e.keywords.find(" " + w) == std::string::npos) wordStart = false;
        }
        if (!ok) continue;
        const bool nameStart = e.keywords.compare(0, words[0].size(), words[0]) == 0; // die Suchwörter beginnen mit dem Namen
        (nameStart ? g.hits : wordStart ? byWord : later).push_back(i);
    }
    g.hits.insert(g.hits.end(), byWord.begin(), byWord.end());
    g.hits.insert(g.hits.end(), later.begin(), later.end());
}

void Remember(int index) {
    const std::string ext = emoji::All()[index].external;
    g_recent.erase(std::remove(g_recent.begin(), g_recent.end(), ext), g_recent.end());
    g_recent.insert(g_recent.begin(), ext);
    if ((int)g_recent.size() > kRecentMax) g_recent.resize(kRecentMax);
}

bool Pick(int index) {
    if (!g.buf || !InsertIntoField(g.field, g.buf, g.size, emoji::All()[index].internal.c_str())) return false;
    Remember(index);
    g.inserted = true;
    return true;
}

// Zeichnet ein Emoji mittig in ein Quadrat.
void DrawEmoji(ImDrawList* dl, ImVec2 center, float px, const std::string& internal, float alpha = 1.0f) {
    const float fs = (float)(int)(px / 1.10f);
    const ImVec2 ts = F.regular->CalcTextSizeA(fs, FLT_MAX, 0.0f, internal.c_str());
    dl->AddText(F.regular, fs, ImVec2((float)(int)(center.x - ts.x * 0.5f), (float)(int)(center.y - ts.y * 0.5f)), IM_COL32(255, 255, 255, (int)(alpha * 255.0f)), internal.c_str());
}

} // namespace

std::vector<std::string>& EmojiRecent() { return g_recent; }
int& EmojiTone() { return g_tone; }

bool EmojiButton(const char* id, ImVec2 pos, float size, ImGuiID field, char* buf, size_t bufSize, bool framed, ImVec2 avoidMin, ImVec2 avoidMax) {
    if (!emoji::Ready()) return false;
    const ImVec2 q(pos.x + size, pos.y + size);
    ImGui::SetCursorScreenPos(pos);
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("##emoji", ImVec2(size, size));
    // Ein Klick auf den Knopf schließt die offene Auswahl (wie jeder Klick daneben) – dann nicht gleich wieder öffnen
    if (ImGui::IsItemActivated()) g.openOnPress = g.open && g.field == field;
    const bool hov = ImGui::IsItemHovered();
    const bool on = g.open && g.field == field;
    const float t = Smooth(ImGui::GetID("##hov"), hov || on ? 1.0f : 0.0f, 22.0f);
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = S(6);
    if (framed)
        Glass(dl, pos, q, r, 0.7f + t * 0.9f, 0.85f + t * 0.5f);
    else if (t > 0)
        dl->AddRectFilled(pos, q, WhiteA(0.07f * t), r);
    const ImU32 c = IM_COL32(161 + (int)(76 * t), 161 + (int)(76 * t), 161 + (int)(76 * t), 255);
    Icon(dl, ImVec2((pos.x + q.x) * 0.5f, (pos.y + q.y) * 0.5f), 15, c, Ico::Smile, 1.4f);
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (clicked && !g.openOnPress) {
        g.field = field;
        g.buf = buf;
        g.size = bufSize;
        g.anchorA = pos;
        g.anchorB = q;
        g.avoidA = avoidMin;
        g.avoidB = avoidMax;
        g.wantOpen = true;
    }
    return clicked;
}

bool EmojiPicker() {
    if (!emoji::Ready()) return false;
    Build();
    const auto& all = emoji::All();
    if (g.wantOpen) {
        ImGui::OpenPopup("##emoji");
        g.wantOpen = false;
        g.focusSearch = true;
        g.query[0] = 0;
        g.note.clear();
        g.recent.clear();
        for (const auto& ext : g_recent) {
            const int i = emoji::IndexOf(ext);
            if (i >= 0) g.recent.push_back(i);
        }
        g.jump = 0;
    }

    // Platz suchen: am liebsten links neben dem Feld (dort liegt die Vorschau), sonst unter oder über dem Knopf
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float m = S(14), gap = S(10), top = vp->Pos.y + S(52) + m, bottom = vp->Pos.y + vp->Size.y - m;
    const int cols = 8;
    const float pad = S(12), cell = S(38), gridW = cell * cols;
    const float W = gridW + pad * 2, H = std::min(S(452), bottom - top);
    ImVec2 pos;
    if (g.avoidA.x - gap - W >= vp->Pos.x + m) {
        pos = ImVec2(g.avoidA.x - gap - W, g.avoidB.y - H);
    } else if (g.anchorB.y + gap + H <= bottom) {
        pos = ImVec2(g.anchorA.x, g.anchorB.y + gap);
    } else if (g.anchorA.y - gap - H >= top) {
        pos = ImVec2(g.anchorA.x, g.anchorA.y - gap - H);
    } else {
        pos = ImVec2(g.anchorB.x + gap, g.anchorB.y - H);
    }
    pos.x = (float)(int)std::clamp(pos.x, vp->Pos.x + m, std::max(vp->Pos.x + m, vp->Pos.x + vp->Size.x - m - W));
    pos.y = (float)(int)std::clamp(pos.y, top, std::max(top, bottom - H));

    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(ImVec2(W, H));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool open = ImGui::BeginPopup("##emoji", ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                                                       ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (open) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 a = ImGui::GetWindowPos(), b(a.x + W, a.y + H);
        const float round = S(12);
        Frost(dl, a, b, round, 0.72f);
        dl->AddRectFilled(a, b, IM_COL32(12, 12, 12, 150), round);
        Glass(dl, a, b, round, 0.4f, 1.15f);

        bool close = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        g.hoverName.clear();
        const float x0 = a.x + pad;
        float y = a.y + pad;

        // Suche
        ImGui::SetCursorScreenPos(ImVec2(x0, y));
        if (g.focusSearch) {
            ImGui::SetKeyboardFocusHere();
            g.focusSearch = false;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(36), S(8)));
        InputLine("##equery", "Emoji suchen", g.query, sizeof(g.query), gridW);
        ImGui::PopStyleVar();
        const ImVec2 qa = ImGui::GetItemRectMin(), qb = ImGui::GetItemRectMax();
        const bool enter = ImGui::IsItemDeactivated() && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
        Icon(dl, ImVec2(qa.x + S(18), (qa.y + qb.y) * 0.5f), 11, col::Text3, Ico::Search, 1.4f);
        y = qb.y + S(8);
        Search();
        const bool searching = g.searching;
        if (enter && searching && !g.hits.empty()) {
            Pick(Toned(g.hits[0]));
            g.focusSearch = true;
        }

        // Reiter
        const float tabH = S(32), tabW = gridW / (kGroups + 1);
        for (int i = 0; i <= kGroups; i++) {
            const ImVec2 ta(x0 + i * tabW, y), tb(x0 + (i + 1) * tabW, y + tabH);
            const bool empty = i == 0 && g.recent.empty();
            ImGui::SetCursorScreenPos(ta);
            ImGui::PushID(i);
            const bool clicked = ImGui::InvisibleButton("##tab", ImVec2(tabW, tabH)) && !empty;
            const bool hov = ImGui::IsItemHovered() && !empty;
            ImGui::PopID();
            const bool on = !searching && g.activeTab == i;
            if (on)
                Glass(dl, ImVec2(ta.x + S(1), ta.y), ImVec2(tb.x - S(1), tb.y), S(6), 1.5f, 0.9f);
            else if (hov)
                dl->AddRectFilled(ImVec2(ta.x + S(1), ta.y), ImVec2(tb.x - S(1), tb.y), WhiteA(0.06f), S(6));
            DrawEmoji(dl, ImVec2((ta.x + tb.x) * 0.5f, (ta.y + tb.y) * 0.5f), S(18), emoji::ToInternal(kTabs[i]), empty ? 0.22f : on || hov ? 1.0f : 0.55f);
            if (hov) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                g.hoverName = i == 0 ? "Zuletzt benutzt" : kGroupNames[i - 1];
            }
            if (clicked) {
                g.query[0] = 0;
                g.jump = i;
                g.focusSearch = true; // weitertippen sucht sofort wieder
            }
        }
        y += tabH + S(6);
        Hairline(dl, a.x, b.x, y);

        // Abschnitte
        std::vector<Section> sections;
        if (searching) {
            sections.push_back({"TREFFER", &g.hits, -1});
        } else {
            if (!g.recent.empty()) sections.push_back({"ZULETZT BENUTZT", &g.recent, 0});
            for (int i = 0; i < kGroups; i++) sections.push_back({kGroupNames[i], &g.groups[i], i + 1});
        }
        const float footH = S(44), headH = S(30);
        const float gridH = b.y - footH - (y + 1);
        float total = 0;
        for (auto& sec : sections) {
            sec.y0 = total;
            sec.gridY = total + headH;
            total = sec.gridY + (float)(((int)sec.items->size() + cols - 1) / cols) * cell + S(4);
        }

        int picked = -1;
        std::string hoverNow;
        ImGui::SetCursorScreenPos(ImVec2(a.x, y + 1));
        if (ImGui::BeginChild("##egrid", ImVec2(W - S(2), gridH), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
            ImDrawList* cl = ImGui::GetWindowDrawList();
            if (g.jump >= 0) {
                float target = 0;
                for (const auto& sec : sections)
                    if (sec.tab == g.jump) target = sec.y0;
                ImGui::SetScrollY(target);
                g.jump = -1;
            }
            const ImVec2 o(a.x + pad, ImGui::GetCursorScreenPos().y);
            const float scroll = ImGui::GetScrollY(), viewH = ImGui::GetWindowHeight();
            ImGui::SetCursorScreenPos(o);
            const bool clicked = ImGui::InvisibleButton("##cells", ImVec2(gridW, std::max(total, viewH)));
            const bool hovGrid = ImGui::IsItemHovered();
            const ImVec2 mouse = ImGui::GetMousePos();
            if (searching && g.hits.empty()) {
                const char* msg = "Kein Emoji gefunden.";
                const ImVec2 ms = Measure(F.regular, 13.5f, msg);
                TextAt(cl, F.regular, 13.5f, ImVec2(o.x + (gridW - ms.x) * 0.5f, o.y + S(64)), col::Text3, msg);
            }
            for (const auto& sec : sections) {
                if (sec.items->empty()) continue;
                const int n = (int)sec.items->size(), rows = (n + cols - 1) / cols;
                if (sec.y0 <= scroll + S(8)) g.activeTab = sec.tab < 0 ? g.activeTab : sec.tab;
                if (sec.gridY + rows * cell < scroll || sec.y0 > scroll + viewH) continue;
                LabelAt(cl, ImVec2(o.x + S(4), o.y + sec.y0 + S(12)), sec.title);
                const int r0 = std::max(0, (int)((scroll - sec.gridY) / cell)), r1 = std::min(rows - 1, (int)((scroll + viewH - sec.gridY) / cell));
                for (int r = r0; r <= r1; r++)
                    for (int c = 0; c < cols; c++) {
                        const int k = r * cols + c;
                        if (k >= n) break;
                        const int index = sec.tab == 0 ? (*sec.items)[k] : Toned((*sec.items)[k]); // zuletzt benutzte bleiben, wie sie gewählt wurden
                        const ImVec2 ca(o.x + c * cell, o.y + sec.gridY + r * cell), cb(ca.x + cell, ca.y + cell);
                        const bool hov = hovGrid && mouse.x >= ca.x && mouse.x < cb.x && mouse.y >= ca.y && mouse.y < cb.y;
                        if (hov) {
                            cl->AddRectFilled(ImVec2(ca.x + S(1), ca.y + S(1)), ImVec2(cb.x - S(1), cb.y - S(1)), WhiteA(0.10f), S(7));
                            hoverNow = all[index].name;
                            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                            if (clicked) picked = index;
                        }
                        DrawEmoji(cl, ImVec2((ca.x + cb.x) * 0.5f, (ca.y + cb.y) * 0.5f), S(26), all[index].internal);
                    }
            }
        }
        ImGui::EndChild();
        if (!hoverNow.empty()) g.hoverName = hoverNow;
        if (picked >= 0) {
            g.note = Pick(picked) ? "" : "Das Feld ist voll.";
            g.focusSearch = true;
        }
        if (g.hoverName.empty()) g.hoverName = g.note;

        // Fuß: Name des Emojis unter der Maus, rechts der Hautton
        const float fy = b.y - footH;
        Hairline(dl, a.x, b.x, fy);
        const float dot = S(15), dgap = S(7), tonesW = 6 * dot + 5 * dgap;
        const float tx = b.x - pad - tonesW, cy = fy + footH * 0.5f;
        for (int i = 0; i < 6; i++) {
            const ImVec2 c(tx + i * (dot + dgap) + dot * 0.5f, cy);
            ImGui::SetCursorScreenPos(ImVec2(c.x - dot * 0.5f - dgap * 0.5f, c.y - dot * 0.5f - S(4)));
            ImGui::PushID(100 + i);
            if (ImGui::InvisibleButton("##tone", ImVec2(dot + dgap, dot + S(8)))) {
                g_tone = i;
                g.focusSearch = true;
            }
            const bool hov = ImGui::IsItemHovered();
            ImGui::PopID();
            dl->AddCircleFilled(c, dot * 0.5f - S(1), kToneColors[i], 24);
            if (g_tone == i) dl->AddCircle(c, dot * 0.5f + S(2), WhiteA(0.85f), 28, S(1.5f));
            else if (hov) dl->AddCircle(c, dot * 0.5f + S(2), WhiteA(0.35f), 28, S(1));
            if (hov) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                g.hoverName = kToneNames[i];
            }
        }
        std::string label = g.hoverName.empty() ? std::string("Emoji w\xc3\xa4hlen") : g.hoverName;
        if (!label.empty() && (unsigned char)label[0] < 0x80) label[0] = (char)toupper((unsigned char)label[0]);
        const ImVec2 ls = Measure(F.regular, 13, label.c_str());
        TextAtEllipsis(dl, F.regular, 13, ImVec2(x0 + S(2), cy - ls.y * 0.5f), g.hoverName.empty() ? col::Text3 : col::Text2, label.c_str(), tx - S(14) - x0);

        if (close) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);

    if (g.open && !open && g.field) FocusField(g.field); // geschlossen: weiter im Feld schreiben
    g.open = open;
    const bool inserted = g.inserted;
    g.inserted = false;
    return inserted;
}

} // namespace ui

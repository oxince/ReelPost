#include "emoji.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "stb_image.h" // Umsetzung steckt in main.cpp

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace emoji {

namespace {

const unsigned kBase = 0xE000; // erstes Zeichen des privaten Bereichs
const unsigned kVS16 = 0xFE0F; // Variantenwähler „als Emoji darstellen“
const unsigned kVS15 = 0xFE0E; // Variantenwähler „als Text darstellen“
const int kMaxSeq = 12;

struct Raw {
    unsigned off = 0, len = 0;
    std::vector<unsigned> key; // Zeichenfolge ohne Variantenwähler
    bool needsVS = false;      // ohne Variantenwähler ist das Zeichen normaler Text (©, ™ …)
};

std::vector<unsigned char> g_file;
size_t g_blob = 0;
std::vector<Entry> g_entries;
std::vector<Raw> g_raw;
std::unordered_map<uint64_t, int> g_lookup;
std::unordered_set<unsigned> g_first;
bool g_ready = false;

uint64_t Hash(const unsigned* cps, int n) {
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < n; i++)
        for (int b = 0; b < 4; b++) {
            h ^= (cps[i] >> (b * 8)) & 0xFF;
            h *= 1099511628211ull;
        }
    return h;
}

// Liest ein UTF-8-Zeichen; liefert seine Länge in Bytes (bei kaputten Bytes 1 und U+FFFD).
int Decode(const char* p, const char* end, unsigned& cp) {
    const unsigned char c = (unsigned char)p[0];
    if (c < 0x80) {
        cp = c;
        return 1;
    }
    int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 ? 2 : 0;
    if (n == 0 || p + n > end) {
        cp = 0xFFFD;
        return 1;
    }
    unsigned v = c & (n == 4 ? 0x07 : n == 3 ? 0x0F : 0x1F);
    for (int i = 1; i < n; i++) {
        const unsigned char d = (unsigned char)p[i];
        if ((d & 0xC0) != 0x80) {
            cp = 0xFFFD;
            return 1;
        }
        v = (v << 6) | (d & 0x3F);
    }
    cp = v;
    return n;
}

void Encode(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

int Find(const unsigned* cps, int n) {
    auto it = g_lookup.find(Hash(cps, n));
    if (it == g_lookup.end()) return -1;
    const Raw& r = g_raw[it->second];
    if ((int)r.key.size() != n || memcmp(r.key.data(), cps, n * sizeof(unsigned)) != 0) return -1;
    return it->second;
}

// Sucht an der Stelle p das längste bekannte Emoji.
bool MatchAt(const char* p, const char* end, int& index, const char*& after) {
    unsigned seq[kMaxSeq];
    const char* ends[kMaxSeq];
    bool vs[kMaxSeq];
    int n = 0;
    const char* q = p;
    bool textForm = false; // dem ersten Zeichen folgt „als Text darstellen“
    while (n < kMaxSeq && q < end) {
        unsigned cp;
        const int len = Decode(q, end, cp);
        if (n == 0 && !g_first.count(cp)) return false;
        if (n > 0 && cp < 0x80) break; // ASCII steht nur am Anfang (Tastenkappen wie 1️⃣)
        if (cp == kVS16 || cp == kVS15) break;
        seq[n] = cp;
        q += len;
        vs[n] = false;
        unsigned next;
        if (q < end) {
            const int nl = Decode(q, end, next);
            if (next == kVS16) {
                q += nl;
                vs[n] = true;
            } else if (next == kVS15 && n == 0) {
                textForm = true;
            }
        }
        ends[n] = q;
        n++;
    }
    for (int k = n; k >= 1; k--) {
        const int i = Find(seq, k);
        if (i < 0) continue;
        if (k == 1 && (textForm || (g_raw[i].needsVS && !vs[0]))) continue;
        index = i;
        after = ends[k - 1];
        // Überzählige Variantenwähler gehören noch zu diesem Emoji (z. B. wenn ❤ und der Wähler einzeln getippt ankommen)
        while (after + 3 <= end && (unsigned char)after[0] == 0xEF && (unsigned char)after[1] == 0xB8 && (unsigned char)after[2] == 0x8F) after += 3;
        return true;
    }
    return false;
}

// Außen -> innen. Liefert false (und lässt out unberührt), wenn kein Emoji vorkommt.
bool Convert(const char* text, size_t len, std::string& out) {
    const char* p = text;
    const char* end = text + len;
    const char* copied = text;
    bool changed = false;
    while (p < end) {
        const unsigned char c = (unsigned char)*p;
        if (c < 0x80) {
            // Ziffer, # oder * mit folgender Tastenkappe?
            const bool keycap = ((c >= '0' && c <= '9') || c == '#' || c == '*') && end - p >= 4 && ((unsigned char)p[1] == 0xE2 || (unsigned char)p[1] == 0xEF);
            if (!keycap) {
                p++;
                continue;
            }
        } else if (c < 0xC2) {
            p++;
            continue;
        } else if (c < 0xE2) {
            const bool sign = c == 0xC2 && p + 1 < end && ((unsigned char)p[1] == 0xA9 || (unsigned char)p[1] == 0xAE); // © ®
            if (!sign) {
                p += 2;
                continue;
            }
        }
        int index;
        const char* after;
        if (MatchAt(p, end, index, after)) {
            if (!changed) {
                out.clear();
                changed = true;
            }
            out.append(copied, p);
            out += g_entries[index].internal;
            p = copied = after;
        } else {
            unsigned cp;
            p += Decode(p, end, cp);
        }
    }
    if (p > end) p = end;
    if (changed) out.append(copied, end);
    return changed;
}

bool IsInternal(unsigned cp) { return cp >= kBase && cp < kBase + (unsigned)g_entries.size(); }

// ---------------------------------------------------------------- Bilder in die Schrift laden

// Verkleinert ein RGBA-Bild flächengemittelt (mit vormultipliziertem Alpha gerechnet).
void Resample(const unsigned char* src, int sw, int sh, unsigned char* dst, int dw, int dh) {
    const float fx = (float)sw / dw, fy = (float)sh / dh;
    for (int dy = 0; dy < dh; dy++) {
        const float y0 = dy * fy, y1 = (dy + 1) * fy;
        for (int dx = 0; dx < dw; dx++) {
            const float x0 = dx * fx, x1 = (dx + 1) * fx;
            float r = 0, g = 0, b = 0, a = 0, wsum = 0;
            for (int sy = (int)y0; sy < sh && sy < y1; sy++) {
                const float wy = (y1 < sy + 1 ? y1 : sy + 1) - (y0 > sy ? y0 : sy);
                if (wy <= 0) continue;
                for (int sx = (int)x0; sx < sw && sx < x1; sx++) {
                    const float wx = (x1 < sx + 1 ? x1 : sx + 1) - (x0 > sx ? x0 : sx);
                    if (wx <= 0) continue;
                    const unsigned char* s = src + (sy * sw + sx) * 4;
                    const float w = wx * wy, pa = s[3] * w;
                    r += s[0] * pa;
                    g += s[1] * pa;
                    b += s[2] * pa;
                    a += pa;
                    wsum += w;
                }
            }
            unsigned char* d = dst + (dy * dw + dx) * 4;
            if (a > 0 && wsum > 0) {
                d[0] = (unsigned char)(r / a + 0.5f);
                d[1] = (unsigned char)(g / a + 0.5f);
                d[2] = (unsigned char)(b / a + 0.5f);
                d[3] = (unsigned char)(a / wsum + 0.5f);
            } else {
                d[0] = d[1] = d[2] = d[3] = 0;
            }
        }
    }
}

// Gibt durchsichtigen Randpixeln die Farbe ihrer Nachbarn, damit beim Zeichnen kein dunkler Saum entsteht.
void BleedEdges(unsigned char* px, int w, int h) {
    std::vector<unsigned char> copy(px, px + w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (copy[(y * w + x) * 4 + 3] != 0) continue;
            int r = 0, g = 0, b = 0, n = 0;
            for (int oy = -1; oy <= 1; oy++)
                for (int ox = -1; ox <= 1; ox++) {
                    const int nx = x + ox, ny = y + oy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    const unsigned char* s = &copy[(ny * w + nx) * 4];
                    if (s[3] == 0) continue;
                    r += s[0];
                    g += s[1];
                    b += s[2];
                    n++;
                }
            if (n == 0) continue;
            unsigned char* d = px + (y * w + x) * 4;
            d[0] = (unsigned char)(r / n);
            d[1] = (unsigned char)(g / n);
            d[2] = (unsigned char)(b / n);
        }
}

int LoaderGlyphIndex(ImFontAtlas*, ImFontConfig*, ImWchar codepoint) { return g_ready && IsInternal((unsigned)codepoint) ? (int)((unsigned)codepoint - kBase) + 1 : 0; }

bool LoaderContainsGlyph(ImFontAtlas*, ImFontConfig*, int glyphIndex) { return glyphIndex > 0 && glyphIndex <= (int)g_entries.size(); }

bool LoaderLoadGlyph(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, void*, int glyphIndex, ImFontGlyph* outGlyph, float* outAdvanceX) {
    if (glyphIndex <= 0 || glyphIndex > (int)g_raw.size()) return false;
    const Raw& raw = g_raw[glyphIndex - 1];

    // Etwas größer als die Schrift, mittig in der Zeile, mit etwas Luft links und rechts
    const float density = src->RasterizerDensity * baked->RasterizerDensity;
    int px = (int)(baked->Size * 1.10f * density + 0.5f);
    px = px < 4 ? 4 : px > 256 ? 256 : px;
    const float size = px / density;
    const float pad = ImFloor(baked->Size * 0.06f * density + 0.5f) / density;
    const float advance = size + pad * 2;
    if (outAdvanceX != NULL) {
        *outAdvanceX = advance;
        return true;
    }

    int w = 0, h = 0, comp = 0;
    unsigned char* img = stbi_load_from_memory(g_file.data() + g_blob + raw.off, (int)raw.len, &w, &h, &comp, 4);
    if (!img) return false;

    const ImFontAtlasRectId packId = ImFontAtlasPackAddRect(atlas, px, px);
    if (packId == ImFontAtlasRectId_Invalid) {
        stbi_image_free(img);
        return false;
    }
    ImTextureRect* r = ImFontAtlasPackGetRect(atlas, packId);

    ImFontAtlasBuilder* builder = atlas->Builder;
    builder->TempBuffer.resize(px * px * 4);
    unsigned char* pixels = builder->TempBuffer.Data;
    Resample(img, w, h, pixels, px, px);
    stbi_image_free(img);
    BleedEdges(pixels, px, px);

    outGlyph->AdvanceX = advance;
    outGlyph->X0 = pad;
    outGlyph->Y0 = ImFloor((baked->Size - size) * 0.5f * density + 0.5f) / density;
    outGlyph->X1 = outGlyph->X0 + size;
    outGlyph->Y1 = outGlyph->Y0 + size;
    outGlyph->Visible = true;
    outGlyph->Colored = true;
    outGlyph->PackId = packId;
    ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, outGlyph, r, pixels, ImTextureFormat_RGBA32, px * 4);
    return true;
}

unsigned U16(const unsigned char* p) { return p[0] | (p[1] << 8); }
unsigned U32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }

} // namespace

bool Load(const std::wstring& pakFile) {
    if (g_ready) return true;
    FILE* f = nullptr;
    if (_wfopen_s(&f, pakFile.c_str(), L"rb") != 0 || !f) return false;
    fseek(f, 0, SEEK_END);
    const long total = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (total < 16) {
        fclose(f);
        return false;
    }
    g_file.resize((size_t)total);
    const size_t got = fread(g_file.data(), 1, g_file.size(), f);
    fclose(f);
    if (got != g_file.size() || memcmp(g_file.data(), "RPEMOJI1", 8) != 0) {
        g_file.clear();
        return false;
    }
    const unsigned count = U32(&g_file[8]), table = U32(&g_file[12]);
    if (16 + (size_t)table > g_file.size() || count > 6000) {
        g_file.clear();
        return false;
    }
    g_blob = 16 + table;
    const size_t blobSize = g_file.size() - g_blob;

    const unsigned char* p = &g_file[16];
    const unsigned char* end = p + table;
    g_entries.reserve(count);
    g_raw.reserve(count);
    for (unsigned i = 0; i < count; i++) {
        if (p + 20 > end) break;
        const unsigned ncp = p[3], nameLen = U16(p + 6), kwLen = U16(p + 8);
        if (p + 20 + ncp * 4 + nameLen + kwLen > end) break;
        Entry e;
        Raw r;
        e.group = p[0];
        r.needsVS = (p[1] & 1) != 0;
        e.tone = p[2];
        const unsigned parent = U16(p + 4);
        e.parent = parent == 0xFFFF ? -1 : (int)parent;
        r.off = U32(p + 12);
        r.len = U32(p + 16);
        if ((size_t)r.off + r.len > blobSize) break;
        const unsigned char* q = p + 20;
        for (unsigned k = 0; k < ncp; k++, q += 4) {
            const unsigned cp = U32(q);
            Encode(e.external, cp);
            if (cp != kVS16) r.key.push_back(cp);
        }
        e.name.assign((const char*)q, nameLen);
        e.keywords.assign((const char*)q + nameLen, kwLen);
        Encode(e.internal, kBase + i);
        p = q + nameLen + kwLen;
        g_entries.push_back(std::move(e));
        g_raw.push_back(std::move(r));
    }
    if (g_entries.size() != count) {
        g_entries.clear();
        g_raw.clear();
        g_file.clear();
        return false;
    }
    for (int i = 0; i < (int)g_entries.size(); i++) {
        const Raw& r = g_raw[i];
        if (r.key.empty() || (int)r.key.size() > kMaxSeq) continue;
        g_lookup.emplace(Hash(r.key.data(), (int)r.key.size()), i);
        g_first.insert(r.key[0]);
        const Entry& e = g_entries[i];
        if (e.parent >= 0 && e.parent < (int)g_entries.size() && e.tone >= 1 && e.tone <= 5) g_entries[e.parent].tones[e.tone - 1] = i;
    }
    g_ready = true;
    return true;
}

bool Ready() { return g_ready; }

const std::vector<Entry>& All() { return g_entries; }

void AddToFont(ImFont* font) {
    if (!g_ready || !font) return;
    static ImFontLoader loader;
    loader.Name = "ReelPost Emoji";
    loader.FontSrcGetGlyphIndexFromCodepoint = LoaderGlyphIndex;
    loader.FontSrcContainsGlyph = LoaderContainsGlyph;
    loader.FontBakedLoadGlyph = LoaderLoadGlyph;
    ImFontConfig cfg;
    cfg.MergeMode = true;
    cfg.DstFont = font;
    cfg.FontLoader = &loader;
    snprintf(cfg.Name, sizeof(cfg.Name), "Emoji");
    ImGui::GetIO().Fonts->AddFont(&cfg);
}

std::string ToInternal(const std::string& text) {
    std::string out;
    if (!g_ready || !Convert(text.data(), text.size(), out)) return text;
    return out;
}

std::string ToExternal(const std::string& text) {
    if (!g_ready) return text;
    std::string out;
    const char* p = text.data();
    const char* end = p + text.size();
    const char* copied = p;
    bool changed = false;
    while (p < end) {
        const unsigned char c = (unsigned char)*p;
        if (c != 0xEE && c != 0xEF) { // der private Bereich beginnt in UTF-8 immer mit EE oder EF
            p++;
            continue;
        }
        unsigned cp;
        const int len = Decode(p, end, cp);
        if (IsInternal(cp)) {
            if (!changed) {
                out.reserve(text.size() + 16);
                changed = true;
            }
            out.append(copied, p);
            out += g_entries[cp - kBase].external;
            copied = p + len;
        }
        p += len;
    }
    if (!changed) return text;
    out.append(copied, end);
    return out;
}

const char* Display(const char* text) {
    if (!g_ready || !text || !text[0]) return text;
    static std::string ring[8];
    static int next = 0;
    std::string out;
    if (!Convert(text, strlen(text), out)) return text;
    std::string& slot = ring[next];
    next = (next + 1) % 8;
    slot.swap(out);
    return slot.c_str();
}

bool Normalize(char* buf, size_t size, int* cursor) {
    if (!g_ready || !buf) return false;
    const size_t len = strlen(buf);
    bool plain = true;
    for (size_t i = 0; i < len && plain; i++) plain = (unsigned char)buf[i] < 0x80;
    if (plain) return false;

    const std::string now(buf, len);
    const std::string in = ToInternal(ToExternal(now));
    if (in == now || in.size() >= size) return false;
    if (cursor) {
        const size_t c = *cursor < 0 ? 0 : (size_t)*cursor > len ? len : (size_t)*cursor;
        size_t nc = ToInternal(ToExternal(now.substr(0, c))).size();
        if (nc > in.size()) nc = in.size();
        while (nc > 0 && nc < in.size() && ((unsigned char)in[nc] & 0xC0) == 0x80) nc--;
        *cursor = (int)nc;
    }
    memcpy(buf, in.c_str(), in.size() + 1);
    return true;
}

unsigned SingleChar(unsigned codepoint) {
    if (!g_ready || codepoint < 0x2000 || !g_first.count(codepoint)) return 0;
    const int i = Find(&codepoint, 1);
    if (i < 0 || g_raw[i].needsVS) return 0;
    return kBase + (unsigned)i;
}

int IndexOf(const std::string& text) {
    if (!g_ready || text.empty()) return -1;
    const std::string in = ToInternal(text);
    unsigned cp;
    const int len = Decode(in.data(), in.data() + in.size(), cp);
    return len == (int)in.size() && IsInternal(cp) ? (int)(cp - kBase) : -1;
}

int Length(const char* text) {
    if (!text) return 0;
    int n = 0;
    const char* p = text;
    const char* end = text + strlen(text);
    const std::string ext = g_ready ? ToExternal(std::string(text, end)) : std::string();
    if (g_ready) {
        p = ext.data();
        end = p + ext.size();
    }
    while (p < end) {
        unsigned cp;
        p += Decode(p, end, cp);
        n += cp > 0xFFFF ? 2 : 1;
    }
    return n;
}

} // namespace emoji

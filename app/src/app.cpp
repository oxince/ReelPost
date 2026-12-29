// ReelPost – Zustand und Seiten der App.
#include "emoji.h"
#include "engine.h"
#include "host.h"
#include "json.hpp"
#include "player.h"
#include "ui.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

using json = nlohmann::json;
using namespace ui;

namespace {

const char* kKeys[4] = {"youtube", "tiktok", "instagram", "facebook"};
const char* kNames[4] = {"YouTube", "TikTok", "Instagram", "Facebook"};
const char* kKinds[4] = {"Shorts", "Videos", "Reels", "Reels"};

int PlatformIndex(const std::string& key) {
    for (int i = 0; i < 4; i++)
        if (key == kKeys[i]) return i;
    return -1;
}

enum Page { PageDashboard, PageCompose, PageHistory, PageAccounts };

struct HistoryEntry {
    time_t when = 0;
    std::string id; // unter dieser Nummer führt die Engine die Klicks (stats.json)
    std::string video, title;
    bool dryRun = false;
    bool scheduled = false; // kam aus „Planen“
    bool has[4] = {false, false, false, false};
    std::string status[4], url[4], error[4];
};

struct Account {
    bool known = false, loggedIn = false;
    time_t checkedAt = 0;
    // das Konto, auf dem gepostet wird (liest die Engine beim Prüfen aus)
    std::string name, handle, avatar;
    Texture tex;
    bool texTried = false;
};

struct State {
    Page page = PageDashboard;
    std::vector<HistoryEntry> history;
    Account accounts[4];
    int historyFilter = 0;

    // Entwurf
    std::string video, thumb;
    char title[128] = "";
    char caption[8192] = "";
    bool plat[4] = {true, true, true, true};
    int visibility = 0;
    float zoom = host::ZoomDefault;
    int winW = 0, winH = 0; // zuletzt benutzte Fenstergröße (0 = Standard)
    bool winMax = false;
    double zoomShownUntil = 0; // so lange zeigt die Titelleiste die Größe an
    bool dryRun = false;
    Texture videoTex, thumbTex;
    std::string videoMeta;
    double videoDur = 0;    // Länge des Videos in Sekunden (0 = noch nicht gelesen)
    double videoFps = 0;    // Bilder je Sekunde
    float volume = 1.0f;    // Lautstärke des Players
    bool muted = false;
    int aiProvider = 0;     // KI im Thumbnail-Studio: 0 = ChatGPT (Codex), 1 = Adobe Firefly
    std::string thumbLabel; // Anzeige für ein Thumbnail aus dem Studio, z. B. „Standbild 0:04,2“

    bool showRun = false;   // „Neuer Post“ zeigt den Fortschritt statt des Formulars
    bool wantConfirm = false;
    bool showLog = false;
    std::string notice;     // Hinweis unter dem Formular
    bool wasRunning = false;
    std::string lastCommand;
} s;

// TikTok Shop: Produkte, die das Konto in Videos verlinken darf (liest die Engine ohne Browserfenster aus).
struct Product {
    std::string id, title, price, source, cover;
    std::string needle; // Titel, Nummer und Preis klein geschrieben – für die Suche
    int stock = -1;
    bool available = true;
    Texture tex;
    bool texTried = false;
};
struct PickedProduct {
    std::string id;
    char name[160] = ""; // Name, der im Video erscheint
};
struct ShopState {
    bool known = false;     // Liste wurde schon einmal geladen
    bool available = false; // das Konto hat verknüpfbare Produkte
    std::string account;
    time_t fetchedAt = 0;
    int nameMax = 30;
    std::vector<Product> products;
    std::vector<PickedProduct> picked;
    char query[128] = "";
    bool wantOpen = false, focusSearch = false;
} shop;
std::atomic<bool> g_shopLoading{false}, g_shopReady{false};
int g_coverLoads = 0; // Bilder, die in diesem Bild schon geladen wurden

// Klicks (Aufrufe) der veröffentlichten Posts: holt die Engine ohne Browserfenster und legt sie in stats.json ab.
struct PlatStat {
    bool has = false;
    long long views = 0;
    bool approx = false; // die Plattform nennt nur eine gerundete Zahl
    bool hasGain = false; // bei der letzten Abfrage gab es schon einen Stand zum Vergleichen
    long long gain = 0;   // so viele Klicks kamen seit der Abfrage davor dazu
    std::string url;
};
struct StatsState {
    std::map<std::string, std::array<PlatStat, 4>> posts; // je Eintrag im Verlauf
    time_t updatedAt = 0, tried = 0;
    time_t previousAt = 0; // der Stand, auf den sich der Zuwachs bezieht
    bool failed[4] = {false, false, false, false};
    std::string error[4];
} stats;
std::atomic<bool> g_statsLoading{false}, g_statsReady{false};
std::atomic<bool> g_profilesLoading{false}, g_accountsReady{false};
std::mutex g_queryMutex; // Produktliste und Klicks teilen sich das unsichtbare Chrome – nie gleichzeitig

bool g_demo = false;
RunState g_demoRun;

bool g_demoHistory = false; // Beispieldaten für Screenshots
bool g_devRun = false;      // mit Entwicklerschaltern gestartet: keine Einstellungen speichern
bool g_uiAnimating = false;

// Codex (OpenAI): die Anmeldung der Codex-CLI auf diesem PC; darüber läuft die KI-Bildbearbeitung.
struct CodexState {
    bool known = false, installed = false, loggedIn = false;
    bool failed = false; // die Engine hat auch beim zweiten Mal nicht geantwortet
    std::string email, plan, mode, error;
} codex;
std::atomic<bool> g_codexBusy{false}, g_codexReady{false}, g_codexLogin{false}, g_codexCancel{false};
std::mutex g_codexMu;
std::string g_codexOut; // letzte Antwort der Engine

// Adobe Firefly: zweite KI für Thumbnails, über das eigene Adobe-Abo im ReelPost-Chrome (keine API).
struct FireflyState {
    bool loggedIn = false;
    std::string name, email;
} firefly;

// Thumbnail-Studio: Standbild aus dem Video wählen und per KI bearbeiten.
struct ThumbVersion {
    std::wstring path;
    std::string prompt; // Anweisung, aus der die Version entstand
    Texture tex;
};
const int kStrip = 10; // Bilder im Filmstreifen
const int kMaxRefs = 4; // Vorlagen je Bearbeitung
struct RefImage {
    std::wstring path;
    Texture tex;
};
struct ThumbStudio {
    bool wantOpen = false;
    std::string video;         // Video, zu dem Standbild und Filmstreifen gehören
    double t = 0;              // gewählte Stelle in Sekunden
    double shownT = -1;        // Stelle des gerade angezeigten Standbilds
    Texture frameTex;          // Standbild in Vorschaugröße
    Texture strip[kStrip];
    bool stripStarted = false;
    std::wstring frameFile;    // Standbild in voller Auflösung (wird erst bei Bedarf erzeugt)
    double frameFileT = -1;
    std::wstring own;          // eigenes Bild als Ausgangsbild (leer = Standbild aus dem Video)
    Texture ownTex;
    std::vector<ThumbVersion> ai; // KI-Versionen
    int sel = -1;              // -1 = Ausgangsbild, sonst Index der KI-Version
    std::vector<RefImage> refs; // Vorlagen für die KI, z. B. ein Produktfoto, das ins Bild soll
    char prompt[1200] = "";
    std::string error;
    double aiStarted = 0;
    int seq = 0; // laufende Nummer für Dateinamen
} studio;

// Layout der aktuellen Seite
float g_L = 0; // linke Kante der Inhaltsspalte (Bildschirm)
float g_W = 0; // Breite der Inhaltsspalte

// ---------------------------------------------------------------- Hilfen

std::string FileName(const std::string& path) {
    size_t p = path.find_last_of("\\/");
    return p == std::string::npos ? path : path.substr(p + 1);
}

std::string LowerExt(const std::wstring& path) {
    size_t p = path.find_last_of(L'.');
    std::string e = p == std::wstring::npos ? "" : host::Utf8(path.substr(p + 1));
    std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return (char)tolower(c); });
    return e;
}

time_t ParseIso(const std::string& iso) {
    int Y, M, D, h, m, sec;
    if (sscanf_s(iso.c_str(), "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6) return 0;
    tm t = {};
    t.tm_year = Y - 1900;
    t.tm_mon = M - 1;
    t.tm_mday = D;
    t.tm_hour = h;
    t.tm_min = m;
    t.tm_sec = sec;
    return _mkgmtime(&t);
}

std::string FormatWhen(time_t when, bool withTime = true) {
    if (!when) return "\xe2\x80\x93";
    tm t = {}, now = {};
    time_t n = time(nullptr);
    localtime_s(&t, &when);
    localtime_s(&now, &n);
    char day[32], out[64];
    const bool sameYear = t.tm_year == now.tm_year;
    if (sameYear && t.tm_yday == now.tm_yday)
        snprintf(day, sizeof(day), "Heute");
    else if (sameYear && t.tm_yday == now.tm_yday - 1)
        snprintf(day, sizeof(day), "Gestern");
    else
        snprintf(day, sizeof(day), "%02d.%02d.%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
    if (withTime)
        snprintf(out, sizeof(out), "%s, %02d:%02d", day, t.tm_hour, t.tm_min);
    else
        snprintf(out, sizeof(out), "%s", day);
    return out;
}

void Tooltip(const char* text) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(11), S(8)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, S(7));
    ImGui::PushFont(F.regular, 12.5f);
    ImGui::SetTooltip("%s", emoji::Display(text));
    ImGui::PopFont();
    ImGui::PopStyleVar(2);
}

struct StatusLook {
    const char* label;
    ImU32 color;
};

StatusLook LookFor(const std::string& state) {
    if (state == "ok") return {"Ver\xc3\xb6""ffentlicht", col::Green};
    if (state == "dry") return {"Probelauf OK", col::Blue};
    if (state == "fail") return {"Fehlgeschlagen", col::Red};
    if (state == "unconfirmed") return {"Unbest\xc3\xa4tigt", col::Amber};
    if (state == "login") return {"Nicht angemeldet", col::Red};
    if (state == "running") return {"L\xc3\xa4uft", col::Blue};
    if (state == "cancelled") return {"Abgebrochen", col::Text3};
    return {"Wartet", col::Text3};
}

// ---------------------------------------------------------------- Daten laden

// Liest einen Wert; fehlt er oder hat er einen anderen Typ (beschädigte Datei), gilt der Ersatzwert.
template <class T> T Get(const json& o, const char* key, T fallback) {
    try {
        return o.is_object() ? o.value(key, fallback) : fallback;
    } catch (const json::exception&) {
        return fallback;
    }
}
std::string Get(const json& o, const char* key, const char* fallback) { return Get(o, key, std::string(fallback)); }

void LoadAccounts() {
    for (auto& a : s.accounts) {
        host::FreeTexture(a.tex);
        a = Account();
    }
    std::ifstream f(host::DataDir() + L"\\accounts.json");
    if (!f) return;
    json j = json::parse(f, nullptr, false);
    if (!j.is_object()) return;
    for (int i = 0; i < 4; i++) {
        auto it = j.find(kKeys[i]);
        if (it == j.end() || !it->is_object()) continue;
        s.accounts[i].known = true;
        s.accounts[i].loggedIn = Get(*it, "loggedIn", false);
        s.accounts[i].checkedAt = ParseIso(Get(*it, "checkedAt", std::string()));
        auto str = [&](const char* key) { return it->contains(key) && (*it)[key].is_string() ? (*it)[key].get<std::string>() : std::string(); };
        s.accounts[i].name = str("name");
        s.accounts[i].handle = str("handle");
        s.accounts[i].avatar = str("avatar");
    }
}

void LoadFirefly() {
    firefly = FireflyState();
    std::ifstream f(host::DataDir() + L"\\firefly.json");
    json j = f ? json::parse(f, nullptr, false) : json();
    if (!j.is_object()) return;
    firefly.loggedIn = Get(j, "loggedIn", false);
    if (j.contains("name") && j["name"].is_string()) firefly.name = j["name"].get<std::string>();
    if (j.contains("email") && j["email"].is_string()) firefly.email = j["email"].get<std::string>();
}

void LoadHistory() {
    s.history.clear();
    std::ifstream f(host::DataDir() + L"\\history.jsonl");
    std::string line;
    while (f && std::getline(f, line)) {
        json j = json::parse(line, nullptr, false);
        if (!j.is_object()) continue;
        HistoryEntry e;
        e.when = ParseIso(Get(j, "time", std::string()));
        e.id = j.contains("id") && j["id"].is_string() ? j["id"].get<std::string>() : Get(j, "time", std::string());
        e.video = Get(j, "video", std::string());
        e.title = Get(j, "title", std::string());
        e.dryRun = Get(j, "dryRun", false);
        e.scheduled = j.contains("scheduledAt");
        if (j.contains("results") && j["results"].is_array()) {
            for (const auto& r : j["results"]) {
                const int i = PlatformIndex(Get(r, "platform", std::string()));
                if (i < 0) continue;
                e.has[i] = true;
                e.status[i] = Get(r, "status", std::string());
                if (r.contains("url") && r["url"].is_string()) e.url[i] = r["url"].get<std::string>();
                if (r.contains("error") && r["error"].is_string()) e.error[i] = r["error"].get<std::string>();
            }
        }
        s.history.push_back(std::move(e));
    }
    std::reverse(s.history.begin(), s.history.end()); // neueste zuerst
}

void LoadSettings() {
    std::ifstream f(host::DataDir() + L"\\app.json");
    if (!f) return;
    json j = json::parse(f, nullptr, false);
    if (!j.is_object()) return;
    s.visibility = std::clamp(Get(j, "visibility", 0), 0, 2);
    s.zoom = std::clamp(Get(j, "zoom", host::ZoomDefault), host::ZoomMin, host::ZoomMax);
    s.winW = Get(j, "windowWidth", 0);
    s.winH = Get(j, "windowHeight", 0);
    s.winMax = Get(j, "windowMaximized", false);
    s.volume = std::clamp(Get(j, "volume", 1.0f), 0.0f, 1.0f);
    s.muted = Get(j, "muted", false);
    s.aiProvider = std::clamp(Get(j, "aiProvider", 0), 0, 1);
    if (j.contains("platforms") && j["platforms"].is_array() && j["platforms"].size() == 4)
        for (int i = 0; i < 4; i++)
            if (j["platforms"][i].is_boolean()) s.plat[i] = j["platforms"][i].get<bool>();
    EmojiTone() = std::clamp(Get(j, "emojiTone", 0), 0, 5);
    if (j.contains("emojiRecent") && j["emojiRecent"].is_array())
        for (const auto& e : j["emojiRecent"])
            if (e.is_string()) EmojiRecent().push_back(e.get<std::string>());
}

void SaveSettings() {
    json j;
    j["visibility"] = s.visibility;
    j["zoom"] = s.zoom;
    int w = 0, h = 0;
    bool maximized = false;
    if (host::WindowSize(w, h, maximized)) {
        j["windowWidth"] = w;
        j["windowHeight"] = h;
        j["windowMaximized"] = maximized;
    }
    j["platforms"] = {s.plat[0], s.plat[1], s.plat[2], s.plat[3]};
    j["volume"] = s.volume;
    j["muted"] = s.muted;
    j["aiProvider"] = s.aiProvider;
    j["emojiTone"] = EmojiTone();
    j["emojiRecent"] = EmojiRecent();
    std::ofstream f(host::DataDir() + L"\\app.json");
    f << j.dump(2);
}

// ---------------------------------------------------------------- TikTok Shop

std::string Lower(const std::string& utf8) {
    std::wstring w = host::Wide(utf8);
    if (!w.empty()) CharLowerBuffW(w.data(), (DWORD)w.size());
    return host::Utf8(w);
}

// Länge, wie die Plattformen sie zählen (ein Emoji zählt dort meist zwei Zeichen oder mehr).
int Utf8Chars(const char* text) { return emoji::Length(text); }

void Utf8Truncate(char* text, int maxChars) {
    size_t len = strlen(text);
    while (len > 0 && emoji::Length(text) > maxChars) {
        len--;
        while (len > 0 && ((unsigned char)text[len] & 0xC0) == 0x80) len--; // ganzes Zeichen abschneiden
        text[len] = 0;
    }
}

// Vorschlag für den Namen im Video: der Titel, an einer Wortgrenze auf die erlaubte Länge gekürzt.
std::string ShortName(const std::string& title, int maxChars) {
    std::wstring w = host::Wide(title);
    if ((int)w.size() > maxChars) {
        const std::wstring cut = w.substr(0, maxChars + 1);
        const size_t space = cut.find_last_of(L' ');
        w = space != std::wstring::npos && (int)space >= maxChars / 2 ? cut.substr(0, space) : w.substr(0, maxChars);
        if (!w.empty() && IS_HIGH_SURROGATE(w.back())) w.pop_back(); // kein halbes Emoji stehen lassen
        while (!w.empty() && wcschr(L" ,;:&+-\u2013", w.back())) w.pop_back();
    }
    return host::Utf8(w);
}

Product* FindProduct(const std::string& id) {
    for (auto& p : shop.products)
        if (p.id == id) return &p;
    return nullptr;
}

PickedProduct* FindPicked(const std::string& id) {
    for (auto& p : shop.picked)
        if (p.id == id) return &p;
    return nullptr;
}

void TogglePicked(const Product& p) {
    for (size_t i = 0; i < shop.picked.size(); i++)
        if (shop.picked[i].id == p.id) {
            shop.picked.erase(shop.picked.begin() + i);
            return;
        }
    PickedProduct pk;
    pk.id = p.id;
    strncpy_s(pk.name, ShortName(p.title, shop.nameMax).c_str(), _TRUNCATE);
    shop.picked.push_back(pk);
}

// Lädt das Produktbild, sobald es gebraucht wird – höchstens ein paar pro Bild, damit nichts ruckelt.
const Texture& Cover(Product& p) {
    if (!p.tex.srv && !p.texTried && !p.cover.empty()) {
        if (g_coverLoads < 4) {
            g_coverLoads++;
            p.texTried = true;
            host::LoadTexture(host::Wide(p.cover), p.tex);
        }
        Animate(); // im nächsten Bild geht es weiter
    }
    return p.tex;
}

void LoadStats() {
    stats.posts.clear();
    stats.updatedAt = stats.previousAt = 0;
    for (int i = 0; i < 4; i++) {
        stats.failed[i] = false;
        stats.error[i].clear();
    }
    std::ifstream f(host::DataDir() + L"\\stats.json");
    json j = f ? json::parse(f, nullptr, false) : json();
    if (!j.is_object()) return;
    stats.updatedAt = ParseIso(Get(j, "updatedAt", std::string()));
    if (j.contains("previousAt") && j["previousAt"].is_string()) stats.previousAt = ParseIso(j["previousAt"].get<std::string>());
    if (j.contains("platforms") && j["platforms"].is_object()) {
        for (int i = 0; i < 4; i++) {
            auto it = j["platforms"].find(kKeys[i]);
            if (it == j["platforms"].end() || !it->is_object()) continue;
            stats.failed[i] = it->contains("ok") && (*it)["ok"].is_boolean() && !(*it)["ok"].get<bool>();
            if (stats.failed[i] && it->contains("error") && (*it)["error"].is_string()) stats.error[i] = (*it)["error"].get<std::string>();
        }
    }
    if (j.contains("posts") && j["posts"].is_object()) {
        for (auto it = j["posts"].begin(); it != j["posts"].end(); ++it) {
            if (!it.value().is_object()) continue;
            std::array<PlatStat, 4> row;
            for (int i = 0; i < 4; i++) {
                auto p = it.value().find(kKeys[i]);
                if (p == it.value().end() || !p->is_object() || !p->contains("views") || !(*p)["views"].is_number()) continue;
                row[i].has = true;
                row[i].views = (*p)["views"].get<long long>();
                row[i].approx = Get(*p, "approx", false);
                if (p->contains("gain") && (*p)["gain"].is_number()) {
                    row[i].hasGain = true;
                    row[i].gain = (*p)["gain"].get<long long>();
                }
                if (p->contains("url") && (*p)["url"].is_string()) row[i].url = (*p)["url"].get<std::string>();
            }
            stats.posts[it.key()] = row;
        }
    }
}

void LoadProducts() {
    for (auto& p : shop.products) host::FreeTexture(p.tex);
    shop.products.clear();
    shop.known = shop.available = false;
    std::ifstream f(host::DataDir() + L"\\tiktok-products.json");
    json j = f ? json::parse(f, nullptr, false) : json();
    if (j.is_object()) {
        auto str = [](const json& o, const char* key) {
            auto it = o.find(key);
            return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
        };
        shop.known = true;
        shop.available = Get(j, "shop", false);
        shop.fetchedAt = ParseIso(str(j, "fetchedAt"));
        if (j.contains("nameMax") && j["nameMax"].is_number_integer()) shop.nameMax = std::clamp(j["nameMax"].get<int>(), 5, 60);
        if (j.contains("account") && j["account"].is_object()) shop.account = str(j["account"], "name");
        if (j.contains("products") && j["products"].is_array()) {
            for (const auto& e : j["products"]) {
                if (!e.is_object()) continue;
                Product p;
                p.id = str(e, "id");
                p.title = str(e, "title");
                p.price = str(e, "price");
                p.source = str(e, "source");
                p.cover = str(e, "cover");
                if (e.contains("stock") && e["stock"].is_number_integer()) p.stock = e["stock"].get<int>();
                if (e.contains("available") && e["available"].is_boolean()) p.available = e["available"].get<bool>();
                p.needle = Lower(p.title + " " + p.id + " " + p.price);
                if (!p.id.empty()) shop.products.push_back(std::move(p));
            }
        }
        if (shop.products.empty()) shop.available = false;
    }
    // Auswahl behalten, soweit es die Produkte noch gibt
    shop.picked.erase(std::remove_if(shop.picked.begin(), shop.picked.end(), [](const PickedProduct& pk) { return !FindProduct(pk.id); }), shop.picked.end());
}

std::wstring EngineCli() { return engine::Tool(L"node") + L" \"" + host::ExeDir() + L"\\engine\\src\\cli.js\""; }
std::wstring Ffmpeg() { return engine::Tool(L"ffmpeg") + L" -y -loglevel error"; }

// Holt die Produktliste neu (Engine, unsichtbares Chrome). Nicht während eines Uploads – der braucht den Browser.
void RefreshProducts() {
    if (g_demo || engine::Running() || g_shopLoading.exchange(true)) return;
    std::thread([] {
        {
            std::lock_guard<std::mutex> lock(g_queryMutex);
            engine::RunCapture(EngineCli() + L" products --json", 90000);
        }
        g_shopReady = true;
        g_shopLoading = false;
        host::RequestRedraw();
    }).detach();
}

// Holt die Klicks neu (Engine, unsichtbares Chrome). Nicht während eines Uploads – der braucht den Browser.
// automatic: das Auffrischen im Hintergrund – die Engine fragt TikTok dann höchstens alle 3 Stunden ab.
void RefreshStats(bool automatic = false) {
    if (g_demo || g_demoHistory || engine::Running() || g_statsLoading.exchange(true)) return;
    stats.tried = time(nullptr);
    std::thread([automatic] {
        {
            std::lock_guard<std::mutex> lock(g_queryMutex);
            engine::RunCapture(EngineCli() + L" stats --json" + std::wstring(automatic ? L" --auto" : L""), 150000);
        }
        g_statsReady = true;
        g_statsLoading = false;
        host::RequestRedraw();
    }).detach();
}

// Liest Name und Profilbild der Konten neu (Engine, unsichtbares Chrome) – für die Seite „Konten“.
void RefreshProfiles() {
    if (g_demo || engine::Running() || g_profilesLoading.exchange(true)) return;
    std::thread([] {
        {
            std::lock_guard<std::mutex> lock(g_queryMutex);
            engine::RunCapture(EngineCli() + L" profiles --json", 90000);
        }
        g_accountsReady = true;
        g_profilesLoading = false;
        host::RequestRedraw();
    }).detach();
}

// Profilbild eines Kontos (wird beim ersten Zeichnen geladen).
const Texture& AvatarOf(Account& a) {
    if (!a.texTried) {
        a.texTried = true;
        if (!a.avatar.empty()) host::LoadTexture(host::Wide(a.avatar), a.tex);
    }
    return a.tex;
}

// Auf den Seiten mit Verlauf: Klicks auffrischen, wenn der Stand älter als eine Viertelstunde ist.
void KeepStatsFresh() {
    if (g_devRun || g_statsLoading.load() || engine::Running()) return;
    if (time(nullptr) - std::max(stats.updatedAt, stats.tried) < 15 * 60) return;
    for (const auto& e : s.history) {
        if (e.dryRun) continue;
        for (int i = 0; i < 4; i++)
            if (e.has[i] && (e.status[i] == "ok" || e.status[i] == "unconfirmed")) {
                RefreshStats(true);
                return;
            }
    }
    stats.tried = time(nullptr); // nichts Veröffentlichtes: erst in einer Viertelstunde wieder nachsehen
}

// 1936 → „1.936“
std::string Dots(long long v) {
    std::string out = std::to_string(v);
    for (int i = (int)out.size() - 3; i > 0; i -= 3) out.insert((size_t)i, ".");
    return out;
}

// Klickzahl für die schmale Spalte: genau, solange die Plattform sie genau nennt; sonst „5,9 Tsd.“ / „1,2 Mio.“
std::string FormatViews(long long v, bool approx) {
    if (v < 1000 || (!approx && v < 1000000)) return Dots(v);
    char b[32];
    const bool mio = v >= 1000000;
    snprintf(b, sizeof(b), "%.1f", (double)v / (mio ? 1e6 : 1e3));
    std::string out = b;
    if (out.size() > 2 && out.compare(out.size() - 2, 2, ".0") == 0) out.erase(out.size() - 2);
    std::replace(out.begin(), out.end(), '.', ',');
    return out + (mio ? " Mio." : " Tsd.");
}

// ---------------------------------------------------------------- Video-Vorschau (ffmpeg im Hintergrund)

std::mutex g_probeMu;
std::atomic<unsigned> g_probeGen{0};
struct ProbeResult {
    bool ready = false;
    unsigned gen = 0;
    std::wstring preview;
    std::string meta;
    double dur = 0, fps = 30;
} g_probe;

void StartProbe(const std::wstring& video) {
    const unsigned gen = ++g_probeGen;
    std::thread([video, gen] {
        std::string meta;
        const json info = json::parse(engine::RunCapture(engine::Tool(L"ffprobe") + L" -v error -select_streams v:0 -show_entries stream=width,height,avg_frame_rate:stream_side_data=rotation:format=duration -of json \"" + video + L"\""), nullptr, false);
        int w = 0, h = 0, fn = 0, fd = 0;
        double dur = 0;
        {
            if (info.is_object() && info.contains("format")) dur = atof(Get(info["format"], "duration", "0").c_str());
            if (info.is_object() && info.contains("streams") && info["streams"].is_array() && !info["streams"].empty()) {
                const json& st = info["streams"][0];
                w = Get(st, "width", 0), h = Get(st, "height", 0);
                sscanf_s(Get(st, "avg_frame_rate", "").c_str(), "%d/%d", &fn, &fd);
                // Handys speichern Hochkant oft quer mit einem Drehhinweis – angezeigt wird das gedrehte Bild
                if (st.contains("side_data_list") && st["side_data_list"].is_array())
                    for (const auto& sd : st["side_data_list"])
                        if (std::abs((int)Get(sd, "rotation", 0.0)) % 180 == 90) {
                            std::swap(w, h);
                            break;
                        }
            }
        }
        const double fps = fn > 0 && fd > 0 ? (double)fn / fd : 30.0;
        WIN32_FILE_ATTRIBUTE_DATA fa = {};
        double mb = 0;
        if (GetFileAttributesExW(video.c_str(), GetFileExInfoStandard, &fa))
            mb = (((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow) / (1024.0 * 1024.0);
        char buf[128];
        if (w > 0 && h > 0) {
            const int sec = (int)(dur + 0.5);
            snprintf(buf, sizeof(buf), "%d \xc3\x97 %d  \xc2\xb7  %d:%02d  \xc2\xb7  %.1f MB", w, h, sec / 60, sec % 60, mb);
        } else {
            snprintf(buf, sizeof(buf), "%.1f MB", mb);
        }
        meta = buf;

        const std::wstring out = host::DataDir() + L"\\preview-" + std::to_wstring(gen % 3) + L".jpg";
        DeleteFileW(out.c_str());
        engine::RunCapture(Ffmpeg() + L" -ss 0.2 -i \"" + video + L"\" -frames:v 1 -vf scale=-2:720 -q:v 3 \"" + out + L"\"");
        if (GetFileAttributesW(out.c_str()) == INVALID_FILE_ATTRIBUTES) // sehr kurze Clips: erstes Bild
            engine::RunCapture(Ffmpeg() + L" -i \"" + video + L"\" -frames:v 1 -vf scale=-2:720 -q:v 3 \"" + out + L"\"");
        {
            std::lock_guard<std::mutex> lock(g_probeMu);
            g_probe.ready = true;
            g_probe.gen = gen;
            g_probe.preview = out;
            g_probe.meta = meta;
            g_probe.dur = dur;
            g_probe.fps = fps;
        }
        host::RequestRedraw();
    }).detach();
}

void PollProbe() {
    std::lock_guard<std::mutex> lock(g_probeMu);
    if (!g_probe.ready) return;
    g_probe.ready = false;
    if (g_probe.gen != g_probeGen.load()) return; // inzwischen anderes Video gewählt
    s.videoMeta = g_probe.meta;
    s.videoDur = g_probe.dur;
    s.videoFps = g_probe.fps;
    host::LoadTexture(g_probe.preview, s.videoTex);
}

void SetVideo(const std::wstring& path) {
    s.video = host::Utf8(path);
    s.videoMeta.clear();
    s.videoDur = 0;
    player::Close();
    host::FreeTexture(s.videoTex);
    s.notice.clear();
    if (path.empty())
        ++g_probeGen;
    else
        StartProbe(path);
}

void SetThumb(const std::wstring& path) {
    host::FreeTexture(s.thumbTex);
    s.thumb.clear();
    s.thumbLabel.clear();
    if (path.empty()) return;
    if (host::LoadTexture(path, s.thumbTex))
        s.thumb = host::Utf8(path);
    else
        s.notice = "Das Bild konnte nicht gelesen werden (nur JPG oder PNG).";
}

// ---------------------------------------------------------------- Thumbnail-Studio: Arbeitsordner

// Standbilder und KI-Versionen liegen in einem eigenen Ordner, der nach dem Posten geleert wird.
std::wstring ThumbDir() {
    const std::wstring dir = host::DataDir() + (g_devRun ? L"\\thumbs-test" : L"\\thumbs");
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

bool InThumbDir(const std::string& path) {
    const std::wstring dir = ThumbDir() + L"\\", p = host::Wide(path);
    return p.size() > dir.size() && _wcsnicmp(p.c_str(), dir.c_str(), dir.size()) == 0;
}

void ClearThumbDir() {
    const std::wstring dir = ThumbDir();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

bool FileExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring Num(double v) {
    wchar_t b[32];
    swprintf_s(b, L"%.3f", v);
    return b;
}

// Zeit im Video, z. B. 0:04,2
std::string TimeText(double t) {
    const int tenths = (int)(std::max(0.0, t) * 10 + 0.5);
    char b[32];
    snprintf(b, sizeof(b), "%d:%02d,%d", tenths / 600, (tenths / 10) % 60, tenths % 10);
    return b;
}

// ---------------------------------------------------------------- Codex (KI-Bildbearbeitung)

// Sucht in den JSON-Zeilen der Engine das erste Ereignis eines Typs.
json FindEvent(const std::string& output, const char* type) {
    std::istringstream in(output);
    for (std::string line; std::getline(in, line);) {
        const json j = json::parse(line, nullptr, false);
        if (j.is_object() && Get(j, "type", "") == type) return j;
    }
    return json();
}

void RefreshCodex() {
    if (g_codexBusy.exchange(true)) return;
    std::thread([] {
        const std::string out = engine::RunCapture(EngineCli() + L" codex-status --json", 30000);
        {
            std::lock_guard<std::mutex> lock(g_codexMu);
            g_codexOut = out;
        }
        g_codexReady = true;
        g_codexBusy = false;
        host::RequestRedraw();
    }).detach();
}

// Abbruch-Datei: Die Engine sieht sie, beendet die Anmeldung und stellt die vorherige Anmeldung wieder her.
std::wstring CodexCancelFile() { return host::DataDir() + L"\\codex-anmeldung-abbruch.txt"; }

void CancelCodexLogin() {
    g_codexCancel = true;
    if (g_codexLogin.load()) std::ofstream(CodexCancelFile(), std::ios::binary) << "x";
}

// Startet die Codex-Anmeldung; der Browser öffnet sich, die App wartet im Hintergrund.
void CodexLogin() {
    if (g_codexLogin.exchange(true)) return;
    g_codexCancel = false;
    codex.error.clear();
    DeleteFileW(CodexCancelFile().c_str());
    const std::wstring cmd = EngineCli() + L" codex-login --json --cancel-file \"" + CodexCancelFile() + L"\"";
    std::thread([cmd] {
        const std::string out = engine::RunCapture(cmd, 330000, true);
        {
            std::lock_guard<std::mutex> lock(g_codexMu);
            g_codexOut = out;
        }
        g_codexReady = true;
        g_codexLogin = false;
        host::RequestRedraw();
    }).detach();
}

void PollCodex() {
    if (!g_codexReady.exchange(false)) return;
    std::string out;
    {
        std::lock_guard<std::mutex> lock(g_codexMu);
        out = g_codexOut;
    }
    const json e = FindEvent(out, "error");
    codex.error = e.is_object() && !g_codexCancel.load() ? Get(e, "message", "") : "";
    const json j = FindEvent(out, "codex");
    if (!j.is_object()) {
        // z. B. abgebrochene Anmeldung vor der ersten Abfrage: einmal nachfragen, nicht endlos (Node oder Pakete können fehlen)
        static bool retried = false;
        if (!codex.known && !retried) {
            retried = true;
            RefreshCodex();
        } else if (!codex.known)
            codex.failed = true;
        return;
    }
    codex.known = true;
    codex.installed = Get(j, "installed", false);
    codex.loggedIn = Get(j, "loggedIn", false);
    codex.email = Get(j, "email", "");
    codex.plan = Get(j, "plan", "");
    codex.mode = Get(j, "mode", "");
}

// Konto in einer Zeile, z. B. „name@mail.de  ·  ChatGPT Plus“
std::string CodexAccountText() {
    if (!codex.known) return codex.failed ? "Status nicht verfügbar" : "Wird geprüft …";
    if (!codex.installed) return "Codex-CLI ist nicht installiert";
    if (!codex.loggedIn) return "Nicht angemeldet";
    std::string plan = codex.mode == "apikey" ? "API-Schlüssel" : codex.plan.empty() ? "ChatGPT" : "ChatGPT " + codex.plan;
    if (codex.mode != "apikey" && !codex.plan.empty()) plan[8] = (char)toupper((unsigned char)plan[8]);
    return codex.email.empty() ? plan : codex.email + "  ·  " + plan;
}

// ---------------------------------------------------------------- Thumbnail-Studio: Standbilder und KI-Versionen

std::mutex g_studioMu;
std::atomic<unsigned> g_studioGen{0}; // zählt hoch, wenn das Video wechselt oder alles verworfen wird
double g_scrubWant = -1;              // zuletzt angeforderte Stelle (nur die neueste zählt)
std::wstring g_scrubVideo;
bool g_scrubBusy = false;
int g_scrubSeq = 0;
std::atomic<bool> g_scrubPending{false};
struct ScrubDone {
    bool ready = false;
    double t = 0;
    std::wstring video, file;
} g_scrubDone;
struct StripDone {
    unsigned gen;
    int index;
    std::wstring file;
};
std::vector<StripDone> g_stripDone;
std::atomic<bool> g_aiBusy{false}, g_aiCancel{false};
std::wstring g_aiCancelFile; // legt die App an, um eine laufende KI-Bearbeitung sauber zu beenden
struct AiDone {
    bool ready = false, ok = false;
    unsigned gen = 0;
    std::wstring out;
    std::string error, prompt;
} g_aiDone;
double g_devStudioT = 0; // Entwicklerschalter --studio-t=
bool g_studioOpen = false; // das Studio ist gerade zu sehen (abgelegte Bilder werden dann Vorlagen)
std::vector<std::wstring> g_devRefs; // Entwicklerschalter --studio-ref=

// Nimmt ein Foto als Vorlage für die KI auf. Die Datei selbst bleibt, wo sie ist.
bool AddRefImage(const std::wstring& path) {
    for (const auto& r : studio.refs)
        if (_wcsicmp(r.path.c_str(), path.c_str()) == 0) return true;
    if ((int)studio.refs.size() >= kMaxRefs) {
        studio.error = "Mehr als vier Vorlagen gehen nicht – entferne erst eine.";
        return false;
    }
    RefImage r;
    r.path = path;
    if (!host::LoadTexture(path, r.tex)) {
        studio.error = "Das Foto konnte nicht gelesen werden (nur JPG oder PNG).";
        return false;
    }
    studio.refs.push_back(r);
    studio.error.clear();
    return true;
}

// Holt das Standbild an der Stelle t in Vorschaugröße. Beim Ziehen zählt nur die jeweils letzte Anforderung.
void RequestScrub(double t) {
    if (studio.video.empty()) return;
    std::lock_guard<std::mutex> lock(g_studioMu);
    g_scrubWant = t;
    g_scrubVideo = host::Wide(studio.video);
    g_scrubPending = true;
    if (g_scrubBusy) return;
    g_scrubBusy = true;
    const std::wstring dir = ThumbDir();
    std::thread([dir] {
        for (;;) {
            double t;
            std::wstring video;
            int n;
            {
                std::lock_guard<std::mutex> lock(g_studioMu);
                if (g_scrubWant < 0) {
                    g_scrubBusy = false;
                    g_scrubPending = false;
                    return;
                }
                t = g_scrubWant;
                g_scrubWant = -1;
                video = g_scrubVideo;
                n = g_scrubSeq++ % 4;
            }
            const std::wstring out = dir + L"\\scrub-" + std::to_wstring(n) + L".jpg";
            DeleteFileW(out.c_str());
            engine::RunCapture(Ffmpeg() + L" -ss " + Num(t) + L" -i \"" + video + L"\" -frames:v 1 -vf scale=-2:960 -q:v 3 \"" + out + L"\"");
            {
                std::lock_guard<std::mutex> lock(g_studioMu);
                g_scrubDone.ready = true;
                g_scrubDone.t = t;
                g_scrubDone.video = video;
                g_scrubDone.file = out;
            }
            host::RequestRedraw();
        }
    }).detach();
}

// Filmstreifen: kleine Bilder gleichmäßig über das Video verteilt.
void StartStrip(const std::wstring& video, double dur) {
    const unsigned gen = g_studioGen.load();
    const std::wstring dir = ThumbDir();
    std::thread([video, dur, gen, dir] {
        for (int i = 0; i < kStrip; i++) {
            if (gen != g_studioGen.load()) return;
            const std::wstring out = dir + L"\\strip-" + std::to_wstring(gen) + L"-" + std::to_wstring(i) + L".jpg";
            engine::RunCapture(Ffmpeg() + L" -ss " + Num(dur * (i + 0.5) / kStrip) + L" -i \"" + video + L"\" -frames:v 1 -vf scale=-2:200 -q:v 4 \"" + out + L"\"");
            {
                std::lock_guard<std::mutex> lock(g_studioMu);
                g_stripDone.push_back({gen, i, out});
            }
            host::RequestRedraw();
        }
    }).detach();
}

// Bricht eine laufende KI-Bearbeitung ab: Die Engine sieht die Datei, beendet Codex und räumt dessen Reste weg.
void CancelAi() {
    g_aiCancel = true;
    if (g_aiBusy.load() && !g_aiCancelFile.empty()) std::ofstream(g_aiCancelFile, std::ios::binary) << "x";
}

// Verwirft Standbilder und KI-Versionen; deleteFiles leert zusätzlich den Arbeitsordner.
void ResetStudio(bool deleteFiles) {
    ++g_studioGen;
    {
        std::lock_guard<std::mutex> lock(g_studioMu);
        g_scrubWant = -1;
        g_scrubDone.ready = false;
        g_aiDone.ready = false;
        g_stripDone.clear();
    }
    host::FreeTexture(studio.frameTex);
    host::FreeTexture(studio.ownTex);
    for (auto& t : studio.strip) host::FreeTexture(t);
    for (auto& v : studio.ai) host::FreeTexture(v.tex);
    for (auto& r : studio.refs) host::FreeTexture(r.tex);
    studio = ThumbStudio();
    if (deleteFiles) ClearThumbDir();
    CancelAi(); // erst nach dem Leeren, damit die Abbruch-Datei liegen bleibt, bis die Engine sie gesehen hat
}

// Wählt eine Stelle im Video; das Standbild wird damit wieder zum Ausgangsbild.
void SetFrameTime(double t) {
    studio.t = std::clamp(t, 0.0, std::max(0.0, s.videoDur - 0.05));
    studio.own.clear();
    host::FreeTexture(studio.ownTex);
    studio.sel = -1;
    RequestScrub(studio.t);
}

bool SetOwnImage(const std::wstring& path) {
    Texture t;
    if (!host::LoadTexture(path, t)) {
        studio.error = "Das Bild konnte nicht gelesen werden (nur JPG oder PNG).";
        return false;
    }
    host::FreeTexture(studio.ownTex);
    studio.ownTex = t;
    studio.own = path;
    studio.sel = -1;
    studio.error.clear();
    return true;
}

// Beim Öffnen: Zustand an Video und Thumbnail des Entwurfs angleichen.
void SyncStudio() {
    if (studio.video != s.video) {
        ResetStudio(false);
        studio.video = s.video;
        studio.t = g_devStudioT;
        RequestScrub(studio.t);
    }
    for (const auto& r : g_devRefs) AddRefImage(r);
    g_devRefs.clear();
    if (!s.thumb.empty() && !InThumbDir(s.thumb) && host::Wide(s.thumb) != studio.own) SetOwnImage(host::Wide(s.thumb));
}

// Ausgangsbild in voller Auflösung: das eigene Bild oder das Standbild an der gewählten Stelle.
std::wstring BaseFile() {
    if (!studio.own.empty()) return studio.own;
    if (studio.video.empty()) return L"";
    if (!studio.frameFile.empty() && studio.frameFileT == studio.t && FileExists(studio.frameFile)) return studio.frameFile;
    const std::wstring out = ThumbDir() + L"\\standbild-" + std::to_wstring(++studio.seq) + L".png";
    engine::RunCapture(Ffmpeg() + L" -ss " + Num(studio.t) + L" -i \"" + host::Wide(studio.video) + L"\" -frames:v 1 \"" + out + L"\"", 30000);
    if (!FileExists(out)) return L"";
    studio.frameFile = out;
    studio.frameFileT = studio.t;
    return out;
}

std::wstring SelectedFile() { return studio.sel >= 0 && studio.sel < (int)studio.ai.size() ? studio.ai[studio.sel].path : BaseFile(); }

// Schickt das angezeigte Bild mit der Anweisung an die KI (ChatGPT über Codex oder Adobe Firefly); das Ergebnis wird eine neue Version.
bool g_aiFirefly = false; // die laufende bzw. letzte Bearbeitung ging an Firefly
void StartAi(bool useFirefly) {
    if (g_aiBusy.exchange(true)) return;
    g_aiFirefly = useFirefly;
    studio.error.clear();
    const std::wstring in = SelectedFile();
    if (in.empty()) {
        studio.error = "Das Ausgangsbild konnte nicht gelesen werden.";
        g_aiBusy = false;
        return;
    }
    const std::wstring dir = ThumbDir();
    const std::wstring out = dir + L"\\ki-" + std::to_wstring(++studio.seq) + L".png", promptFile = dir + L"\\anweisung.txt";
    {
        std::ofstream f(promptFile, std::ios::binary);
        f << emoji::ToExternal(studio.prompt);
    }
    g_aiCancel = false;
    g_aiCancelFile = dir + L"\\abbruch-" + std::to_wstring(studio.seq) + L".txt";
    DeleteFileW(g_aiCancelFile.c_str());
    studio.aiStarted = ImGui::GetTime();
    const unsigned gen = g_studioGen.load();
    const std::string prompt = emoji::ToExternal(studio.prompt);
    std::wstring cmd = EngineCli() + L" thumb-ai --json --image \"" + in + L"\" --out \"" + out + L"\" --prompt-file \"" + promptFile + L"\" --cancel-file \"" + g_aiCancelFile + L"\"";
    for (const auto& r : studio.refs) cmd += L" --ref \"" + r.path + L"\"";
    if (useFirefly) cmd += L" --provider firefly";
    std::thread([cmd, out, promptFile, gen, prompt, useFirefly] {
        std::string res;
        if (useFirefly) { // Firefly läuft im unsichtbaren Chrome – das teilen sich alle Hintergrund-Abfragen
            std::lock_guard<std::mutex> lock(g_queryMutex);
            res = engine::RunCapture(cmd, 420000); // Abbruch läuft über die Abbruch-Datei, damit Chrome sauber schließt
        } else {
            res = engine::RunCapture(cmd, 420000);
        }
        DeleteFileW(promptFile.c_str());
        AiDone d;
        d.ready = true;
        d.gen = gen;
        d.out = out;
        d.prompt = prompt;
        d.ok = FindEvent(res, "thumb").is_object() && FileExists(out);
        if (!d.ok && !g_aiCancel.load()) {
            const json e = FindEvent(res, "error");
            d.error = e.is_object() ? Get(e, "message", "") : "";
            if (d.error.empty()) d.error = useFirefly ? "Firefly hat kein Bild geliefert." : "ChatGPT hat kein Bild geliefert.";
        }
        {
            std::lock_guard<std::mutex> lock(g_studioMu);
            g_aiDone = d;
        }
        g_aiBusy = false;
        host::RequestRedraw();
    }).detach();
}

// Übernimmt fertige Hintergrundarbeit (Standbild, Filmstreifen, KI-Version) in die Oberfläche.
void PollStudio() {
    ScrubDone sd;
    AiDone ad;
    std::vector<StripDone> strips;
    {
        std::lock_guard<std::mutex> lock(g_studioMu);
        sd = g_scrubDone;
        g_scrubDone.ready = false;
        ad = g_aiDone;
        g_aiDone.ready = false;
        strips.swap(g_stripDone);
    }
    const unsigned gen = g_studioGen.load();
    if (sd.ready && sd.video == host::Wide(studio.video) && host::LoadTexture(sd.file, studio.frameTex)) studio.shownT = sd.t;
    for (const auto& d : strips)
        if (d.gen == gen && d.index >= 0 && d.index < kStrip) host::LoadTexture(d.file, studio.strip[d.index]);
    if (ad.ready && ad.gen == gen) {
        if (ad.ok) {
            ThumbVersion v;
            v.path = ad.out;
            v.prompt = ad.prompt;
            host::LoadTexture(v.path, v.tex);
            studio.ai.push_back(v);
            studio.sel = (int)studio.ai.size() - 1;
            studio.prompt[0] = 0;
        } else {
            studio.error = ad.error;
        }
    }
}

// Macht das angezeigte Bild zum Thumbnail des Entwurfs (JPG, höchstens 1080 × 1920).
bool ApplyStudio() {
    if (studio.sel < 0 && !studio.own.empty()) {
        SetThumb(studio.own);
        s.thumbLabel.clear();
        return !s.thumb.empty();
    }
    const std::string label = studio.sel >= 0 ? "KI-Version " + std::to_string(studio.sel + 1) : "Standbild " + TimeText(studio.t);
    const std::wstring src = SelectedFile();
    const std::wstring out = ThumbDir() + L"\\thumbnail-" + std::to_wstring(++studio.seq) + L".jpg";
    if (!src.empty())
        engine::RunCapture(Ffmpeg() + L" -i \"" + src + L"\" -vf scale=1080:1920:force_original_aspect_ratio=decrease:force_divisible_by=2:flags=lanczos -frames:v 1 -q:v 2 \"" + out + L"\"", 30000);
    if (src.empty() || !FileExists(out)) {
        studio.error = "Das Thumbnail konnte nicht erzeugt werden.";
        return false;
    }
    SetThumb(out);
    s.thumbLabel = label;
    return !s.thumb.empty();
}

void PickVideo() {
    const std::wstring f = host::OpenFileDialog(L"Video auswählen", L"Videos\0*.mp4;*.mov;*.m4v;*.webm;*.mkv;*.avi\0Alle Dateien\0*.*\0");
    if (!f.empty()) SetVideo(f);
}

// Beispieldaten für Screenshots (--demo-history)
void DemoHistory() {
    s.history.clear();
    const time_t now = time(nullptr);
    struct D {
        const char* title;
        const char* file;
        int ago;
        bool dry;
        const char* st[4];
    };
    const D rows[] = {
        {"Sommer-Rezept in 30 Sekunden", "rezept-final.mp4", 2 * 3600, false, {"ok", "ok", "ok", "ok"}},
        {"3 Fehler beim Schneiden", "schnitt-tipps.mp4", 26 * 3600, false, {"ok", "ok", "unconfirmed", "ok"}},
        {"Probelauf vor dem Launch", "launch-teaser.mp4", 3 * 86400, true, {"dry", "dry", "dry", "dry"}},
        {"Behind the Scenes", "bts-studio.mp4", 5 * 86400, false, {"ok", "fail", "ok", ""}},
        {"Studio-Tour", "studio-tour.mp4", 9 * 86400, false, {"ok", "ok", "", ""}},
    };
    const long long views[5][4] = {{412, 1936, 878, 64}, {12480, 145048, 3160, 5900}, {0, 0, 0, 0}, {2055, 0, 1204300, 0}, {7676, 334, 0, 0}};
    const long long gains[5][4] = {{38, 214, 96, 7}, {12, 1260, 0, 0}, {0, 0, 0, 0}, {0, 0, 5200, 0}, {3, 0, 0, 0}};
    stats.posts.clear();
    stats.updatedAt = now - 240;
    stats.previousAt = now - 240 - 17 * 60;
    int row = 0;
    for (const D& d : rows) {
        HistoryEntry e;
        e.id = "demo" + std::to_string(row);
        if (!d.dry) {
            auto& st = stats.posts[e.id];
            for (int i = 0; i < 4; i++) {
                if (std::string(d.st[i]) != "ok") continue;
                st[i].has = true;
                st[i].views = views[row][i];
                st[i].approx = i == 3 && views[row][i] >= 1000;
                st[i].hasGain = true;
                st[i].gain = gains[row][i];
            }
        }
        row++;
        e.when = now - d.ago;
        e.title = d.title;
        e.video = d.file;
        e.dryRun = d.dry;
        for (int i = 0; i < 4; i++) {
            if (!d.st[i][0]) continue;
            e.has[i] = true;
            e.status[i] = d.st[i];
        }
        s.history.push_back(e);
    }
}

// ---------------------------------------------------------------- Aktionen

void StartEngine(const std::string& command, const std::wstring& args) {
    std::string error;
    s.lastCommand = command;
    s.notice.clear();
    if (!engine::Start(command, args, &error)) s.notice = error;
}

json DraftJob() {
    json job;
    job["video"] = s.video;
    job["thumbnail"] = s.thumb; // leer = bewusst kein Thumbnail
    job["title"] = emoji::ToExternal(s.title);
    job["caption"] = emoji::ToExternal(s.caption);
    job["visibility"] = s.visibility == 0 ? "public" : s.visibility == 1 ? "unlisted" : "private";
    job["dryRun"] = s.dryRun;
    job["platforms"] = json::array();
    for (int i = 0; i < 4; i++)
        if (s.plat[i]) job["platforms"].push_back(kKeys[i]);

    job["tiktokProducts"] = json::array();
    if (s.plat[1])
        for (const auto& pk : shop.picked) {
            const Product* p = FindProduct(pk.id);
            job["tiktokProducts"].push_back({{"id", pk.id}, {"name", emoji::ToExternal(pk.name)}, {"source", p ? p->source : std::string("shop")}});
        }
    return job;
}

// Schreibt den Auftrag. Scheitert das, darf kein alter Auftrag liegen bleiben – sonst würde der gepostet.
bool WriteJob(const std::wstring& file, const json& job) {
    if (!DeleteFileW(file.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    std::ofstream f(file, std::ios::binary);
    f << emoji::ToExternal(job.dump(2)); // Sicherheitsnetz: nichts in innerer Emoji-Schreibweise verlässt die App
    f.close();
    return f.good();
}
const char* kJobError = "Der Auftrag ließ sich nicht speichern (Datenträger voll oder Datei gesperrt).";

void StartPost() {
    const std::wstring jobFile = host::DataDir() + L"\\job.json";
    if (!WriteJob(jobFile, DraftJob())) {
        s.notice = kJobError;
        return;
    }
    if (!g_devRun) SaveSettings(); // Selbsttests hinterlassen keine Einstellungen
    s.notice.clear();
    s.showLog = false;
    std::string error;
    s.lastCommand = "post";
    if (engine::Start("post", L"post --job \"" + jobFile + L"\"", &error))
        s.showRun = true;
    else
        s.notice = error;
}

std::string ValidateDraft() {
    if (s.video.empty()) return "Bitte ein Video ausw\xc3\xa4hlen.";
    if (!s.caption[0]) return "Bitte eine Beschreibung eingeben.";
    if (!(s.plat[0] || s.plat[1] || s.plat[2] || s.plat[3])) return "Bitte mindestens eine Plattform ausw\xc3\xa4hlen.";
    return "";
}

void ResetDraft() {
    SetVideo(L"");
    SetThumb(L"");
    s.title[0] = 0;
    s.caption[0] = 0;
    s.notice.clear();
    shop.picked.clear();
    ResetStudio(true); // Standbilder und KI-Versionen des alten Entwurfs löschen
}


// ---------------------------------------------------------------- Geplante Posts
// Die Engine legt jeden geplanten Post mit eigener Video-/Thumbnail-Kopie in %LOCALAPPDATA%\ReelPost\geplant\<id>\
// ab und trägt ihn in die Windows-Aufgabenplanung ein. Die App liest die Ordner nur und zeigt sie an.

struct Planned {
    std::string id, title, video, thumb, status, error, stepPlatform, stepMessage;
    time_t at = 0;
    bool plat[4] = {false, false, false, false};
    bool dryRun = false;
    bool alive = false; // der Prozess, der den Post gerade hochlädt, lebt noch
    int products = 0;
};
std::vector<Planned> g_planned;
std::map<std::string, Texture> g_plannedTex; // Thumbnails je geplantem Post
std::map<std::string, bool> g_plannedTexTried;
double g_plannedPolled = -100;
FILETIME g_historyStamp = {};

std::wstring PlanDir() { return host::DataDir() + L"\\geplant"; }

bool PidAlive(long long pid) {
    if (pid <= 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    CloseHandle(h);
    return alive;
}

void LoadPlanned() {
    std::vector<Planned> list;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((PlanDir() + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            std::ifstream f(PlanDir() + L"\\" + fd.cFileName + L"\\job.json");
            json j = f ? json::parse(f, nullptr, false) : json();
            if (!j.is_object()) continue;
            auto str = [&](const json& o, const char* key) { return o.contains(key) && o[key].is_string() ? o[key].get<std::string>() : std::string(); };
            Planned p;
            p.id = str(j, "id");
            if (p.id.empty()) continue;
            p.at = ParseIso(str(j, "at"));
            p.title = str(j, "title");
            if (p.title.empty()) p.title = str(j, "displayTitle"); // aus der Beschreibung abgeleitet
            p.video = str(j, "originalVideo");
            p.thumb = str(j, "thumbnail");
            p.status = str(j, "status");
            p.error = str(j, "error");
            p.dryRun = Get(j, "dryRun", false);
            if (j.contains("platforms") && j["platforms"].is_array())
                for (const auto& k : j["platforms"])
                    if (k.is_string() && PlatformIndex(k.get<std::string>()) >= 0) p.plat[PlatformIndex(k.get<std::string>())] = true;
            if (j.contains("tiktokProducts") && j["tiktokProducts"].is_array()) p.products = (int)j["tiktokProducts"].size();
            if (j.contains("pid") && j["pid"].is_number()) p.alive = PidAlive(j["pid"].get<long long>());
            if (j.contains("step") && j["step"].is_object()) {
                p.stepPlatform = str(j["step"], "platform");
                p.stepMessage = str(j["step"], "message");
            }
            list.push_back(std::move(p));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(list.begin(), list.end(), [](const Planned& a, const Planned& b) { return a.at < b.at; });
    // Bilder von Posts, die es nicht mehr gibt, freigeben
    for (auto it = g_plannedTex.begin(); it != g_plannedTex.end();) {
        const bool keep = std::any_of(list.begin(), list.end(), [&](const Planned& p) { return p.id == it->first; });
        if (keep) {
            ++it;
            continue;
        }
        host::FreeTexture(it->second);
        g_plannedTexTried.erase(it->first);
        it = g_plannedTex.erase(it);
    }
    g_planned = std::move(list);
}

// Läuft ein geplanter Post (oder wartet er auf einen anderen Upload)?
bool PlannedBusy(const Planned& p) { return (p.status == "l\xc3\xa4uft" || p.status == "wartet") && p.alive; }
bool AnyPlannedBusy() {
    for (const auto& p : g_planned)
        if (PlannedBusy(p)) return true;
    return false;
}

// Lädt gerade irgendein Prozess hoch (geplanter Post, Kommandozeile)? Die Engine legt dafür eine Sperrdatei mit ihrer PID an.
bool UploadLocked() {
    std::ifstream f(host::DataDir() + L"\\upload.lock");
    long long pid = 0;
    return f && (f >> pid) && PidAlive(pid);
}

// Alle 1,5 Sekunden: geplante Posts neu lesen; hat ein geplanter Post (ohne die App) etwas veröffentlicht,
// den Verlauf neu laden.
void PollPlanned() {
    if (ImGui::GetTime() - g_plannedPolled < 1.5) return;
    g_plannedPolled = ImGui::GetTime();
    LoadPlanned();
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!g_demoHistory && GetFileAttributesExW((host::DataDir() + L"\\history.jsonl").c_str(), GetFileExInfoStandard, &fa)) {
        // während eines Uploads kommt nach jeder Plattform ein neuer Stand – erst am Ende auswerten
        if (CompareFileTime(&fa.ftLastWriteTime, &g_historyStamp) != 0 && !UploadLocked()) {
            const bool first = g_historyStamp.dwLowDateTime == 0 && g_historyStamp.dwHighDateTime == 0;
            g_historyStamp = fa.ftLastWriteTime;
            if (!first && !engine::Running()) {
                LoadHistory();
                LoadAccounts();
                if (!g_devRun && !s.history.empty() && !s.history.front().dryRun) RefreshStats();
            }
        }
    }
}

// --- Zeitpunkt wählen

const char* kWeekdays[7] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};

// Mitternacht (Ortszeit) des Tages heute + offset
tm LocalDay(int offset) {
    time_t n = time(nullptr);
    tm t = {};
    localtime_s(&t, &n);
    t.tm_hour = t.tm_min = t.tm_sec = 0;
    t.tm_mday += offset;
    t.tm_isdst = -1;
    mktime(&t); // normalisiert Monats- und Jahreswechsel
    return t;
}

time_t PlanTime(int day, int hour, int minute) {
    tm t = LocalDay(day);
    t.tm_hour = hour;
    t.tm_min = minute;
    t.tm_isdst = -1;
    return mktime(&t);
}

// „18:30“, „18.30“, „1830“, „18“ → Stunde und Minute
bool ParseClock(const char* text, int& hour, int& minute) {
    std::string d;
    int sep = 0;
    for (const char* c = text; *c; c++) {
        if (*c >= '0' && *c <= '9') d += *c;
        else if (*c == ':' || *c == '.' || *c == ',') {
            if (sep++ || d.empty()) return false;
            d += ':';
        } else if (*c != ' ')
            return false;
    }
    int h = -1, m = 0;
    const size_t colon = d.find(':');
    if (colon != std::string::npos) {
        if (colon == 0 || colon > 2 || d.size() - colon - 1 != 2) return false;
        h = atoi(d.substr(0, colon).c_str());
        m = atoi(d.substr(colon + 1).c_str());
    } else if (d.size() == 1 || d.size() == 2) {
        h = atoi(d.c_str());
    } else if (d.size() == 3 || d.size() == 4) {
        h = atoi(d.substr(0, d.size() - 2).c_str());
        m = atoi(d.substr(d.size() - 2).c_str());
    } else
        return false;
    if (h < 0 || h > 23 || m < 0 || m > 59) return false;
    hour = h;
    minute = m;
    return true;
}

// „Heute“, „Morgen“, „Übermorgen“ oder „Freitag, 19.12.“
std::string DayLabel(const tm& t, bool weekdayToo) {
    tm day = t, today = LocalDay(0);
    day.tm_isdst = -1;
    // gerundet: an Tagen mit Zeitumstellung sind es 23 oder 25 Stunden
    const int days = (int)std::lround(difftime(mktime(&day), mktime(&today)) / 86400.0);
    char date[48];
    snprintf(date, sizeof(date), "%s, %02d.%02d.", kWeekdays[day.tm_wday], day.tm_mday, day.tm_mon + 1);
    const char* rel = days == 0 ? "Heute" : days == 1 ? "Morgen" : days == 2 ? "\xc3\x9c""bermorgen" : nullptr;
    if (!rel) return date;
    return weekdayToo ? std::string(rel) + "  \xc2\xb7  " + date : rel;
}

// Zeitpunkt eines geplanten Posts: „Heute, 18:00“ / „Freitag, 19.12., 18:00“
std::string PlannedWhen(time_t at) {
    tm t = {};
    localtime_s(&t, &at);
    tm day = t;
    day.tm_hour = day.tm_min = day.tm_sec = 0;
    char clock[16];
    snprintf(clock, sizeof(clock), "%02d:%02d", t.tm_hour, t.tm_min);
    return DayLabel(day, false) + ", " + clock;
}

// „in 2 Std. 5 Min.“, „in 3 Tagen“
std::string Until(time_t at) {
    const long long d = (long long)difftime(at, time(nullptr));
    if (d < 60) return d < -60 ? "\xc3\xbc""berf\xc3\xa4llig" : "gleich";
    const long long min = (d + 59) / 60, hours = min / 60, days = hours / 24;
    char out[48];
    if (days >= 2)
        snprintf(out, sizeof(out), "in %lld Tagen", days);
    else if (days == 1)
        snprintf(out, sizeof(out), hours % 24 ? "in 1 Tag %lld Std." : "in 1 Tag", hours % 24);
    else if (hours >= 1)
        snprintf(out, sizeof(out), min % 60 ? "in %lld Std. %lld Min." : "in %lld Std.", hours, min % 60);
    else
        snprintf(out, sizeof(out), "in %lld Min.", min);
    return out;
}

// --- Planen, jetzt posten, löschen

struct PlanUi {
    bool want = false;   // Fenster „Post planen“ öffnen
    bool close = false;  // ... und nach dem Planen wieder schließen
    int day = 0;         // 0 = heute
    char clock[8] = "";
    std::string error;   // Antwort der Engine, wenn das Planen scheiterte
} plan;
std::atomic<bool> g_planBusy{false}, g_planDone{false};
std::mutex g_planMu;
std::string g_planOut;   // letzte Antwort der Engine auf schedule-add
std::string g_planNote;  // Hinweis über der Liste „Geplant“ (z. B. Fehler beim Löschen)

struct PlanAsk {
    std::string id;
    int kind = 0; // 1 = jetzt posten, 2 = löschen
    bool want = false;
} planAsk;

void SchedulePost(time_t at) {
    if (g_planBusy.exchange(true)) return;
    const std::wstring file = host::DataDir() + L"\\plan-job.json";
    if (!WriteJob(file, DraftJob())) {
        plan.error = kJobError;
        g_planBusy = false;
        return;
    }
    tm g = {};
    gmtime_s(&g, &at);
    char iso[32];
    strftime(iso, sizeof(iso), "%Y-%m-%dT%H:%M:%SZ", &g);
    plan.error.clear();
    const std::wstring cmd = EngineCli() + L" schedule-add --job \"" + file + L"\" --at " + host::Wide(iso) + L" --json";
    std::thread([cmd] {
        // kopiert notfalls das Video – darf etwas dauern
        const std::string out = engine::RunCapture(cmd, 300000);
        {
            std::lock_guard<std::mutex> lock(g_planMu);
            g_planOut = out;
        }
        g_planDone = true;
        g_planBusy = false;
        host::RequestRedraw();
    }).detach();
}

// Antwort auf „Planen“ auswerten (Hauptthread)
void PollPlan() {
    if (!g_planDone.exchange(false)) return;
    std::string out;
    {
        std::lock_guard<std::mutex> lock(g_planMu);
        out = g_planOut;
    }
    DeleteFileW((host::DataDir() + L"\\plan-job.json").c_str());
    const json ok = FindEvent(out, "scheduled");
    if (ok.is_object()) {
        plan.close = true;
        ResetDraft(); // Video und Thumbnail liegen jetzt als Kopie beim geplanten Post
        s.page = PageDashboard;
        g_planNote.clear();
        LoadPlanned();
        return;
    }
    const json err = FindEvent(out, "error");
    plan.error = err.is_object() ? Get(err, "message", std::string()) : std::string();
    if (plan.error.empty()) plan.error = "Das Planen hat nicht geklappt (keine Antwort von der Engine).";
}

void RemovePlanned(const std::string& id) {
    const std::string out = engine::RunCapture(EngineCli() + L" schedule-remove --id " + host::Wide(id) + L" --json", 30000);
    const json err = FindEvent(out, "error");
    g_planNote = err.is_object() ? Get(err, "message", std::string()) : std::string();
    LoadPlanned();
}

// „Jetzt posten“ / „Erneut versuchen“: läuft wie ein normaler Upload mit Fortschrittsanzeige
void PostPlannedNow(const std::string& id) {
    std::string error;
    s.lastCommand = "planned";
    s.notice.clear();
    s.showLog = false;
    if (engine::Start("post", L"schedule-run --id " + host::Wide(id) + L" --now", &error)) {
        s.showRun = true;
        s.page = PageCompose;
    } else
        g_planNote = error;
}

// ---------------------------------------------------------------- Bausteine der Seiten

// Überschrift der Seite; liefert die Oberkante (Bildschirm), an der sich Aktionen rechts ausrichten.
float Header(const char* title, const char* subtitle) {
    const float top = ImGui::GetCursorScreenPos().y;
    Text(F.display, 28, col::Text, title);
    if (subtitle) Text(F.regular, 14, col::Text2, subtitle);
    Gap(subtitle ? 20.0f : 12.0f);
    return top;
}

// Setzt den Cursor für Aktionen rechts neben der Überschrift.
void HeaderActions(float top, float width) { ImGui::SetCursorScreenPos(ImVec2(g_L + g_W - width, top + S(12))); }

// Abschnitt: Versal-Beschriftung, darunter die obere Haarlinie der Liste. Liefert die Position der Beschriftung.
ImVec2 Section(const char* label) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    Label(label);
    ImGui::Dummy(ImVec2(g_W, S(10)));
    const float y = ImGui::GetCursorScreenPos().y;
    Hairline(ImGui::GetWindowDrawList(), g_L, g_L + g_W, y);
    ImGui::Dummy(ImVec2(g_W, 1));
    return p;
}

// Bild so in ein Rechteck legen, dass es dieses vollständig füllt (wie CSS „cover“).
void DrawCover(ImDrawList* dl, const Texture& t, ImVec2 a, ImVec2 b, float rounding, ImU32 tint = IM_COL32_WHITE, ImDrawFlags corners = 0) {
    if (!t.srv || t.w <= 0 || t.h <= 0) return;
    const float boxAspect = (b.x - a.x) / (b.y - a.y), imgAspect = (float)t.w / (float)t.h;
    ImVec2 uv0(0, 0), uv1(1, 1);
    if (imgAspect > boxAspect) {
        const float keep = boxAspect / imgAspect;
        uv0.x = (1 - keep) * 0.5f;
        uv1.x = 1 - uv0.x;
    } else {
        const float keep = imgAspect / boxAspect;
        uv0.y = (1 - keep) * 0.5f;
        uv1.y = 1 - uv0.y;
    }
    dl->AddImageRounded(ImTextureRef((ImTextureID)(intptr_t)t.srv), a, b, uv0, uv1, tint, rounding, corners);
}

// Lichthof: Das Video strahlt weich auf das Schwarz hinter der Vorschau ab. Gezeichnet wird eine
// vergrößerte Kopie des Bildes, die anschließend samt Umgebung weichgezeichnet wird.
ImVec2 g_previewA, g_previewB;
int g_previewFrame = -10;
bool g_playerMoving = false; // der Player spielt oder wartet auf ein Bild: weiterzeichnen
bool g_scrubResume = false;  // nach dem Ziehen am Balken weiterspielen
bool g_devPlay = false;      // Entwicklerschalter --play
double g_devSeek = -1;       // Entwicklerschalter --seek=
std::wstring g_devPlayerLog; // Entwicklerschalter --player-log=<datei>: schreibt jede halbe Sekunde den Zustand des Players

// Das Bild der Vorschau: das laufende Videobild, sonst das Standbild aus der Analyse.
const Texture& PreviewTexture() { return player::IsOpen() && player::Frame().srv && player::Video() == host::Wide(s.video) ? player::Frame() : s.videoTex; }

// Öffnet den Player für das Video des Entwurfs (erst bei der ersten Bedienung – vorher läuft kein ffmpeg).
bool EnsurePlayer() {
    if (s.video.empty() || !s.videoTex.srv || s.videoDur <= 0) return false;
    const std::wstring v = host::Wide(s.video);
    if (player::IsOpen() && player::Video() == v) return true;
    const float k = 960.0f / (float)std::max(s.videoTex.w, s.videoTex.h);
    player::SetVolume(s.volume);
    player::SetMuted(s.muted);
    player::Open(v, s.videoDur, (int)(s.videoTex.w * k + 0.5f), (int)(s.videoTex.h * k + 0.5f), s.videoFps, 0);
    return true;
}

void TogglePlay() {
    if (!EnsurePlayer()) return;
    if (player::Playing())
        player::Pause();
    else
        player::Play();
}

// 0:07
std::string ClockText(double t) {
    const int sec = (int)(std::max(0.0, t) + 0.0001);
    char b[24];
    snprintf(b, sizeof(b), "%d:%02d", sec / 60, sec % 60);
    return b;
}

void PreviewHalo(ImDrawList* dl) {
    const Texture& tex = PreviewTexture();
    if (!host::CanBlur() || !tex.srv || g_previewFrame != ImGui::GetFrameCount() - 1) return;
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float grow = S(22), reach = S(120);
    DrawCover(dl, tex, ImVec2(g_previewA.x - grow, g_previewA.y - grow), ImVec2(g_previewB.x + grow, g_previewB.y + grow), S(34), IM_COL32(255, 255, 255, 100));
    const ImVec2 a(std::max(0.0f, g_previewA.x - reach), std::max(0.0f, g_previewA.y - reach)), b(std::min(ds.x, g_previewB.x + reach), std::min(ds.y, g_previewB.y + reach));
    if (b.x <= a.x || b.y <= a.y) return;
    for (int pass = 0; pass < 2; pass++)
        if (void* tex = host::CaptureBlur(dl)) dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)tex), a, b, ImVec2(a.x / ds.x, a.y / ds.y), ImVec2(b.x / ds.x, b.y / ds.y));
}

// Kleiner runder Glas-Knopf mit Linien-Icon.
bool RoundButton(const char* id, Ico icon, ImVec2 pos, const char* tip, bool onImage = false) {
    const float d = S(26);
    ImGui::SetCursorScreenPos(pos);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(d, d));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(pos.x + d, pos.y + d);
    if (onImage) dl->AddRectFilled(pos, q, IM_COL32(0, 0, 0, 150), d * 0.5f);
    Glass(dl, pos, q, d * 0.5f, hov ? 2.4f : 1.2f, 1.0f);
    Icon(dl, ImVec2(pos.x + d * 0.5f, pos.y + d * 0.5f), 8, hov ? col::Text : col::Text2, icon, 1.4f);
    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        Tooltip(tip);
    }
    return clicked;
}

// Leere Liste: zwei ruhige Zeilen statt einer Kachel.
void EmptyRow(const char* title, const char* text) {
    const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = S(84);
    TextAt(dl, F.medium, 14, ImVec2(p.x, p.y + S(22)), col::Text2, title);
    TextAt(dl, F.regular, 13, ImVec2(p.x, p.y + S(44)), col::Text3, text);
    Hairline(dl, g_L, g_L + g_W, p.y + h);
    ImGui::Dummy(ImVec2(g_W, h + 1));
}

// Eine Zeile im Verlauf: Titel, Zeitpunkt, Klicks gesamt und je Plattform das Logo mit seinen Klicks.
void HistoryRow(const HistoryEntry& e, int index) {
    const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto found = e.dryRun ? stats.posts.end() : stats.posts.find(e.id);
    const std::array<PlatStat, 4>* st = found != stats.posts.end() ? &found->second : nullptr;
    // Zeilen mit Zuwachs seit der letzten Abfrage bekommen eine dritte Zeile unter den Klicks
    bool gains = false;
    if (st)
        for (int i = 0; i < 4; i++) gains |= e.has[i] && (*st)[i].has && (*st)[i].hasGain;
    const float w = g_W, h = gains ? S(82) : S(66);

    // rechts: je Plattform das Logo (farbig heißt „hat geklappt“), darunter die Klicks und der Zuwachs
    const float cell = S(58), iconY = p.y + S(23), numY = p.y + S(40), gainY = p.y + S(58);
    float x = p.x + w + S(6);
    long long total = 0, totalGain = 0;
    bool any = false, rounded = false;
    auto gainText = [](long long g) { return g > 0 ? "+" + Dots(g) : std::string("\xc2\xb1""0"); };
    ImGui::PushID(index);
    for (int i = 3; i >= 0; i--) {
        x -= cell;
        const ImVec2 c(x + cell * 0.5f, iconY);
        if (!e.has[i]) {
            BrandIcon(dl, c, 19, i, false, WhiteA(0.22f));
            continue;
        }
        const bool good = e.status[i] == "ok" || e.status[i] == "dry";
        const bool posted = !e.dryRun && (e.status[i] == "ok" || e.status[i] == "unconfirmed");
        const StatusLook look = LookFor(e.status[i]);
        const PlatStat* ps = st && (*st)[i].has ? &(*st)[i] : nullptr;
        BrandIcon(dl, c, 19, i, good, col::Text3);
        if (!good) {
            const ImVec2 dot(c.x + S(9), c.y + S(9));
            dl->AddCircleFilled(dot, S(5), col::Bg, 16);
            dl->AddCircleFilled(dot, S(3), look.color, 16);
        }
        if (ps) {
            const std::string num = FormatViews(ps->views, ps->approx);
            const ImVec2 ns = Measure(F.mono, 11.5f, num.c_str());
            TextAt(dl, F.mono, 11.5f, ImVec2(c.x - ns.x * 0.5f, numY), col::Text2, num.c_str());
            total += ps->views;
            any = true;
            rounded |= ps->approx;
            if (ps->hasGain) {
                const std::string gt = gainText(ps->gain);
                const ImVec2 gs = Measure(F.mono, 10.5f, gt.c_str());
                TextAt(dl, F.mono, 10.5f, ImVec2(c.x - gs.x * 0.5f, gainY), ps->gain > 0 ? col::Green : WhiteA(0.26f), gt.c_str());
                totalGain += ps->gain;
            }
        } else if (posted) {
            const ImVec2 ns = Measure(F.mono, 11.5f, "\xe2\x80\x93");
            TextAt(dl, F.mono, 11.5f, ImVec2(c.x - ns.x * 0.5f, numY), WhiteA(0.22f), "\xe2\x80\x93");
        }
        const std::string& url = !e.url[i].empty() ? e.url[i] : ps ? ps->url : e.url[i];
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + S(8)));
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##plat", ImVec2(cell, h - S(16)));
        ImGui::PopID();
        if (ImGui::IsItemHovered()) {
            std::string tip = std::string(kNames[i]) + "  \xc2\xb7  " + look.label;
            if (!e.error[i].empty()) tip += "\n" + e.error[i];
            if (ps) {
                tip += "\n" + std::string(ps->approx ? "ca. " : "") + Dots(ps->views) + (ps->views == 1 ? " Klick" : " Klicks");
                if (ps->hasGain) tip += "  \xc2\xb7  " + gainText(ps->gain) + " seit " + (stats.previousAt ? FormatWhen(stats.previousAt) : std::string("der letzten Abfrage"));
                if (ps->approx) tip += "  \xc2\xb7  " + std::string(kNames[i]) + " nennt ab 1.000 nur gerundete Zahlen";
            } else if (posted) {
                tip += g_statsLoading.load() ? "\nKlicks werden geladen \xe2\x80\xa6" : stats.failed[i] ? "\nKlicks nicht abrufbar: " + stats.error[i] : "\nNoch keine Klicks abgerufen";
            }
            if (!url.empty()) {
                tip += "\nKlicken zum \xc3\x96""ffnen";
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            Tooltip(tip.c_str());
        }
        if (clicked && !url.empty()) host::OpenExternal(host::Wide(url));
    }
    ImGui::PopID();

    // Klicks gesamt
    const float totalW = S(84);
    x -= S(14);
    if (any) {
        const std::string sum = (rounded ? "ca. " : "") + Dots(total);
        const ImVec2 ss = Measure(F.medium, 14, sum.c_str());
        TextAt(dl, F.medium, 14, ImVec2(x - ss.x, p.y + S(13)), col::Text, sum.c_str());
        const char* label = total == 1 && !rounded ? "KLICK" : "KLICKS";
        const ImVec2 ls = Measure(F.label, LabelSize, label);
        LabelAt(dl, ImVec2(x - ls.x, p.y + S(39)), label);
        if (gains) {
            const std::string gt = gainText(totalGain);
            const ImVec2 gs = Measure(F.mono, 11.5f, gt.c_str());
            TextAt(dl, F.mono, 11.5f, ImVec2(x - gs.x, gainY - S(1)), totalGain > 0 ? col::Green : WhiteA(0.26f), gt.c_str());
        }
    }
    x -= totalW;

    // Zeitpunkt
    const std::string when = FormatWhen(e.when);
    const ImVec2 ws = Measure(F.mono, 12, when.c_str());
    x -= S(18) + ws.x;
    TextAt(dl, F.mono, 12, ImVec2(x, p.y + S(15)), col::Text3, when.c_str());

    // Titel und Datei
    const float tw = x - p.x - S(24);
    const std::string title = e.title.empty() ? FileName(e.video) : e.title;
    const char* tag = e.dryRun ? "PROBELAUF" : e.scheduled ? "GEPLANT" : nullptr;
    const float tagW = tag ? TagSize(tag).x + S(10) : 0;
    const float titleW = std::min(Measure(F.medium, 14, title.c_str()).x, tw - tagW);
    TextAtEllipsis(dl, F.medium, 14, ImVec2(p.x, p.y + S(13)), col::Text, title.c_str(), tw - tagW);
    if (tag) TagAt(dl, ImVec2(p.x + titleW + S(10), p.y + S(13)), tag);
    TextAtEllipsis(dl, F.regular, 13, ImVec2(p.x, p.y + S(35)), col::Text3, FileName(e.video).c_str(), tw);

    Hairline(dl, g_L, g_L + g_W, p.y + h);
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(w, h + 1));
}

// Rechts in der Zeile der Abschnittsbeschriftung: Stand der Klicks und der Link zum Auffrischen.
void StatsStatus(ImVec2 sectionPos) {
    bool posted = false;
    for (const auto& e : s.history)
        if (!e.dryRun)
            for (int i = 0; i < 4; i++) posted |= e.has[i] && (e.status[i] == "ok" || e.status[i] == "unconfirmed");
    if (!posted) return;
    const ImVec2 back = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = sectionPos.y - S(6);
    float x = g_L + g_W;
    if (g_statsLoading.load()) {
        const char* text = "Klicks werden geladen \xe2\x80\xa6";
        const ImVec2 ts = Measure(F.medium, 13, text);
        x -= ts.x;
        TextAt(dl, F.medium, 13, ImVec2(x, y + S(4)), col::Text3, text);
        Spinner(dl, ImVec2(x - S(14), y + S(4) + ts.y * 0.5f), S(5), col::Text3);
    } else {
        const ImVec2 ls = LinkSize("Klicks aktualisieren", Ico::Refresh);
        x -= ls.x;
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        if (Link("stats", "Klicks aktualisieren", col::Text3, Ico::Refresh)) RefreshStats();
        std::string note = stats.updatedAt ? "Stand " + FormatWhen(stats.updatedAt) : "";
        // was die letzte Abfrage über alle Videos zusammen gebracht hat
        long long gained = 0;
        bool anyGain = false;
        for (const auto& e : s.history) {
            const auto it = e.dryRun ? stats.posts.end() : stats.posts.find(e.id);
            if (it == stats.posts.end()) continue;
            for (int i = 0; i < 4; i++)
                if (e.has[i] && it->second[i].has && it->second[i].hasGain) {
                    anyGain = true;
                    gained += it->second[i].gain;
                }
        }
        std::string gainNote;
        if (anyGain) {
            gainNote = (gained > 0 ? "+" + Dots(gained) : std::string("\xc2\xb1""0")) + (gained == 1 ? " Klick" : " Klicks");
            if (stats.previousAt) {
                tm a = {}, b = {};
                localtime_s(&a, &stats.previousAt);
                localtime_s(&b, &stats.updatedAt);
                char since[48];
                if (a.tm_yday == b.tm_yday && a.tm_year == b.tm_year)
                    snprintf(since, sizeof(since), " seit %02d:%02d", a.tm_hour, a.tm_min);
                else
                    snprintf(since, sizeof(since), " seit %s", FormatWhen(stats.previousAt).c_str());
                gainNote += since;
            }
        }
        ImU32 color = col::Text3;
        for (int i = 0; i < 4; i++) {
            if (!stats.failed[i]) continue;
            note = std::string(kNames[i]) + ": " + (stats.error[i].empty() ? "nicht abrufbar" : stats.error[i]);
            color = col::Amber;
            break;
        }
        if (!note.empty()) {
            const float maxW = g_W * 0.5f;
            const ImVec2 ns = Measure(F.mono, 12, note.c_str());
            const float nw = std::min(ns.x, maxW);
            x -= S(18) + nw;
            TextAtEllipsis(dl, F.mono, 12, ImVec2(x, y + S(4) + S(1)), color, note.c_str(), maxW);
            // der Zuwachs steht davor – nur wenn der Platz reicht und kein Fehler gemeldet wird
            const ImVec2 gs = Measure(F.mono, 12, gainNote.c_str());
            if (color == col::Text3 && !gainNote.empty() && x - S(16) - gs.x > sectionPos.x + S(150))
                TextAt(dl, F.mono, 12, ImVec2(x - S(16) - gs.x, y + S(4) + S(1)), gained > 0 ? col::Green : col::Text3, gainNote.c_str());
        }
    }
    ImGui::SetCursorScreenPos(back);
}

const char* AccountText(const Account& a) { return !a.known ? "Ungepr\xc3\xbc""ft" : a.loggedIn ? "Angemeldet" : "Nicht angemeldet"; }
ImU32 AccountColor(const Account& a) { return !a.known ? col::Text3 : a.loggedIn ? col::Green : col::Red; }

// ---------------------------------------------------------------- Seite: Übersicht

// ---------------------------------------------------------------- Liste „Geplant“

void PlannedRow(const Planned& p) {
    const ImVec2 pos(g_L, ImGui::GetCursorScreenPos().y);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w = g_W, h = S(72);
    ImGui::PushID(p.id.c_str());

    // Thumbnail (Hochformat) oder ein Uhr-Symbol
    const ImVec2 ta(pos.x, pos.y + S(10)), tb(pos.x + S(29), pos.y + h - S(10));
    Texture& tex = g_plannedTex[p.id];
    if (!tex.srv && !g_plannedTexTried[p.id] && !p.thumb.empty() && g_coverLoads < 2) {
        g_plannedTexTried[p.id] = true;
        g_coverLoads++;
        host::LoadTexture(host::Wide(p.thumb), tex);
    }
    if (tex.srv)
        DrawCover(dl, tex, ta, tb, S(5));
    else {
        Glass(dl, ta, tb, S(5), 0.8f, 0.6f);
        Icon(dl, ImVec2((ta.x + tb.x) * 0.5f, (ta.y + tb.y) * 0.5f), 12, col::Text3, Ico::Clock, 1.3f);
    }

    // Status
    const bool busy = PlannedBusy(p);
    const bool stale = (p.status == "l\xc3\xa4uft" || p.status == "wartet") && !p.alive; // abgebrochen
    std::string state, detail;
    ImU32 color = col::Blue;
    if (p.status == "geplant") {
        state = "Geplant";
        detail = Until(p.at);
        if (difftime(time(nullptr), p.at) > 120) {
            state = "\xc3\x9c""berf\xc3\xa4llig";
            detail = "Startet, sobald Windows die Aufgabe ausf\xc3\xbchrt";
            color = col::Amber;
        }
    } else if (busy && p.status == "wartet") {
        state = "Wartet";
        detail = "Ein anderer Upload l\xc3\xa4uft noch";
        color = col::Amber;
    } else if (busy) {
        state = "L\xc3\xa4uft";
        const int pi = PlatformIndex(p.stepPlatform);
        detail = pi >= 0 ? std::string(kNames[pi]) + "  \xc2\xb7  " + p.stepMessage : "Chrome startet \xe2\x80\xa6";
    } else if (p.status == "verpasst") {
        state = "Verpasst";
        detail = p.error.empty() ? "Der PC war zur geplanten Zeit aus." : p.error;
        color = col::Amber;
    } else if (stale) {
        state = "Unterbrochen";
        detail = "Bitte im Verlauf pr\xc3\xbc""fen, was schon online ist.";
        color = col::Red;
    } else {
        state = "Fehlgeschlagen";
        detail = p.error;
        color = col::Red;
    }

    // rechts: Aktionen
    float x = pos.x + w;
    const float linkY = pos.y + (h - LinkSize("X").y) * 0.5f;
    if (!busy) {
        const char* del = "L\xc3\xb6schen";
        const ImVec2 ds = LinkSize(del);
        x -= ds.x;
        ImGui::SetCursorScreenPos(ImVec2(x, linkY));
        if (Link("del", del, col::Text3)) planAsk = {p.id, 2, true};
        const char* go = p.status == "geplant" || p.status == "verpasst" ? "Jetzt posten" : "Erneut versuchen";
        const ImVec2 gs = LinkSize(go);
        x -= S(18) + gs.x;
        ImGui::SetCursorScreenPos(ImVec2(x, linkY));
        if (Link("now", go, col::Text2)) planAsk = {p.id, 1, true};
    } else {
        x -= S(14);
        Spinner(dl, ImVec2(x - S(4), pos.y + h * 0.5f), S(7), col::Text2);
        x -= S(14);
    }
    x -= S(28);

    // Plattformen
    for (int i = 3; i >= 0; i--) {
        if (!p.plat[i]) continue;
        x -= S(26);
        BrandIcon(dl, ImVec2(x + S(13), pos.y + h * 0.5f), 17, i, true);
    }
    x -= S(24);

    // Zeitpunkt
    const std::string when = PlannedWhen(p.at);
    const ImVec2 ws = Measure(F.mono, 12, when.c_str());
    x -= ws.x;
    TextAt(dl, F.mono, 12, ImVec2(x, pos.y + (h - ws.y) * 0.5f), col::Text, when.c_str());

    // Titel, darunter Status
    const float lx = pos.x + S(44), tw = x - lx - S(20);
    const std::string title = p.title.empty() ? FileName(p.video) : p.title;
    const float tagW = p.dryRun ? TagSize("PROBELAUF").x + S(10) : 0;
    const float titleW = std::min(Measure(F.medium, 14, title.c_str()).x, tw - tagW);
    TextAtEllipsis(dl, F.medium, 14, ImVec2(lx, pos.y + S(16)), col::Text, title.c_str(), tw - tagW);
    if (p.dryRun) TagAt(dl, ImVec2(lx + titleW + S(10), pos.y + S(16)), "PROBELAUF");
    const ImVec2 st = StatusSize(state.c_str());
    StatusAt(dl, ImVec2(lx, pos.y + S(40)), state.c_str(), color);
    if (!detail.empty()) TextAtEllipsis(dl, F.regular, 13, ImVec2(lx + st.x + S(10), pos.y + S(40)), col::Text3, detail.c_str(), tw - st.x - S(10));

    // Tooltip über Titel und Status: ganze Fehlermeldung und Datei
    ImGui::SetCursorScreenPos(ImVec2(lx, pos.y + S(8)));
    ImGui::InvisibleButton("##info", ImVec2(std::max(S(10), tw), h - S(16)));
    if (ImGui::IsItemHovered()) {
        std::string tip = FileName(p.video);
        if (p.products) tip += "\n" + std::to_string(p.products) + (p.products == 1 ? " TikTok-Shop-Produkt" : " TikTok-Shop-Produkte");
        if (!detail.empty() && state != "Geplant") tip += "\n" + detail;
        Tooltip(tip.c_str());
    }

    ImGui::PopID();
    Hairline(dl, g_L, g_L + g_W, pos.y + h);
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy(ImVec2(w, h + 1));
}

void PlannedSection() {
    if (g_planned.empty() && g_planNote.empty()) return;
    char label[48];
    snprintf(label, sizeof(label), "GEPLANT  \xc2\xb7  %d", (int)g_planned.size());
    const ImVec2 sp = Section(label);
    {
        const char* hint = "Postet automatisch \xe2\x80\x93 auch wenn ReelPost zu ist";
        const ImVec2 hs = Measure(F.regular, 12.5f, hint);
        TextAt(ImGui::GetWindowDrawList(), F.regular, 12.5f, ImVec2(g_L + g_W - hs.x, sp.y - S(1)), col::Text3, hint);
    }
    if (!g_planNote.empty()) {
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        Icon(dl, ImVec2(p.x + S(6), p.y + S(20)), 12, col::Red, Ico::Alert, 1.3f);
        TextAtEllipsis(dl, F.regular, 13, ImVec2(p.x + S(22), p.y + S(12)), col::Text, g_planNote.c_str(), g_W - S(22));
        ImGui::Dummy(ImVec2(g_W, S(40)));
    }
    for (const auto& p : g_planned) PlannedRow(p);
    Gap(40);
}

void ViewDashboard() {
    const float top = Header("\xc3\x9c""bersicht", "Ein Upload, vier Plattformen.");
    const ImVec2 after = ImGui::GetCursorScreenPos();
    HeaderActions(top, ButtonWidth("Neuer Post", Ico::Plus));
    if (Button("new", "Neuer Post", Btn::Primary, Ico::Plus)) {
        s.page = PageCompose;
        if (!engine::Running()) s.showRun = false;
    }
    ImGui::SetCursorScreenPos(after);

    // Kennzahlen
    int total = 0, week = 0, okRes = 0, allRes = 0, perPlat[4] = {0, 0, 0, 0};
    time_t lastPlat[4] = {0, 0, 0, 0};
    const time_t now = time(nullptr);
    for (const auto& e : s.history) {
        if (e.dryRun) continue;
        bool any = false;
        for (int i = 0; i < 4; i++) {
            if (!e.has[i]) continue;
            allRes++;
            if (e.status[i] == "ok") {
                okRes++;
                any = true;
                perPlat[i]++;
                if (e.when > lastPlat[i]) lastPlat[i] = e.when;
            }
        }
        if (any) {
            total++;
            if (now - e.when < 7 * 24 * 3600) week++;
        }
    }
    char v1[16], v2[16], v3[16], h3[64];
    snprintf(v1, sizeof(v1), "%d", total);
    snprintf(v2, sizeof(v2), "%d", week);
    if (allRes)
        snprintf(v3, sizeof(v3), "%d %%", (int)(100.0 * okRes / allRes + 0.5));
    else
        snprintf(v3, sizeof(v3), "\xe2\x80\x93");
    snprintf(h3, sizeof(h3), "%d von %d Uploads best\xc3\xa4tigt", okRes, allRes);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    {
        // Ein Band aus drei Spalten, nur durch Haarlinien getrennt
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        const float h = S(124), cw = g_W / 3;
        const char* labels[3] = {"VER\xc3\x96""FFENTLICHT", "LETZTE 7 TAGE", "ERFOLGSQUOTE"};
        const char* values[3] = {v1, v2, v3};
        const char* hints[3] = {"Reels insgesamt", "ver\xc3\xb6""ffentlichte Reels", allRes ? h3 : "noch keine Uploads"};
        Hairline(dl, g_L, g_L + g_W, p.y);
        for (int i = 0; i < 3; i++) {
            const float cx = p.x + (float)(int)(cw * i);
            const float x = cx + (i ? S(28) : 0);
            if (i) dl->AddRectFilled(ImVec2(cx, p.y), ImVec2(cx + 1, p.y + h), col::Line);
            LabelAt(dl, ImVec2(x, p.y + S(22)), labels[i]);
            TextAt(dl, F.display, 34, ImVec2(x, p.y + S(42)), col::Text, values[i]);
            TextAt(dl, F.regular, 13, ImVec2(x, p.y + S(88)), col::Text3, hints[i]);
        }
        Hairline(dl, g_L, g_L + g_W, p.y + h);
        ImGui::Dummy(ImVec2(g_W, h + 1));
    }

    Gap(40);
    PlannedSection();
    {
        const ImVec2 sp = Section("PLATTFORMEN");
        const ImVec2 back = ImGui::GetCursorScreenPos();
        const ImVec2 ls = LinkSize("Konten", Ico::ArrowRight);
        ImGui::SetCursorScreenPos(ImVec2(g_L + g_W - ls.x, sp.y - S(6)));
        if (Link("accounts", "Konten", col::Text3, Ico::ArrowRight)) s.page = PageAccounts;
        ImGui::SetCursorScreenPos(back);
    }
    for (int i = 0; i < 4; i++) {
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        const float h = S(54);
        const Account& a = s.accounts[i];
        BrandIcon(dl, ImVec2(p.x + S(12), p.y + h * 0.5f), 19, i, true);
        const ImVec2 ns = Measure(F.medium, 14, kNames[i]);
        TextAt(dl, F.medium, 14, ImVec2(p.x + S(38), p.y + (h - ns.y) * 0.5f), col::Text, kNames[i]);
        const ImVec2 ss = StatusSize(AccountText(a));
        StatusAt(dl, ImVec2(p.x + (float)(int)(g_W * 0.36f), p.y + (h - ss.y) * 0.5f), AccountText(a), AccountColor(a));
        char meta[96];
        if (perPlat[i])
            snprintf(meta, sizeof(meta), "%d %s  \xc2\xb7  zuletzt %s", perPlat[i], kKinds[i], FormatWhen(lastPlat[i], false).c_str());
        else
            snprintf(meta, sizeof(meta), "Noch keine %s", kKinds[i]);
        const ImVec2 ms = Measure(F.regular, 13, meta);
        TextAt(dl, F.regular, 13, ImVec2(p.x + g_W - ms.x, p.y + (h - ms.y) * 0.5f), col::Text3, meta);
        Hairline(dl, g_L, g_L + g_W, p.y + h);
        ImGui::Dummy(ImVec2(g_W, h + 1));
    }

    Gap(40);
    KeepStatsFresh();
    {
        const ImVec2 sp = Section("LETZTE POSTS");
        if (!s.history.empty()) {
            const ImVec2 back = ImGui::GetCursorScreenPos();
            const ImVec2 ls = LinkSize("Verlauf", Ico::ArrowRight);
            ImGui::SetCursorScreenPos(ImVec2(g_L + g_W - ls.x, sp.y - S(6)));
            if (Link("all", "Verlauf", col::Text3, Ico::ArrowRight)) s.page = PageHistory;
            ImGui::SetCursorScreenPos(back);
        }
    }
    if (s.history.empty()) {
        EmptyRow("Noch nichts gepostet", "Dein erstes Reel startest du \xc3\xbc""ber \xe2\x80\x9eNeuer Post\xe2\x80\x9c.");
    } else {
        const int n = (int)std::min<size_t>(5, s.history.size());
        for (int i = 0; i < n; i++) HistoryRow(s.history[i], i);
    }
    ImGui::PopStyleVar();
}

// ---------------------------------------------------------------- Seite: Verlauf

void ViewHistory() {
    const float top = Header("Verlauf", "Alle Uploads mit ihren Klicks je Plattform. Ein Klick auf ein Plattform-Symbol \xc3\xb6""ffnet den Post.");
    KeepStatsFresh();
    const ImVec2 after = ImGui::GetCursorScreenPos();
    static const char* filters[3] = {"Alle", "Ver\xc3\xb6""ffentlicht", "Probel\xc3\xa4ufe"};
    HeaderActions(top, SegmentedWidth(filters, 3));
    Segmented("##filter", filters, 3, &s.historyFilter);
    ImGui::SetCursorScreenPos(after);

    std::vector<const HistoryEntry*> rows;
    for (const auto& e : s.history)
        if (s.historyFilter == 0 || (s.historyFilter == 1 && !e.dryRun) || (s.historyFilter == 2 && e.dryRun)) rows.push_back(&e);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    char count[48];
    snprintf(count, sizeof(count), rows.size() == 1 ? "%d EINTRAG" : "%d EINTR\xc3\x84GE", (int)rows.size());
    StatsStatus(Section(count));
    if (rows.empty())
        EmptyRow("Keine Eintr\xc3\xa4ge", "Hier erscheinen deine Uploads, sobald du etwas gepostet hast.");
    else
        for (size_t i = 0; i < rows.size(); i++) HistoryRow(*rows[i], (int)i);
    ImGui::PopStyleVar();
}

// ---------------------------------------------------------------- Seite: Konten

void ViewAccounts(const RunState& run) {
    const bool busy = run.running;
    const bool checking = busy && run.command == "check";
    const bool fireflyLogin = busy && run.command == "firefly";
    const bool loggingIn = busy && (run.command == "login" || fireflyLogin);

    const float top = Header("Konten", "Einmal anmelden gen\xc3\xbcgt \xe2\x80\x93 ReelPost merkt sich die Sitzungen in einem eigenen Chrome-Profil.");
    const ImVec2 after = ImGui::GetCursorScreenPos();
    const float b1 = ButtonWidth("Status pr\xc3\xbc""fen"), b2 = ButtonWidth("Anmelden");
    HeaderActions(top, b1 + b2 + S(8));
    if (Button("check", "Status pr\xc3\xbc""fen", Btn::Secondary, Ico::None, 0, !busy)) {
        StartEngine("check", L"check");
        RefreshCodex();
    }
    ImGui::SameLine(0, S(8));
    if (Button("login", "Anmelden", Btn::Primary, Ico::None, 0, !busy)) StartEngine("login", L"login");
    ImGui::SetCursorScreenPos(after);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (loggingIn || checking) {
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        Spinner(dl, ImVec2(p.x + S(8), p.y + S(20)), S(6.5f));
        TextAt(dl, F.medium, 14, ImVec2(p.x + S(28), p.y + S(1)), col::Text, loggingIn ? "Das Login-Fenster ist ge\xc3\xb6""ffnet" : "Anmeldungen werden gepr\xc3\xbc""ft \xe2\x80\xa6");
        TextAt(dl, F.regular, 13, ImVec2(p.x + S(28), p.y + S(23)), col::Text2,
               fireflyLogin ? "Melde dich bei Adobe an und schlie\xc3\x9f""e danach das Chrome-Fenster." : loggingIn ? "Melde dich in den vier Tabs an und schlie\xc3\x9f""e danach das Chrome-Fenster." : "Chrome \xc3\xb6""ffnet sich kurz und schlie\xc3\x9ft sich von selbst wieder.");
        ImGui::Dummy(ImVec2(g_W, S(62)));
    } else if (!s.notice.empty()) {
        Text(F.regular, 13, col::Red, s.notice.c_str());
        Gap(10);
    }

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    Section("ANMELDUNGEN");
    const float accX = g_L + (float)(int)(g_W * 0.30f); // Spalte „Konto“
    for (int i = 0; i < 4; i++) {
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        const float h = S(66), mid = p.y + h * 0.5f;
        Account& a = s.accounts[i];
        BrandIcon(dl, ImVec2(p.x + S(12), mid), 19, i, true);
        const ImVec2 ns = Measure(F.medium, 14, kNames[i]);
        TextAt(dl, F.medium, 14, ImVec2(p.x + S(38), mid - ns.y * 0.5f), col::Text, kNames[i]);

        // rechts: Status, davor der Zeitpunkt der letzten Prüfung
        float right = p.x + g_W;
        auto it = run.platforms.find(kKeys[i]);
        const bool nowRunning = checking && it != run.platforms.end() && (it->second.state == "running" || it->second.state == "waiting");
        if (nowRunning) {
            Spinner(dl, ImVec2(right - S(8), mid), S(6.5f));
            right -= S(36);
        } else {
            const ImVec2 ss = StatusSize(AccountText(a));
            StatusAt(dl, ImVec2(right - ss.x, mid - ss.y * 0.5f), AccountText(a), AccountColor(a));
            right -= ss.x + S(24);
        }
        const std::string sub = a.known ? "Gepr\xc3\xbc""ft " + FormatWhen(a.checkedAt) : std::string("Noch nicht gepr\xc3\xbc""ft");
        const ImVec2 cs = Measure(F.mono, 12, sub.c_str());
        if (right - cs.x > accX + S(190)) {
            TextAt(dl, F.mono, 12, ImVec2(right - cs.x, mid - cs.y * 0.5f), col::Text3, sub.c_str());
            right -= cs.x + S(24);
        }

        // Mitte: das Konto, auf dem gepostet wird – Profilbild, Name, Kennung
        if (a.loggedIn && !(a.name.empty() && a.handle.empty())) {
            const float d = S(34);
            const ImVec2 pa(accX, mid - d * 0.5f), pb(accX + d, mid + d * 0.5f), pc(accX + d * 0.5f, mid);
            const Texture& t = AvatarOf(a);
            const std::string& title = a.name.empty() ? a.handle : a.name;
            if (t.srv) {
                DrawCover(dl, t, pa, pb, d * 0.5f);
            } else { // kein Bild: Anfangsbuchstabe
                dl->AddCircleFilled(pc, d * 0.5f, WhiteA(0.08f), 32);
                size_t n = 1;
                const size_t skip = title[0] == '@' ? 1 : 0;
                while (skip + n < title.size() && ((unsigned char)title[skip + n] & 0xC0) == 0x80) n++;
                const std::string ini = title.substr(skip, n);
                const ImVec2 is = Measure(F.medium, 14, ini.c_str());
                TextAt(dl, F.medium, 14, ImVec2(pc.x - is.x * 0.5f, pc.y - is.y * 0.5f), col::Text2, ini.c_str());
            }
            dl->AddCircle(pc, d * 0.5f, WhiteA(0.16f), 40, 1.0f);
            const float tx = accX + d + S(12), tw = right - tx;
            const bool two = !a.handle.empty() && a.handle != title;
            const ImVec2 ts = Measure(F.medium, 13.5f, title.c_str());
            TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(tx, two ? mid - ts.y + S(1) : mid - ts.y * 0.5f), col::Text, title.c_str(), tw);
            if (two) TextAtEllipsis(dl, F.regular, 12.5f, ImVec2(tx, mid + S(2)), col::Text3, a.handle.c_str(), tw);
        } else if (a.loggedIn && g_profilesLoading.load()) {
            const char* wait = "Profil wird gelesen \xe2\x80\xa6";
            const ImVec2 ws = Measure(F.regular, 13, wait);
            TextAt(dl, F.regular, 13, ImVec2(accX, mid - ws.y * 0.5f), col::Text3, wait);
            Animate();
        }
        Hairline(dl, g_L, g_L + g_W, p.y + h);
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy(ImVec2(g_W, h + 1));
    }
    ImGui::PopStyleVar();

    // KI für das Thumbnail-Studio: ChatGPT (über die Codex-Anmeldung dieses PCs) und wahlweise Adobe Firefly
    Gap(28);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    Section("KI-BILDBEARBEITUNG");
    {
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        const float h = S(66), mid = p.y + h * 0.5f;
        const bool loginRunning = g_codexLogin.load();
        BrandIcon(dl, ImVec2(p.x + S(12), mid), 19, BrandChatGPT, true);
        const ImVec2 ns = Measure(F.medium, 14, "ChatGPT");
        TextAt(dl, F.medium, 14, ImVec2(p.x + S(38), mid - ns.y * 0.5f), col::Text, "ChatGPT");
        TagAt(dl, ImVec2(p.x + S(38) + ns.x + S(10), mid - TagSize("CODEX").y * 0.5f), "CODEX", col::Text3);

        float right = p.x + g_W;
        if (loginRunning) {
            const ImVec2 ls = LinkSize("Abbrechen");
            ImGui::SetCursorScreenPos(ImVec2(right - ls.x, mid - ls.y * 0.5f));
            if (Link("cxcancel", "Abbrechen", col::Text3)) CancelCodexLogin();
            right -= ls.x + S(18);
            const char* wait = "Im Browser anmelden \xe2\x80\xa6";
            const ImVec2 ws = Measure(F.regular, 13, wait);
            TextAt(dl, F.regular, 13, ImVec2(right - ws.x, mid - ws.y * 0.5f), col::Text2, wait);
            Spinner(dl, ImVec2(right - ws.x - S(16), mid), S(6), col::Text2);
            right -= ws.x + S(32);
            Animate();
        } else if (codex.known) {
            if (codex.installed) {
                const char* act = codex.loggedIn ? "Konto wechseln" : "Verbinden";
                const ImVec2 ls = LinkSize(act);
                ImGui::SetCursorScreenPos(ImVec2(right - ls.x, mid - ls.y * 0.5f));
                if (Link("cxlogin", act, codex.loggedIn ? col::Text3 : col::Text)) CodexLogin();
                right -= ls.x + S(20);
            }
            const char* st = codex.loggedIn ? "Verbunden" : codex.installed ? "Nicht verbunden" : "Nicht installiert";
            const ImVec2 ss = StatusSize(st);
            StatusAt(dl, ImVec2(right - ss.x, mid - ss.y * 0.5f), st, codex.loggedIn ? col::Green : col::Amber);
            right -= ss.x + S(20);
        } else {
            Spinner(dl, ImVec2(right - S(8), mid), S(6.5f));
            right -= S(36);
        }
        const std::string sub = CodexAccountText();
        const ImVec2 cs = Measure(F.regular, 13, sub.c_str());
        TextAtEllipsis(dl, F.regular, 13, ImVec2(accX, mid - cs.y * 0.5f), col::Text3, sub.c_str(), right - accX);
        Hairline(dl, g_L, g_L + g_W, p.y + h);
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy(ImVec2(g_W, h + 1));
    }
    {
        // Adobe Firefly: Anmeldung im ReelPost-Chrome, bezahlt wird über das eigene Adobe-Abo
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        const float h = S(66), mid = p.y + h * 0.5f;
        BrandIcon(dl, ImVec2(p.x + S(12), mid), 19, BrandFirefly, true);
        const ImVec2 ns = Measure(F.medium, 14, "Adobe Firefly");
        TextAt(dl, F.medium, 14, ImVec2(p.x + S(38), mid - ns.y * 0.5f), col::Text, "Adobe Firefly");
        TagAt(dl, ImVec2(p.x + S(38) + ns.x + S(10), mid - TagSize("OPTIONAL").y * 0.5f), "OPTIONAL", col::Text3);

        float right = p.x + g_W;
        if (fireflyLogin) {
            const ImVec2 ls = LinkSize("Abbrechen");
            ImGui::SetCursorScreenPos(ImVec2(right - ls.x, mid - ls.y * 0.5f));
            if (Link("ffcancel", "Abbrechen", col::Text3)) engine::Cancel();
            right -= ls.x + S(18);
            const char* wait = "Im Chrome-Fenster anmelden \xe2\x80\xa6";
            const ImVec2 ws = Measure(F.regular, 13, wait);
            TextAt(dl, F.regular, 13, ImVec2(right - ws.x, mid - ws.y * 0.5f), col::Text2, wait);
            Spinner(dl, ImVec2(right - ws.x - S(16), mid), S(6), col::Text2);
            right -= ws.x + S(32);
        } else {
            if (!busy) {
                const char* act = firefly.loggedIn ? "Konto wechseln" : "Verbinden";
                const ImVec2 ls = LinkSize(act);
                ImGui::SetCursorScreenPos(ImVec2(right - ls.x, mid - ls.y * 0.5f));
                if (Link("fflogin", act, firefly.loggedIn ? col::Text3 : col::Text)) StartEngine("firefly", L"firefly-login");
                right -= ls.x + S(20);
            }
            const char* st = firefly.loggedIn ? "Verbunden" : "Nicht verbunden";
            const ImVec2 ss = StatusSize(st);
            StatusAt(dl, ImVec2(right - ss.x, mid - ss.y * 0.5f), st, firefly.loggedIn ? col::Green : col::Text3);
            right -= ss.x + S(20);
        }
        const std::string who = !firefly.email.empty() ? firefly.email : firefly.name;
        const std::string sub = firefly.loggedIn ? (who.empty() ? std::string("Adobe-Abo") : who + "  \xc2\xb7  Adobe-Abo") : std::string("L\xc3\xa4uft \xc3\xbc""ber dein Adobe-Abo im Browser \xe2\x80\x93 kein API-Schl\xc3\xbcssel");
        const ImVec2 cs = Measure(F.regular, 13, sub.c_str());
        TextAtEllipsis(dl, F.regular, 13, ImVec2(accX, mid - cs.y * 0.5f), col::Text3, sub.c_str(), right - accX);
        Hairline(dl, g_L, g_L + g_W, p.y + h);
        ImGui::SetCursorScreenPos(p);
        ImGui::Dummy(ImVec2(g_W, h + 1));
    }
    ImGui::PopStyleVar();
    if (!codex.error.empty()) {
        Gap(8);
        Text(F.regular, 13, col::Red, codex.error.c_str());
    }

    Gap(28);
    Label("DATENSCHUTZ");
    Gap(2);
    Text(F.regular, 13, col::Text2, "Passw\xc3\xb6rter gibst du nur im Browser ein. Gespeichert wird ausschlie\xc3\x9flich das Chrome-Profil auf diesem PC.");
    Text(F.regular, 13, col::Text2, "F\xc3\xbcr die KI-Bearbeitung nutzt ReelPost die Codex-Anmeldung dieses PCs (ChatGPT) oder dein Adobe-Konto (Firefly); Bild und Anweisung gehen daf\xc3\xbcr an OpenAI bzw. Adobe.");
    if (Link("folder", "Datenordner \xc3\xb6""ffnen", col::Text3, Ico::ArrowUpRight)) host::OpenExternal(host::DataDir());
}

// ---------------------------------------------------------------- Seite: Neuer Post – Formular

// Runder Knopf der Player-Leiste (ohne Rahmen, nur das Zeichen).
bool PlayerButton(const char* id, Ico icon, ImVec2 center, float alpha, const char* tip) {
    const float d = S(30);
    ImGui::SetCursorScreenPos(ImVec2(center.x - d * 0.5f, center.y - d * 0.5f));
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(d, d));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hov) dl->AddCircleFilled(center, d * 0.5f, WhiteA(0.14f * alpha), 24);
    Icon(dl, center, 11, Alpha(col::Text, alpha * (hov ? 1.0f : 0.88f)), icon, 1.4f);
    if (hov) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        Tooltip(tip);
    }
    return clicked;
}

// Die Vorschau im Hochformat – das eine Glasobjekt der Seite. Mit Video ist sie ein Player:
// Klick aufs Bild spielt ab bzw. hält an; unten Zeitbalken, Zeit, Ton.
void Preview(float pw, float ph) {
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + pw, a.y + ph);
    const float r = S(14);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::SetNextItemAllowOverlap();
    const bool clicked = ImGui::InvisibleButton("##preview", ImVec2(pw, ph));
    bool hov = ImGui::IsItemHovered();
    const bool over = ImGui::IsMouseHoveringRect(a, b); // auch über den Knöpfen auf dem Bild
    const ImVec2 end = ImGui::GetCursorScreenPos();
    const float cx = (a.x + b.x) * 0.5f, cy = (a.y + b.y) * 0.5f;
    bool removed = false, pick = false;

    if (s.video.empty()) {
        const float t = Smooth(ImGui::GetID("##previewhov"), hov ? 1.0f : 0.0f, 18.0f);
        Glass(dl, a, b, r, 0.8f + t * 0.8f, 1.0f + t * 0.4f);
        Icon(dl, ImVec2(cx, cy - S(34)), 20, col::Text, Ico::Upload, 1.5f);
        const char* l1 = "Video ablegen";
        const char* l2 = "oder klicken zum Ausw\xc3\xa4hlen";
        const char* l3 = "MP4  \xc2\xb7  9:16  \xc2\xb7  BIS 90 S";
        TextAt(dl, F.medium, 14.5f, ImVec2(cx - Measure(F.medium, 14.5f, l1).x / 2, cy - S(4)), col::Text, l1);
        TextAt(dl, F.regular, 13, ImVec2(cx - Measure(F.regular, 13, l2).x / 2, cy + S(19)), col::Text3, l2);
        LabelAt(dl, ImVec2(cx - Measure(F.label, LabelSize, l3).x / 2, b.y - S(32)), l3);
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (clicked && hov) pick = true;
    } else {
        const Texture& tex = PreviewTexture();
        const bool canPlay = s.videoTex.srv && s.videoDur > 0;
        const bool open = player::IsOpen() && player::Video() == host::Wide(s.video);
        const bool playing = open && player::Playing();
        const double dur = s.videoDur, now = open ? player::Time() : 0.0;
        dl->AddRectFilled(a, b, IM_COL32(10, 10, 10, 255), r);
        if (tex.srv) {
            g_previewA = a, g_previewB = b, g_previewFrame = ImGui::GetFrameCount();
            DrawCover(dl, tex, a, b, r);
        } else if (s.videoMeta.empty()) {
            Spinner(dl, ImVec2(cx, cy - S(20)), S(9), col::Text2);
        } else {
            const char* none = "Keine Vorschau";
            TextAt(dl, F.regular, 13, ImVec2(cx - Measure(F.regular, 13, none).x / 2, cy - S(28)), col::Text3, none);
        }

        // Bedienung blendet aus, solange das Video läuft und die Maus woanders ist
        static bool seekHeld = false, volHeld = false; // Stand des letzten Bildes
        const bool dragging = seekHeld || volHeld;
        volHeld = false;
        const float ov = Smooth(ImGui::GetID("##previewov"), (!playing || over || dragging) ? 1.0f : 0.0f, 9.0f);
        const float pad = S(14);
        const float ctrlY = b.y - S(25), barY = b.y - S(52);

        Scrim(dl, ImVec2(a.x, b.y - S(canPlay ? 156.0f : 96.0f)), b, r, 0.0f, 0.90f * (0.25f + 0.75f * ov));
        // Dateiname und Eckdaten
        const float textBase = canPlay ? b.y - S(100) : b.y - S(47);
        if (ov > 0.02f) {
            TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(a.x + pad, textBase), Alpha(col::Text, ov), FileName(s.video).c_str(), pw - pad * 2);
            TextAtEllipsis(dl, F.mono, 11.5f, ImVec2(a.x + pad, textBase + S(20)), WhiteA(0.62f * ov), s.videoMeta.empty() ? "Wird gelesen \xe2\x80\xa6" : s.videoMeta.c_str(), pw - pad * 2);
        }

        if (canPlay) {
            // Zeitbalken
            const float x0 = a.x + pad, x1 = b.x - pad;
            ImGui::SetCursorScreenPos(ImVec2(x0 - S(4), barY - S(9)));
            ImGui::InvisibleButton("##seek", ImVec2(x1 - x0 + S(8), S(18)));
            const bool barHov = ImGui::IsItemHovered(), barActive = ImGui::IsItemActive();
            seekHeld = barActive;
            if (ImGui::IsItemActivated()) {
                EnsurePlayer();
                g_scrubResume = player::Playing();
                player::Pause();
            }
            double shown = now;
            if (barActive) {
                const double t = std::clamp((double)((ImGui::GetIO().MousePos.x - x0) / (x1 - x0)), 0.0, 1.0) * dur;
                if (fabs(t - player::Time()) > 0.03) player::Seek(t);
                shown = t;
            }
            if (ImGui::IsItemDeactivated() && g_scrubResume) player::Play();
            if (barHov || barActive) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const float grow = Smooth(ImGui::GetID("##seekhov"), barHov || barActive ? 1.0f : 0.0f, 20.0f);
            const float th = S(3) + grow * S(2), frac = dur > 0 ? (float)std::clamp(shown / dur, 0.0, 1.0) : 0.0f;
            const float px = x0 + (x1 - x0) * frac;
            const float lineA = 0.35f + 0.65f * ov; // beim Abspielen bleibt eine feine Linie stehen
            dl->AddRectFilled(ImVec2(x0, barY - th * 0.5f), ImVec2(x1, barY + th * 0.5f), WhiteA(0.24f * lineA), th * 0.5f);
            if (px > x0 + 1) dl->AddRectFilled(ImVec2(x0, barY - th * 0.5f), ImVec2(px, barY + th * 0.5f), WhiteA(0.95f * lineA), th * 0.5f);
            if (grow > 0.02f) dl->AddCircleFilled(ImVec2(px, barY), S(6) * grow, IM_COL32_WHITE, 20);
            if (barHov && !barActive) {
                const double t = std::clamp((double)((ImGui::GetIO().MousePos.x - x0) / (x1 - x0)), 0.0, 1.0) * dur;
                Tooltip(ClockText(t).c_str());
            }

            if (ov > 0.02f) {
                // links: Abspielen/Anhalten und die Zeit
                const bool ended = open && player::Ended();
                if (PlayerButton("##play", playing ? Ico::Pause : ended ? Ico::Replay : Ico::Play, ImVec2(a.x + pad + S(9), ctrlY), ov, playing ? "Anhalten (Leertaste)" : ended ? "Noch einmal abspielen (Leertaste)" : "Abspielen (Leertaste)")) TogglePlay();
                const std::string time = ClockText(shown) + " / " + ClockText(dur);
                const ImVec2 ts = Measure(F.mono, 11.5f, time.c_str());
                TextAt(dl, F.mono, 11.5f, ImVec2(a.x + pad + S(32), ctrlY - ts.y * 0.5f), WhiteA(0.78f * ov), time.c_str());

                // rechts: Ton an/aus, daneben die Lautstärke (wenn die Vorschau breit genug ist)
                const float muteX = b.x - pad - S(9);
                if (PlayerButton("##mute", s.muted || s.volume <= 0.001f ? Ico::Mute : Ico::Volume, ImVec2(muteX, ctrlY), ov, s.muted ? "Ton einschalten (M)" : "Ton ausschalten (M)")) {
                    s.muted = !s.muted;
                    if (!s.muted && s.volume <= 0.001f) s.volume = 0.6f;
                    player::SetMuted(s.muted);
                    player::SetVolume(s.volume);
                    if (!g_devRun) SaveSettings();
                }
                const float volW = S(52), vx1 = muteX - S(22), vx0 = vx1 - volW;
                if (vx0 > a.x + pad + S(32) + ts.x + S(14)) {
                    ImGui::SetCursorScreenPos(ImVec2(vx0 - S(4), ctrlY - S(9)));
                    ImGui::InvisibleButton("##vol", ImVec2(volW + S(8), S(18)));
                    const bool vh = ImGui::IsItemHovered(), va = ImGui::IsItemActive();
                    volHeld = va;
                    if (va) {
                        s.volume = std::clamp((ImGui::GetIO().MousePos.x - vx0) / volW, 0.0f, 1.0f);
                        s.muted = false;
                        player::SetVolume(s.volume);
                        player::SetMuted(false);
                    }
                    if (ImGui::IsItemDeactivated() && !g_devRun) SaveSettings();
                    if (vh || va) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    const float level = s.muted ? 0.0f : s.volume, vxp = vx0 + volW * level;
                    dl->AddRectFilled(ImVec2(vx0, ctrlY - S(1.5f)), ImVec2(vx1, ctrlY + S(1.5f)), WhiteA(0.24f * ov), S(1.5f));
                    if (vxp > vx0 + 1) dl->AddRectFilled(ImVec2(vx0, ctrlY - S(1.5f)), ImVec2(vxp, ctrlY + S(1.5f)), WhiteA(0.92f * ov), S(1.5f));
                    dl->AddCircleFilled(ImVec2(vxp, ctrlY), S(vh || va ? 5.0f : 4.0f), Alpha(IM_COL32_WHITE, ov), 16);
                    if (vh && !va) Tooltip("Lautst\xc3\xa4rke");
                }
            }

            // Mitte: großer Abspielknopf, solange nichts läuft; Wartezeichen nach einem Sprung
            if (open && player::Waiting() && (playing || barActive)) {
                Spinner(dl, ImVec2(cx, cy - S(10)), S(11), col::Text);
            } else if (!playing && !barActive) {
                const float d = S(58);
                const ImVec2 pc(cx, cy - S(10)), pa(pc.x - d * 0.5f, pc.y - d * 0.5f), pb(pc.x + d * 0.5f, pc.y + d * 0.5f);
                const float ph2 = Smooth(ImGui::GetID("##bigplay"), hov ? 1.0f : 0.0f, 18.0f);
                dl->AddCircleFilled(pc, d * 0.5f, IM_COL32(0, 0, 0, (int)(110 + 30 * ph2)), 40);
                Glass(dl, pa, pb, d * 0.5f, 1.4f + ph2 * 1.2f, 1.1f);
                Icon(dl, ImVec2(pc.x + (open && player::Ended() ? 0 : S(2)), pc.y), 17, col::Text, open && player::Ended() ? Ico::Replay : Ico::Play, 1.8f);
            }
        }

        Glass(dl, a, b, r, 0, 1.25f); // nur die Lichtkante
        // oben rechts: anderes Video wählen, Video entfernen
        if (RoundButton("##rem", Ico::Close, ImVec2(b.x - S(26) - S(10), a.y + S(10)), "Video entfernen", true)) removed = true;
        if (ImGui::IsItemHovered()) hov = false;
        if (RoundButton("##other", Ico::Upload, ImVec2(b.x - S(26) * 2 - S(16), a.y + S(10)), "Anderes Video w\xc3\xa4hlen", true)) pick = true;
        if (ImGui::IsItemHovered()) hov = false;

        if (canPlay) {
            if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (clicked && hov) TogglePlay();
            // Tastatur: Leertaste spielt/hält an, Pfeile springen, M schaltet den Ton – nicht, während man tippt oder ein Dialog offen ist
            if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
                if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) TogglePlay();
                const int step = (ImGui::IsKeyPressed(ImGuiKey_RightArrow) ? 1 : 0) - (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) ? 1 : 0);
                if (step && EnsurePlayer()) player::Seek(player::Time() + step * 2.0);
                if (ImGui::IsKeyPressed(ImGuiKey_M, false)) {
                    s.muted = !s.muted;
                    player::SetMuted(s.muted);
                    if (!g_devRun) SaveSettings();
                }
            }
        } else if (clicked && hov) {
            pick = true; // ohne lesbares Video bleibt der Klick „anderes Video wählen“
        }
    }
    if (removed)
        SetVideo(L"");
    else if (pick)
        PickVideo();
    ImGui::SetCursorScreenPos(end);
}

// Thumbnail als Feld: Miniatur, Name, rechts „Erstellen“ bzw. Entfernen. Ein Klick öffnet das Thumbnail-Studio.
void ThumbField(float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    const bool has = !s.thumb.empty();
    // Die Fläche des Entfernen-Knopfs rechts bleibt ausgespart
    const bool clicked = ImGui::InvisibleButton("##thumb", ImVec2(has ? w - S(40) : w, h));
    bool hov = ImGui::IsItemHovered();
    const float t = Smooth(ImGui::GetID("##thumbon"), has ? 1.0f : 0.0f, 20.0f);
    const float th = Smooth(ImGui::GetID("##thumbhov"), hov ? 1.0f : 0.0f, 22.0f);
    Glass(dl, p, q, S(8), t * 1.5f + th * 0.6f, 0.45f + t * 0.8f + th * 0.25f);

    const float mid = p.y + h * 0.5f, ih = h - S(14), iw = (float)(int)(ih * 9.0f / 16.0f);
    const ImVec2 ia(p.x + S(20) - iw * 0.5f, mid - ih * 0.5f), ib(ia.x + iw, ia.y + ih);
    bool removed = false;
    float right = q.x - S(14);
    if (has) {
        if (s.thumbTex.srv) {
            DrawCover(dl, s.thumbTex, ia, ib, S(3));
            dl->AddRect(ia, ib, WhiteA(0.16f), S(3));
        }
        if (RoundButton("##clear", Ico::Close, ImVec2(q.x - S(7) - S(26), mid - S(13)), "Thumbnail entfernen")) removed = true;
        if (ImGui::IsItemHovered()) hov = false;
        right = q.x - S(7) - S(26) - S(10);
        const std::string name = s.thumbLabel.empty() ? FileName(s.thumb) : s.thumbLabel;
        const ImVec2 ns = Measure(F.medium, 13.5f, name.c_str());
        TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(p.x + S(38), mid - ns.y * 0.5f), col::Text, name.c_str(), right - (p.x + S(38)));
        if (hov) {
            char tip[96];
            snprintf(tip, sizeof(tip), "%d × %d  ·  klicken zum Ändern oder Bearbeiten", s.thumbTex.w, s.thumbTex.h);
            Tooltip(tip);
        }
    } else {
        Icon(dl, ImVec2(p.x + S(20), mid), 13, col::Text3, Ico::Image, 1.3f);
        const char* action = "Erstellen";
        const ImVec2 as = Measure(F.medium, 13, action);
        TextAt(dl, F.medium, 13, ImVec2(right - as.x, mid - as.y * 0.5f), hov ? col::Text : col::Text2, action);
        right -= as.x + S(12);
        const char* none = "Standbild oder eigenes Bild";
        const ImVec2 ns = Measure(F.medium, 13.5f, none);
        TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(p.x + S(38), mid - ns.y * 0.5f), hov ? col::Text2 : col::Text3, none, right - (p.x + S(38)));
    }
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (removed)
        SetThumb(L"");
    else if (clicked && hov)
        studio.wantOpen = true;
}

// TikTok Shop als Feld: zeigt die verknüpften Produkte; ein Klick öffnet die Auswahl.
void ShopField(float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
    const bool enabled = s.plat[1];
    const int n = (int)shop.picked.size();
    // Die Fläche des Entfernen-Knopfs rechts bleibt ausgespart
    const bool clicked = ImGui::InvisibleButton("##shop", ImVec2(enabled && n ? w - S(40) : w, h));
    const bool over = ImGui::IsItemHovered();
    bool hov = over && enabled;
    const float t = Smooth(ImGui::GetID("##shopon"), enabled && n ? 1.0f : 0.0f, 20.0f);
    const float th = Smooth(ImGui::GetID("##shophov"), hov ? 1.0f : 0.0f, 22.0f);
    Glass(dl, p, q, S(8), t * 1.5f + th * 0.6f, (enabled ? 0.45f : 0.25f) + t * 0.8f + th * 0.25f);
    const float mid = p.y + h * 0.5f, tx = p.x + S(38);

    if (!enabled) {
        Icon(dl, ImVec2(p.x + S(20), mid), 13, Alpha(col::Text3, 0.6f), Ico::Bag, 1.3f);
        const char* off = "TikTok ist abgew\xc3\xa4hlt";
        const ImVec2 os = Measure(F.medium, 13.5f, off);
        TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(tx, mid - os.y * 0.5f), Alpha(col::Text3, 0.7f), off, q.x - S(14) - tx);
        if (over) Tooltip("Produkte lassen sich nur verkn\xc3\xbcpfen, wenn TikTok ausgew\xc3\xa4hlt ist.");
        return;
    }

    bool cleared = false;
    if (n == 0) {
        Icon(dl, ImVec2(p.x + S(20), mid), 13, hov ? col::Text2 : col::Text3, Ico::Bag, 1.3f);
        const char* action = "W\xc3\xa4hlen";
        const ImVec2 as = Measure(F.medium, 13, action);
        const float right = q.x - S(14) - as.x;
        TextAt(dl, F.medium, 13, ImVec2(right, mid - as.y * 0.5f), hov ? col::Text : col::Text2, action);
        const char* none = "Produkte verkn\xc3\xbcpfen";
        const ImVec2 ns = Measure(F.medium, 13.5f, none);
        TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(tx, mid - ns.y * 0.5f), hov ? col::Text2 : col::Text3, none, right - S(12) - tx);
    } else {
        // bis zu drei Produktbilder, dann Name bzw. Anzahl
        const float cs = h - S(14);
        float cx = p.x + S(8);
        for (int i = 0; i < n && i < 3; i++) {
            const ImVec2 ca(cx, mid - cs * 0.5f), cb(cx + cs, mid + cs * 0.5f);
            dl->AddRectFilled(ca, cb, IM_COL32(22, 22, 22, 255), S(4));
            if (Product* pr = FindProduct(shop.picked[i].id)) DrawCover(dl, Cover(*pr), ca, cb, S(4));
            dl->AddRect(ca, cb, WhiteA(0.14f), S(4));
            cx += cs + S(4);
        }
        if (RoundButton("##shopclear", Ico::Close, ImVec2(q.x - S(7) - S(26), mid - S(13)), "Alle Produktlinks entfernen")) cleared = true;
        if (ImGui::IsItemHovered()) hov = false;
        char text[200];
        if (n == 1)
            snprintf(text, sizeof(text), "%s", shop.picked[0].name[0] ? shop.picked[0].name : "1 Produkt");
        else
            snprintf(text, sizeof(text), "%d Produkte", n);
        const ImVec2 ts = Measure(F.medium, 13.5f, text);
        TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(cx + S(6), mid - ts.y * 0.5f), col::Text, text, q.x - S(7) - S(26) - S(10) - (cx + S(6)));
        if (hov) Tooltip("Klicken, um die Auswahl zu \xc3\xa4ndern");
    }
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (cleared)
        shop.picked.clear();
    else if (clicked && hov)
        shop.wantOpen = true;
}

// Auswahl der TikTok-Shop-Produkte: suchen, an- und abwählen, Namen für das Video festlegen.
void ProductPicker() {
    if (shop.wantOpen) {
        ImGui::OpenPopup("##products");
        shop.wantOpen = false;
        shop.focusSearch = true;
        if (time(nullptr) - shop.fetchedAt > 300) RefreshProducts(); // älter als fünf Minuten: im Hintergrund auffrischen
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float barH = S(52);
    const float W = std::min(S(780), vp->Size.x - S(64)), H = std::min(S(700), vp->Size.y - barH - S(44));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + barH + (vp->Size.y - barH) * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(W, H));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::BeginPopupModal("##products", nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 a = ImGui::GetWindowPos(), b(a.x + W, a.y + H);
        dl->PushClipRectFullScreen();
        Frost(dl, vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), 0, 0.58f);
        dl->AddRectFilled(a, b, IM_COL32(11, 11, 11, 236), S(14));
        Glass(dl, a, b, S(14), 0.5f, 1.15f);
        dl->PopClipRect();

        const float pad = S(26), x0 = a.x + pad, x1 = b.x - pad;
        const bool loading = g_shopLoading.load();
        bool close = ImGui::IsKeyPressed(ImGuiKey_Escape, false);

        // Treffer der Suche: alle Wörter müssen vorkommen
        std::vector<std::string> words;
        {
            std::istringstream in(Lower(emoji::ToExternal(shop.query)));
            for (std::string wd; in >> wd;) words.push_back(wd);
        }
        std::vector<Product*> hits;
        for (auto& p : shop.products) {
            bool ok = true;
            for (const auto& wd : words)
                if (p.needle.find(wd) == std::string::npos) {
                    ok = false;
                    break;
                }
            if (ok) hits.push_back(&p);
        }

        // Kopf
        float y = a.y + S(22);
        TextAt(dl, F.display, 20, ImVec2(x0, y), col::Text, "TikTok-Shop-Produkte");
        if (RoundButton("##pclose", Ico::Close, ImVec2(x1 - S(26), y), "Schlie\xc3\x9f""en (Esc)")) close = true;
        y += S(32);
        char sub[200];
        const std::string who = shop.account.empty() ? std::string("Dein Shop") : "@" + shop.account;
        if (words.empty())
            snprintf(sub, sizeof(sub), "%s  \xc2\xb7  %d Produkte", who.c_str(), (int)shop.products.size());
        else
            snprintf(sub, sizeof(sub), "%s  \xc2\xb7  %d von %d Produkten", who.c_str(), (int)hits.size(), (int)shop.products.size());
        const ImVec2 ss = Measure(F.regular, 13, sub);
        TextAt(dl, F.regular, 13, ImVec2(x0, y), col::Text2, sub);
        if (loading) {
            Spinner(dl, ImVec2(x0 + ss.x + S(22), y + ss.y * 0.5f), S(5), col::Text2);
            TextAt(dl, F.regular, 13, ImVec2(x0 + ss.x + S(34), y), col::Text3, "wird aktualisiert \xe2\x80\xa6");
        } else {
            ImGui::SetCursorScreenPos(ImVec2(x0 + ss.x + S(14), y - S(4)));
            if (Link("prefresh", "Aktualisieren", col::Text3)) RefreshProducts();
        }
        y += S(30);

        // Suche
        ImGui::SetCursorScreenPos(ImVec2(x0, y));
        if (shop.focusSearch) {
            ImGui::SetKeyboardFocusHere();
            shop.focusSearch = false;
        }
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(S(38), ImGui::GetStyle().FramePadding.y));
        InputLine("##pquery", "Suchen nach Name oder Produktnummer", shop.query, sizeof(shop.query), x1 - x0);
        ImGui::PopStyleVar();
        const ImVec2 qa = ImGui::GetItemRectMin(), qb = ImGui::GetItemRectMax();
        Icon(dl, ImVec2(qa.x + S(19), (qa.y + qb.y) * 0.5f), 12, col::Text3, Ico::Search, 1.4f);
        y = qb.y + S(12);

        // Liste
        const float footerH = S(68), inset = S(12);
        const float listH = b.y - footerH - y;
        std::string toggled;
        ImGui::SetCursorScreenPos(ImVec2(x0 - inset, y));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        if (ImGui::BeginChild("##plist", ImVec2(x1 - x0 + inset * 2, listH), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
            ImDrawList* cl = ImGui::GetWindowDrawList();
            const float rowH = S(64), nameH = S(48), cover = S(44);
            const float rw = ImGui::GetContentRegionAvail().x - S(4);
            if (hits.empty()) {
                const ImVec2 c = ImGui::GetCursorScreenPos();
                const char* msg = shop.products.empty() ? (loading ? "Produkte werden geladen \xe2\x80\xa6" : "Keine Produkte gefunden.") : "Keine Treffer f\xc3\xbcr diese Suche.";
                const ImVec2 ms = Measure(F.regular, 14, msg);
                TextAt(cl, F.regular, 14, ImVec2(c.x + (rw - ms.x) * 0.5f, c.y + S(56)), col::Text3, msg);
            }
            for (Product* pp : hits) {
                Product& p = *pp;
                PickedProduct* pk = FindPicked(p.id);
                const ImVec2 rp = ImGui::GetCursorScreenPos();
                const float h = rowH + (pk ? nameH : 0);
                ImGui::PushID(p.id.c_str());
                if (ImGui::InvisibleButton("##row", ImVec2(rw, rowH))) toggled = p.id;
                const bool hov = ImGui::IsItemHovered();
                const float th = Smooth(ImGui::GetID("##hov"), hov ? 1.0f : 0.0f, 24.0f);
                const float on = Smooth(ImGui::GetID("##on"), pk ? 1.0f : 0.0f, 22.0f);
                if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                const float textX = rp.x + inset + S(18) + S(14) + cover + S(14), right = rp.x + rw - inset;
                if (ImGui::IsRectVisible(rp, ImVec2(rp.x + rw, rp.y + h))) {
                    if (on > 0.01f || th > 0.01f) cl->AddRectFilled(rp, ImVec2(rp.x + rw, rp.y + h - 1), WhiteA(0.030f * th + 0.038f * on), S(8));
                    // Auswahlmarke
                    const ImVec2 cc(rp.x + inset + S(9), rp.y + rowH * 0.5f);
                    if (pk) {
                        cl->AddCircleFilled(cc, S(9), col::White, 28);
                        Icon(cl, cc, 8, IM_COL32(0, 0, 0, 255), Ico::Check, 1.7f);
                    } else {
                        cl->AddCircle(cc, S(8.5f), WhiteA(0.22f + 0.30f * th), 28, 1.0f);
                    }
                    // Bild
                    const ImVec2 ia(rp.x + inset + S(18) + S(14), rp.y + (rowH - cover) * 0.5f), ib(ia.x + cover, ia.y + cover);
                    cl->AddRectFilled(ia, ib, IM_COL32(22, 22, 22, 255), S(6));
                    DrawCover(cl, Cover(p), ia, ib, S(6), p.available ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 120));
                    cl->AddRect(ia, ib, WhiteA(0.10f), S(6));
                    // Marken rechts
                    float tagX = right;
                    if (!p.available) {
                        const ImVec2 tsz = TagSize("NICHT AKTIV");
                        tagX -= tsz.x;
                        TagAt(cl, ImVec2(tagX, rp.y + S(12)), "NICHT AKTIV", col::Amber);
                        tagX -= S(6);
                    }
                    if (p.source == "showcase") {
                        const ImVec2 tsz = TagSize("SCHAUFENSTER");
                        tagX -= tsz.x;
                        TagAt(cl, ImVec2(tagX, rp.y + S(12)), "SCHAUFENSTER");
                        tagX -= S(6);
                    }
                    // Titel und Eckdaten
                    TextAtEllipsis(cl, F.medium, 14, ImVec2(textX, rp.y + S(13)), p.available ? col::Text : col::Text2, p.title.c_str(), tagX - S(8) - textX);
                    char meta[200];
                    if (p.stock >= 0)
                        snprintf(meta, sizeof(meta), "%s  \xc2\xb7  Bestand %d  \xc2\xb7  Nr. %s", p.price.c_str(), p.stock, p.id.c_str());
                    else
                        snprintf(meta, sizeof(meta), "%s  \xc2\xb7  Nr. %s", p.price.c_str(), p.id.c_str());
                    TextAtEllipsis(cl, F.mono, 11.5f, ImVec2(textX, rp.y + S(37)), col::Text3, meta, right - textX);
                    Hairline(cl, rp.x + inset, right, rp.y + h - 1);
                }
                if (pk) {
                    // Name, unter dem der Link im Video erscheint
                    char counter[24];
                    snprintf(counter, sizeof(counter), "%d / %d", Utf8Chars(pk->name), shop.nameMax);
                    const ImVec2 cs = Measure(F.label, LabelSize, counter);
                    const float inW = std::min(S(340), right - textX - cs.x - S(14));
                    ImGui::SetCursorScreenPos(ImVec2(textX, rp.y + rowH - S(4)));
                    if (InputLine("##name", "Name im Video", pk->name, sizeof(pk->name), inW)) Utf8Truncate(pk->name, shop.nameMax);
                    const ImVec2 na = ImGui::GetItemRectMin(), nb = ImGui::GetItemRectMax();
                    LabelAt(cl, ImVec2(nb.x + S(12), (na.y + nb.y - cs.y) * 0.5f), counter, col::Text3);
                    const char* hint = "NAME IM VIDEO";
                    const float hx = nb.x + S(12) + cs.x + S(16);
                    if (hx + Measure(F.label, LabelSize, hint).x <= right) LabelAt(cl, ImVec2(hx, (na.y + nb.y - cs.y) * 0.5f), hint, Alpha(col::Text3, 0.7f));
                }
                ImGui::PopID();
                ImGui::SetCursorScreenPos(rp);
                ImGui::Dummy(ImVec2(rw, h));
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        if (!toggled.empty())
            if (Product* p = FindProduct(toggled)) TogglePicked(*p);

        // Fuß
        const float fy = b.y - footerH;
        Hairline(dl, a.x + 1, b.x - 1, fy);
        const int n = (int)shop.picked.size();
        char sel[64];
        if (n == 0)
            snprintf(sel, sizeof(sel), "Nichts ausgew\xc3\xa4hlt");
        else
            snprintf(sel, sizeof(sel), n == 1 ? "%d Produkt ausgew\xc3\xa4hlt" : "%d Produkte ausgew\xc3\xa4hlt", n);
        const ImVec2 sl = Measure(F.medium, 13.5f, sel);
        TextAt(dl, F.medium, 13.5f, ImVec2(x0, fy + (footerH - sl.y) * 0.5f), n ? col::Text : col::Text3, sel);
        if (n) {
            const ImVec2 ls = LinkSize("Auswahl aufheben");
            ImGui::SetCursorScreenPos(ImVec2(x0 + sl.x + S(16), fy + (footerH - ls.y) * 0.5f));
            if (Link("pnone", "Auswahl aufheben", col::Text3)) shop.picked.clear();
        }
        const float bw = ButtonWidth("Fertig") + S(24);
        ImGui::SetCursorScreenPos(ImVec2(x1 - bw, fy + (footerH - S(36)) * 0.5f));
        if (Button("pdone", "Fertig", Btn::Primary, Ico::None, bw)) close = true;

        if (close) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

// Thumbnail-Studio: Standbild aus dem Video wählen (oder eigenes Bild laden), per Codex mit KI bearbeiten, übernehmen.
void ThumbStudioModal() {
    g_studioOpen = false;
    if (studio.wantOpen) {
        player::Pause();
        ImGui::OpenPopup("##studio");
        studio.wantOpen = false;
        SyncStudio();
        RefreshCodex();
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float barH = S(52);
    const float W = std::min(S(960), vp->Size.x - S(64)), H = std::min(S(720), vp->Size.y - barH - S(44));
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + barH + (vp->Size.y - barH) * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(W, H));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::BeginPopupModal("##studio", nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 a = ImGui::GetWindowPos(), b(a.x + W, a.y + H);
        dl->PushClipRectFullScreen();
        Frost(dl, vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), 0, 0.58f);
        dl->AddRectFilled(a, b, IM_COL32(11, 11, 11, 236), S(14));
        Glass(dl, a, b, S(14), 0.5f, 1.15f);
        dl->PopClipRect();

        g_studioOpen = true;
        const float pad = S(26), x0 = a.x + pad, x1 = b.x - pad;
        const bool busy = g_aiBusy.load();
        const bool hasVideo = !studio.video.empty();
        const double dur = hasVideo ? s.videoDur : 0;
        const bool typing = ImGui::GetIO().WantTextInput;
        bool close = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (!studio.stripStarted && hasVideo && dur > 0) {
            studio.stripStarted = true;
            StartStrip(host::Wide(studio.video), dur);
        }
        auto step = [&](int dir) { SetFrameTime(studio.t + dir * (ImGui::GetIO().KeyShift ? 1.0 : 1.0 / 30.0)); };
        if (!typing && dur > 0) {
            if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) step(-1);
            if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) step(1);
        }

        // Kopf
        TextAt(dl, F.display, 20, ImVec2(x0, a.y + S(22)), col::Text, "Thumbnail");
        if (RoundButton("##sclose", Ico::Close, ImVec2(x1 - S(26), a.y + S(22)), "Schließen (Esc)")) close = true;
        const float footerH = S(68);
        const float top = a.y + S(66), bottom = b.y - footerH - S(22);

        // Links: das Bild, um das es gerade geht
        const bool aiSel = studio.sel >= 0 && studio.sel < (int)studio.ai.size();
        const bool ownSel = !aiSel && !studio.own.empty();
        const Texture& cur = aiSel ? studio.ai[studio.sel].tex : ownSel ? studio.ownTex : studio.frameTex;
        const bool have = cur.srv != nullptr;
        const float aspect = have && cur.h > 0 ? (float)cur.w / (float)cur.h : 9.0f / 16.0f;
        float ch = bottom - top, cw = (float)(int)(ch * aspect);
        const float maxCw = (float)(int)((x1 - x0) * 0.46f);
        if (cw > maxCw) {
            cw = maxCw;
            ch = (float)(int)(cw / aspect);
        }
        const ImVec2 ca(x0, top), cb(x0 + cw, top + ch);
        const float ccx = (ca.x + cb.x) * 0.5f, ccy = (ca.y + cb.y) * 0.5f;
        dl->AddRectFilled(ca, cb, IM_COL32(10, 10, 10, 255), S(12));
        if (have) {
            DrawCover(dl, cur, ca, cb, S(12));
        } else if (hasVideo && !ownSel && engine::HasTool(L"ffmpeg")) {
            Spinner(dl, ImVec2(ccx, ccy), S(9), col::Text2);
        } else {
            Icon(dl, ImVec2(ccx, ccy - S(16)), 20, col::Text3, Ico::Image, 1.4f);
            const char* none = "Noch kein Bild";
            TextAt(dl, F.regular, 13, ImVec2(ccx - Measure(F.regular, 13, none).x * 0.5f, ccy + S(8)), col::Text3, none);
        }
        if (have) {
            // Im Kopf steht, was zu sehen ist – auf dem Bild selbst liegt nichts, damit man es ganz beurteilen kann
            const std::string tag = aiSel ? "KI-VERSION " + std::to_string(studio.sel + 1) : ownSel ? std::string("EIGENES BILD") : "STANDBILD " + TimeText(studio.shownT < 0 ? studio.t : studio.shownT);
            const float tx0 = x0 + Measure(F.display, 20, "Thumbnail").x + S(14);
            TagAt(dl, ImVec2(tx0, a.y + S(22) + (Measure(F.display, 20, "T").y - TagSize(tag.c_str()).y) * 0.5f), tag.c_str());
            if (!aiSel && !ownSel && g_scrubPending.load()) Spinner(dl, ImVec2(cb.x - S(20), ca.y + S(20)), S(6), col::Text);
        }
        if (busy) {
            dl->AddRectFilled(ca, cb, IM_COL32(0, 0, 0, 150), S(12));
            Spinner(dl, ImVec2(ccx, ccy - S(14)), S(10), col::Text);
            const char* w1 = g_aiFirefly ? "Firefly bearbeitet das Bild …" : "ChatGPT bearbeitet das Bild …";
            TextAt(dl, F.medium, 13.5f, ImVec2(ccx - Measure(F.medium, 13.5f, w1).x * 0.5f, ccy + S(10)), col::Text, w1);
            const int sec = (int)(ImGui::GetTime() - studio.aiStarted);
            char el[32];
            snprintf(el, sizeof(el), "%d:%02d", sec / 60, sec % 60);
            TextAt(dl, F.mono, 11.5f, ImVec2(ccx - Measure(F.mono, 11.5f, el).x * 0.5f, ccy + S(32)), WhiteA(0.62f), el);
            Animate();
        }
        Glass(dl, ca, cb, S(12), 0, 1.2f);

        // Rechts: Standbild wählen, KI, Versionen
        const float rx = cb.x + S(32), rw = x1 - rx;
        const float lg = Measure(F.label, LabelSize, "A").y + S(8);
        const bool compact = bottom - top < S(420); // kleines Fenster: Streifen und Versionen flacher, damit das Textfeld Platz behält
        float ry = top;

        LabelAt(dl, ImVec2(rx, ry), "STANDBILD AUS DEM VIDEO");
        if (dur > 0) {
            const std::string tt = TimeText(studio.t) + "  /  " + TimeText(dur);
            TextAt(dl, F.mono, 11.5f, ImVec2(rx + rw - Measure(F.mono, 11.5f, tt.c_str()).x, ry - S(1)), col::Text2, tt.c_str());
        }
        ry += lg;
        const float stripH = compact ? S(46) : S(64);
        const ImVec2 sa(rx, ry), sb(rx + rw, ry + stripH);
        if (hasVideo) {
            ImGui::SetCursorScreenPos(sa);
            ImGui::InvisibleButton("##strip", ImVec2(rw, stripH));
            const bool shov = ImGui::IsItemHovered(), sact = ImGui::IsItemActive();
            dl->AddRectFilled(sa, sb, IM_COL32(16, 16, 16, 255), S(8));
            for (int i = 0; i < kStrip; i++) {
                const float cx0 = (float)(int)(rx + rw * i / kStrip), cx1 = i == kStrip - 1 ? sb.x : (float)(int)(rx + rw * (i + 1) / kStrip);
                DrawCover(dl, studio.strip[i], ImVec2(cx0, sa.y), ImVec2(cx1, sb.y), S(8), IM_COL32_WHITE,
                          i == 0 ? ImDrawFlags_RoundCornersLeft : i == kStrip - 1 ? ImDrawFlags_RoundCornersRight : ImDrawFlags_RoundCornersNone);
            }
            if (aiSel || ownSel) dl->AddRectFilled(sa, sb, IM_COL32(0, 0, 0, 120), S(8)); // Streifen ist gerade nicht das Ausgangsbild
            dl->AddRect(sa, sb, WhiteA(shov || sact ? 0.30f : 0.14f), S(8));
            if (dur > 0) {
                if (sact && ImGui::IsMousePosValid()) {
                    const double nt = std::clamp((double)(ImGui::GetIO().MousePos.x - rx) / rw, 0.0, 1.0) * dur;
                    if (nt != studio.t || aiSel || ownSel) SetFrameTime(nt);
                }
                if (!ownSel) {
                    const float px = (float)(int)(rx + (float)(studio.t / dur) * rw);
                    dl->AddRectFilled(ImVec2(px - S(2.5f), sa.y - S(4)), ImVec2(px + S(2.5f), sb.y + S(4)), IM_COL32(0, 0, 0, 150), S(2.5f));
                    dl->AddRectFilled(ImVec2(px - S(1.5f), sa.y - S(3)), ImVec2(px + S(1.5f), sb.y + S(3)), IM_COL32_WHITE, S(1.5f));
                }
                if (shov) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            } else if (s.videoMeta.empty()) {
                Spinner(dl, ImVec2((sa.x + sb.x) * 0.5f, (sa.y + sb.y) * 0.5f), S(7), col::Text2);
            } else { // Video ist ausgelesen, hat aber keine Länge
                const char* why = engine::HasTool(L"ffmpeg") && engine::HasTool(L"ffprobe") ? "Dieses Video lässt sich nicht lesen – lade unten ein eigenes Bild." : "Für Standbilder fehlt ffmpeg – lade unten ein eigenes Bild.";
                const ImVec2 ws = Measure(F.regular, 13, why);
                TextAtEllipsis(dl, F.regular, 13, ImVec2(std::max(sa.x + S(12), (sa.x + sb.x - ws.x) * 0.5f), (sa.y + sb.y - ws.y) * 0.5f), col::Text2, why, rw - S(24));
            }
        } else {
            Glass(dl, sa, sb, S(8), 0.5f, 0.45f);
            const char* none = "Kein Video gewählt – lade unten ein eigenes Bild.";
            const ImVec2 ns = Measure(F.regular, 13, none);
            TextAtEllipsis(dl, F.regular, 13, ImVec2(std::max(sa.x + S(12), (sa.x + sb.x - ns.x) * 0.5f), (sa.y + sb.y - ns.y) * 0.5f), col::Text3, none, rw - S(24));
        }
        ry += stripH + S(10);
        if (dur > 0) {
            if (RoundButton("##sprev", Ico::ChevronLeft, ImVec2(rx, ry), "Ein Bild zurück (Pfeil links, mit Umschalt eine Sekunde)")) step(-1);
            if (RoundButton("##snext", Ico::ChevronRight, ImVec2(rx + S(32), ry), "Ein Bild weiter (Pfeil rechts, mit Umschalt eine Sekunde)")) step(1);
        }
        {
            const char* ownLabel = ownSel ? "Anderes Bild laden" : "Eigenes Bild laden";
            const ImVec2 ls = LinkSize(ownLabel, Ico::Upload);
            ImGui::SetCursorScreenPos(ImVec2(rx + rw - ls.x, ry + (S(26) - ls.y) * 0.5f));
            if (Link("sown", ownLabel, col::Text2, Ico::Upload)) {
                const std::wstring f = host::OpenFileDialog(L"Bild auswählen", L"Bilder (JPG, PNG)\0*.jpg;*.jpeg;*.png\0");
                if (!f.empty()) SetOwnImage(f);
            }
        }
        ry += S(26) + (compact ? S(12) : S(22));

        // KI
        // Welche KI: ChatGPT (Codex) oder – wenn verbunden – Adobe Firefly
        const bool useFirefly = firefly.loggedIn && s.aiProvider == 1;
        const bool usable = useFirefly || (codex.known && codex.installed && codex.loggedIn);
        const bool loggingIn = g_codexLogin.load();
        LabelAt(dl, ImVec2(rx, ry), "MIT KI BEARBEITEN");
        if (firefly.loggedIn) {
            // Umschalter rechts neben der Beschriftung
            const char* names[2] = {"ChatGPT", "Firefly"};
            const int brands[2] = {BrandChatGPT, BrandFirefly};
            float ox = rx + rw;
            for (int k = 1; k >= 0; k--) {
                const bool on = (s.aiProvider == 1) == (k == 1);
                const ImVec2 ts = Measure(F.medium, 12.5f, names[k]);
                const float ow = S(20) + ts.x;
                ox -= ow;
                ImGui::SetCursorScreenPos(ImVec2(ox - S(4), ry - S(6)));
                ImGui::PushID(k);
                if (ImGui::InvisibleButton("##aiprov", ImVec2(ow + S(8), S(24))) && !busy && !on) {
                    s.aiProvider = k;
                    if (!g_devRun) SaveSettings();
                }
                const bool oh = ImGui::IsItemHovered() && !busy;
                ImGui::PopID();
                BrandIcon(dl, ImVec2(ox + S(7), ry + S(6)), 13, brands[k], on, oh ? col::Text2 : col::Text3);
                TextAt(dl, F.medium, 12.5f, ImVec2(ox + S(20), ry - S(2)), on ? col::Text : oh ? col::Text2 : col::Text3, names[k]);
                if (oh) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    Tooltip(k == 1 ? "Adobe Firefly \xe2\x80\x93 l\xc3\xa4uft \xc3\xbc""ber dein Adobe-Abo und verbraucht dort generative Credits" : "ChatGPT \xe2\x80\x93 l\xc3\xa4uft \xc3\xbc""ber die Codex-Anmeldung dieses PCs");
                }
                ox -= S(16);
            }
        } else {
            const std::string who = !codex.known ? std::string() : usable ? "ChatGPT  ·  " + (codex.email.empty() ? std::string("verbunden") : codex.email) : std::string("ChatGPT nicht verbunden");
            const float labelW = Measure(F.label, LabelSize, "MIT KI BEARBEITEN").x;
            const float ww = std::min(Measure(F.regular, 12.5f, who.c_str()).x, rw - labelW - S(16));
            if (ww > S(40)) TextAtEllipsis(dl, F.regular, 12.5f, ImVec2(rx + rw - ww, ry - S(2)), usable ? col::Text3 : col::Amber, who.c_str(), ww + 1);
        }
        ry += lg;
        const float verH = compact ? S(46) : S(64), verY = bottom - verH, actY = verY - lg - (compact ? S(10) : S(20)) - S(36);
        const float areaH = std::max(S(44), actY - S(10) - ry);
        if (!useFirefly && codex.known && !usable) {
            // Codex fehlt oder ist nicht angemeldet
            const ImVec2 ba(rx, ry), bb(rx + rw, actY + S(36));
            Glass(dl, ba, bb, S(8), 0.5f, 0.45f);
            const char* l1 = !codex.installed ? "Die Codex-CLI ist auf diesem PC nicht installiert." : "Codex ist nicht angemeldet.";
            const char* l2 = !codex.installed ? "Installieren mit:  npm install -g @openai/codex" : "Verbinde dein ChatGPT-Konto, um Bilder per Text zu bearbeiten.";
            TextAtEllipsis(dl, F.medium, 13.5f, ImVec2(ba.x + S(16), ba.y + S(14)), col::Text, l1, rw - S(32));
            const bool roomy = bb.y - ba.y >= S(128); // im kleinsten Fenster bleibt nur Platz für eine Zeile und den Knopf
            if (!codex.error.empty())
                TextAtEllipsis(dl, F.regular, 13, ImVec2(ba.x + S(16), ba.y + S(36)), col::Red, codex.error.c_str(), rw - S(32));
            else if (roomy || !codex.installed)
                TextAtEllipsis(dl, !codex.installed ? F.mono : F.regular, !codex.installed ? 12.0f : 13.0f, ImVec2(ba.x + S(16), ba.y + S(36)), col::Text3, l2, rw - S(32));
            if (codex.installed) {
                if (loggingIn) {
                    Spinner(dl, ImVec2(ba.x + S(24), bb.y - S(30)), S(6), col::Text2);
                    TextAt(dl, F.regular, 13, ImVec2(ba.x + S(42), bb.y - S(39)), col::Text2, "Im Browser anmelden …");
                    const ImVec2 ls = LinkSize("Abbrechen");
                    ImGui::SetCursorScreenPos(ImVec2(bb.x - S(16) - ls.x, bb.y - S(30) - ls.y * 0.5f));
                    if (Link("slogincancel", "Abbrechen", col::Text3)) CancelCodexLogin();
                    Animate();
                } else {
                    ImGui::SetCursorScreenPos(ImVec2(ba.x + S(16), bb.y - S(36) - S(12)));
                    if (Button("slogin", "Codex verbinden", Btn::Secondary)) CodexLogin();
                }
            }
        } else {
            ImGui::SetCursorScreenPos(ImVec2(rx, ry));
            InputArea("##kiprompt", "Beschreibe, was sich am Bild ändern soll …", studio.prompt, sizeof(studio.prompt), ImVec2(rw, areaH));
            const float bw = ButtonWidth("Bearbeiten", Ico::Sparkle);
            bool hasText = false;
            for (const char* c = studio.prompt; *c; c++)
                if (!isspace((unsigned char)*c)) hasText = true;
            ImGui::SetCursorScreenPos(ImVec2(rx + rw - bw, actY));
            if (Button("skigo", "Bearbeiten", Btn::Secondary, Ico::Sparkle, 0, usable && have && hasText && !busy)) StartAi(useFirefly);
            if (ImGui::IsItemHovered() && !busy)
                Tooltip(!have ? "Erst ein Bild wählen." : !hasText ? "Erst beschreiben, was sich ändern soll." : aiSel ? "Ändert die angezeigte KI-Version weiter." : "Ändert das links angezeigte Bild.");

            // Vorlagen: Fotos, die die KI ins Bild einbauen soll (z. B. ein Produktfoto)
            const float ts = S(36), rmax = rx + rw - bw - S(16);
            float vx = rx;
            int removeRef = -1;
            bool addRef = false;
            for (int i = 0; i < (int)studio.refs.size(); i++) {
                const ImVec2 ra(vx, actY), rb(vx + ts, actY + ts);
                ImGui::PushID(1000 + i);
                ImGui::SetCursorScreenPos(ra);
                if (ImGui::InvisibleButton("##ref", ImVec2(ts, ts)) && !busy) removeRef = i;
                const bool rh = ImGui::IsItemHovered();
                ImGui::PopID();
                dl->AddRectFilled(ra, rb, IM_COL32(18, 18, 18, 255), S(6));
                DrawCover(dl, studio.refs[i].tex, ra, rb, S(6));
                dl->AddRect(ra, rb, WhiteA(rh ? 0.34f : 0.16f), S(6));
                if (rh && !busy) {
                    dl->AddRectFilled(ra, rb, IM_COL32(0, 0, 0, 150), S(6));
                    Icon(dl, ImVec2((ra.x + rb.x) * 0.5f, (ra.y + rb.y) * 0.5f), 9, col::Text, Ico::Close, 1.5f);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    Tooltip((FileName(host::Utf8(studio.refs[i].path)) + "  ·  klicken zum Entfernen").c_str());
                }
                vx += ts + S(6);
            }
            if (studio.refs.empty()) {
                ImGui::SetCursorScreenPos(ImVec2(rx, actY));
                if (Button("srefadd", "Foto hinzufügen", Btn::Secondary, Ico::Image, 0, !busy)) addRef = true;
                if (ImGui::IsItemHovered()) Tooltip("Vorlage für die KI, z. B. ein Produktfoto, das ins Bild eingebaut werden soll (JPG oder PNG, bis zu vier)");
                vx = rx + ButtonWidth("Foto hinzufügen", Ico::Image) + S(12);
            } else if ((int)studio.refs.size() < kMaxRefs) {
                const ImVec2 pa(vx, actY), pb(vx + ts, actY + ts);
                ImGui::SetCursorScreenPos(pa);
                if (ImGui::InvisibleButton("##refadd", ImVec2(ts, ts)) && !busy) addRef = true;
                const bool ph = ImGui::IsItemHovered() && !busy;
                Glass(dl, pa, pb, S(6), ph ? 1.6f : 0.7f, ph ? 1.3f : 0.85f);
                Icon(dl, ImVec2((pa.x + pb.x) * 0.5f, (pa.y + pb.y) * 0.5f), 10, ph ? col::Text : col::Text2, Ico::Plus, 1.4f);
                if (ph) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    Tooltip("Weiteres Foto als Vorlage hinzufügen");
                }
                vx += ts + S(12);
            } else {
                vx += S(6);
            }
            {
                char hint[96];
                const int n = (int)studio.refs.size();
                if (n == 0)
                    snprintf(hint, sizeof(hint), "z. B. ein Produktfoto, das ins Bild soll");
                else
                    snprintf(hint, sizeof(hint), n == 1 ? "%d Vorlage für die KI" : "%d Vorlagen für die KI", n);
                const ImVec2 hs = Measure(F.regular, 13, hint);
                if (rmax - vx > S(48)) TextAtEllipsis(dl, F.regular, 13, ImVec2(vx, actY + (S(36) - hs.y) * 0.5f), col::Text3, hint, rmax - vx);
            }
            if (removeRef >= 0) {
                host::FreeTexture(studio.refs[removeRef].tex);
                studio.refs.erase(studio.refs.begin() + removeRef);
            }
            if (addRef) {
                const std::wstring f = host::OpenFileDialog(L"Foto als Vorlage auswählen", L"Bilder (JPG, PNG)\0*.jpg;*.jpeg;*.png\0");
                if (!f.empty()) AddRefImage(f);
            }
        }

        // Versionen: Ausgangsbild und alles, was die KI daraus gemacht hat
        LabelAt(dl, ImVec2(rx, verY - lg), "VERSIONEN");
        {
            const float vw = (float)(int)(verH * 9.0f / 16.0f), vg = S(8);
            const int total = 1 + (int)studio.ai.size();
            const int fit = std::max(2, (int)((rw + vg) / (vw + vg)));
            const int skip = std::max(0, total - fit); // bei sehr vielen Versionen fallen die ältesten KI-Versionen aus der Zeile
            float vx = rx;
            int pick = -2;
            for (int i = -1; i < (int)studio.ai.size(); i++) {
                if (i >= 0 && i < skip) continue;
                const Texture& vt = i < 0 ? (studio.own.empty() ? studio.frameTex : studio.ownTex) : studio.ai[i].tex;
                const ImVec2 va(vx, verY), vb(vx + vw, verY + verH);
                ImGui::PushID(i + 1);
                ImGui::SetCursorScreenPos(va);
                if (ImGui::InvisibleButton("##ver", ImVec2(vw, verH))) pick = i;
                const bool vhov = ImGui::IsItemHovered();
                ImGui::PopID();
                const bool on = i == (aiSel ? studio.sel : -1);
                dl->AddRectFilled(va, vb, IM_COL32(18, 18, 18, 255), S(5));
                DrawCover(dl, vt, va, vb, S(5), on || vhov ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 150));
                if (on)
                    dl->AddRect(ImVec2(va.x - S(2), va.y - S(2)), ImVec2(vb.x + S(2), vb.y + S(2)), col::White, S(7), 0, S(1.5f));
                else
                    dl->AddRect(va, vb, WhiteA(vhov ? 0.34f : 0.14f), S(5));
                if (i >= 0) {
                    char nr[8];
                    snprintf(nr, sizeof(nr), "%d", i + 1);
                    const ImVec2 ns = Measure(F.mono, 10.5f, nr);
                    dl->AddRectFilled(ImVec2(vb.x - ns.x - S(8), vb.y - ns.y - S(5)), vb, IM_COL32(0, 0, 0, 170), S(5), ImDrawFlags_RoundCornersTopLeft | ImDrawFlags_RoundCornersBottomRight);
                    TextAt(dl, F.mono, 10.5f, ImVec2(vb.x - ns.x - S(4), vb.y - ns.y - S(3)), col::Text, nr);
                }
                if (vhov) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (i < 0)
                        Tooltip(studio.own.empty() ? "Ausgangsbild: Standbild aus dem Video" : "Ausgangsbild: eigenes Bild");
                    else
                        Tooltip(("KI-Version " + std::to_string(i + 1) + ": " + studio.ai[i].prompt.substr(0, 160)).c_str());
                }
                vx += vw + vg;
            }
            if (pick > -2) studio.sel = pick;
            if (studio.ai.empty()) {
                const char* hint = "KI-Versionen erscheinen hier.";
                const ImVec2 hs = Measure(F.regular, 13, hint);
                TextAtEllipsis(dl, F.regular, 13, ImVec2(vx + S(8), verY + (verH - hs.y) * 0.5f), col::Text3, hint, rx + rw - vx - S(8));
            }
        }

        // Fuß
        const float fy = b.y - footerH;
        Hairline(dl, a.x + 1, b.x - 1, fy);
        const float bw = ButtonWidth("Übernehmen") + S(24);
        // links im Fuß: was gerade läuft bzw. schiefging, sonst der Hinweis zu den Arbeitsdateien
        const float fmid = fy + footerH * 0.5f, fw = x1 - bw - S(20) - x0;
        if (busy) {
            Spinner(dl, ImVec2(x0 + S(7), fmid), S(6), col::Text2);
            const char* wtxt = g_aiFirefly ? "Firefly arbeitet – meist unter einer Minute" : "ChatGPT arbeitet – meist 30 bis 60 Sekunden";
            const ImVec2 ws = Measure(F.regular, 13, wtxt);
            const ImVec2 ls = LinkSize("Abbrechen");
            const float tw = std::min(ws.x, fw - S(24) - ls.x - S(14));
            TextAtEllipsis(dl, F.regular, 13, ImVec2(x0 + S(24), fmid - ws.y * 0.5f), col::Text2, wtxt, tw + 1);
            ImGui::SetCursorScreenPos(ImVec2(x0 + S(24) + tw + S(14), fmid - ls.y * 0.5f));
            if (Link("skicancel", "Abbrechen", col::Text3)) CancelAi();
        } else if (!studio.error.empty()) {
            const ImVec2 es = Measure(F.regular, 13, studio.error.c_str());
            TextAtEllipsis(dl, F.regular, 13, ImVec2(x0, fmid - es.y * 0.5f), col::Red, studio.error.c_str(), fw);
            if (es.x > fw && ImGui::IsMouseHoveringRect(ImVec2(x0, fmid - es.y), ImVec2(x0 + fw, fmid + es.y))) Tooltip(studio.error.c_str());
        } else {
            const char* note = "Standbilder und KI-Versionen werden nach dem Posten wieder gelöscht.";
            const ImVec2 nsz = Measure(F.regular, 13, note);
            TextAtEllipsis(dl, F.regular, 13, ImVec2(x0, fmid - nsz.y * 0.5f), col::Text3, note, fw);
        }
        ImGui::SetCursorScreenPos(ImVec2(x1 - bw, fy + (footerH - S(36)) * 0.5f));
        if (Button("sapply", "Übernehmen", Btn::Primary, Ico::None, bw, have && !busy) && ApplyStudio()) close = true;

        if (close) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

// Plattform als Glas-Chip: an = Glas und farbiges Logo, aus = Umriss und graues Logo.
void PlatformChip(int i, float w, float h) {
    const float r = S(8);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(i);
    const bool clicked = ImGui::InvisibleButton("##chip", ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    if (clicked) s.plat[i] = !s.plat[i];
    const bool on = s.plat[i];
    const float t = Smooth(ImGui::GetID("##on"), on ? 1.0f : 0.0f, 20.0f);
    const float th = Smooth(ImGui::GetID("##hov"), hov ? 1.0f : 0.0f, 22.0f);
    ImGui::PopID();
    if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + w, p.y + h);
    Glass(dl, p, q, r, t * 1.5f + th * 0.6f, 0.45f + t * 0.8f + th * 0.25f);
    BrandIcon(dl, ImVec2(p.x + S(21), p.y + h * 0.5f), 19, i, on, WhiteA(0.55f));
    const ImVec2 ns = Measure(F.medium, 13.5f, kNames[i]);
    TextAt(dl, F.medium, 13.5f, ImVec2(p.x + S(40), p.y + (h - ns.y) * 0.5f), on ? col::Text : hov ? col::Text2 : col::Text3, kNames[i]);

    const Account& a = s.accounts[i];
    const ImVec2 c(q.x - S(17), p.y + h * 0.5f);
    if (a.known && !a.loggedIn) {
        dl->AddCircleFilled(c, S(3.2f), col::Amber, 16);
        if (hov) Tooltip("Nicht angemeldet \xe2\x80\x93 bitte zuerst unter \xe2\x80\x9eKonten\xe2\x80\x9c anmelden");
    } else if (t > 0.02f) {
        Icon(dl, c, 8, Alpha(col::Text, t), Ico::Check, 1.5f);
    }
}

// Schwebende Glasleiste am unteren Rand: Hinweis links, Probelauf-Schalter und Start rechts.
// Platz, den die Leiste am unteren Fensterrand belegt (Abstand unten + Höhe).
float DockReserve() { return S(20) + S(60); }

void ComposeDock() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float h = S(60), r = S(14);
    const ImVec2 a(g_L, vp->Size.y - DockReserve()), b(g_L + g_W, a.y + h);
    ImGui::SetNextWindowPos(a);
    ImGui::SetNextWindowSize(ImVec2(b.x - a.x, h));
    ImGui::Begin("##dock", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Frost(dl, a, b, r, 0.50f);
    Glass(dl, a, b, r, 0.9f, 1.1f);

    const std::string problem = ValidateDraft();
    const char* label = s.dryRun ? "Probelauf starten" : "Ver\xc3\xb6""ffentlichen";
    const float btnW = std::max(ButtonWidth("Probelauf starten"), ButtonWidth("Ver\xc3\xb6""ffentlichen"));

    // rechts
    float x = b.x - S(12) - btnW;
    ImGui::SetCursorScreenPos(ImVec2(x, a.y + (h - S(36)) * 0.5f));
    if (Button("go", label, Btn::Primary, Ico::None, btnW, problem.empty() && !engine::Running())) {
        if (s.dryRun)
            StartPost();
        else
            s.wantConfirm = true;
    }
    const float planW = ButtonWidth("Planen", Ico::Clock);
    x -= S(8) + planW;
    ImGui::SetCursorScreenPos(ImVec2(x, a.y + (h - S(36)) * 0.5f));
    if (Button("plan", "Planen", Btn::Secondary, Ico::Clock, planW, problem.empty() && !g_planBusy.load())) plan.want = true;
    if (ImGui::IsItemHovered() && problem.empty()) Tooltip("Zu einer bestimmten Uhrzeit posten – auch wenn ReelPost dann geschlossen ist.");
    x -= S(20) + S(36);
    ImGui::SetCursorScreenPos(ImVec2(x, a.y + (h - S(20)) * 0.5f));
    Toggle("##dry", &s.dryRun);
    const ImVec2 ds = Measure(F.medium, 13, "Probelauf");
    x -= S(10) + ds.x;
    TextAt(dl, F.medium, 13, ImVec2(x, a.y + (h - ds.y) * 0.5f), s.dryRun ? col::Text : col::Text2, "Probelauf");
    ImGui::SetCursorScreenPos(ImVec2(x, a.y + S(12)));
    ImGui::InvisibleButton("##drytip", ImVec2(ds.x, h - S(24)));
    if (ImGui::IsItemHovered()) Tooltip("F\xc3\xbcllt alles aus, ver\xc3\xb6""ffentlicht aber nichts.");
    const float leftEnd = x - S(20);

    // links
    float lx = a.x + S(20);
    const float mid = a.y + h * 0.5f;
    if (!s.notice.empty() || !problem.empty()) {
        const bool err = !s.notice.empty();
        const std::string& msg = err ? s.notice : problem;
        const ImVec2 ms = Measure(F.regular, 13, msg.c_str());
        if (err) {
            Icon(dl, ImVec2(lx + S(6), mid), 12, col::Red, Ico::Alert, 1.3f);
            lx += S(22);
        }
        TextAtEllipsis(dl, F.regular, 13, ImVec2(lx, mid - ms.y * 0.5f), err ? col::Text : col::Text3, msg.c_str(), leftEnd - lx);
    } else {
        int n = 0;
        for (int i = 0; i < 4; i++) {
            if (!s.plat[i]) continue;
            BrandIcon(dl, ImVec2(lx + S(9), mid), 18, i, true);
            lx += S(25);
            n++;
        }
        char txt[64];
        snprintf(txt, sizeof(txt), n == 1 ? "Bereit f\xc3\xbcr %d Plattform" : "Bereit f\xc3\xbcr %d Plattformen", n);
        const ImVec2 ms = Measure(F.regular, 13, txt);
        TextAtEllipsis(dl, F.regular, 13, ImVec2(lx + S(8), mid - ms.y * 0.5f), col::Text2, txt, leftEnd - lx - S(8));
    }
    ImGui::End();
}

// Rückfrage vor dem echten Veröffentlichen: Milchglas über allem, darauf eine Glasfläche.
void ConfirmModal() {
    if (s.wantConfirm) {
        player::Pause();
        ImGui::OpenPopup("##confirm");
        s.wantConfirm = false;
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.46f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(S(440), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(28), S(26)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::BeginPopupModal("##confirm", nullptr,
                               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 a = ImGui::GetWindowPos(), b(a.x + ImGui::GetWindowSize().x, a.y + ImGui::GetWindowSize().y);
        dl->PushClipRectFullScreen();
        Frost(dl, vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), 0, 0.58f);
        dl->AddRectFilled(a, b, IM_COL32(12, 12, 12, 225), S(14));
        Glass(dl, a, b, S(14), 0.5f, 1.15f);
        dl->PopClipRect();

        Text(F.display, 20, col::Text, "Jetzt ver\xc3\xb6""ffentlichen?");
        Gap(2);
        std::string names;
        int n = 0;
        for (int i = 0; i < 4; i++)
            if (s.plat[i]) names += (n++ ? ", " : "") + std::string(kNames[i]);
        if (s.plat[1] && !shop.picked.empty())
            names += shop.picked.size() == 1 ? ". Auf TikTok wird 1 Shop-Produkt verkn\xc3\xbcpft" : ". Auf TikTok werden " + std::to_string(shop.picked.size()) + " Shop-Produkte verkn\xc3\xbcpft";
        const std::string body = "Das Reel wird \xc3\xb6""ffentlich gepostet auf: " + names + ".\n\nW\xc3\xa4hrenddessen \xc3\xb6""ffnet sich ein Chrome-Fenster \xe2\x80\x93 bitte nicht bedienen, bis ReelPost fertig ist.";
        TextWrapped(F.regular, 14, col::Text2, body.c_str());
        Gap(16);
        const float w1 = ButtonWidth("Abbrechen"), w2 = ButtonWidth("Ver\xc3\xb6""ffentlichen");
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w1 - w2 - S(8));
        if (Button("no", "Abbrechen", Btn::Secondary)) ImGui::CloseCurrentPopup();
        ImGui::SameLine(0, S(8));
        if (Button("yes", "Ver\xc3\xb6""ffentlichen", Btn::Primary)) {
            ImGui::CloseCurrentPopup();
            StartPost();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}


// Gemeinsamer Rahmen der kleinen Glas-Dialoge
void ModalBackdrop() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 a = ImGui::GetWindowPos(), b(a.x + ImGui::GetWindowSize().x, a.y + ImGui::GetWindowSize().y);
    dl->PushClipRectFullScreen();
    Frost(dl, vp->Pos, ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y), 0, 0.58f);
    dl->AddRectFilled(a, b, IM_COL32(12, 12, 12, 225), S(14));
    Glass(dl, a, b, S(14), 0.5f, 1.15f);
    dl->PopClipRect();
}

bool BeginGlassModal(const char* id, float width) {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.46f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(S(width), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(28), S(26)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool open = ImGui::BeginPopupModal(id, nullptr,
                                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar(2);
    if (open) ModalBackdrop();
    return open;
}

// „Post planen“: Tag und Uhrzeit wählen
void PlanModal() {
    if (plan.want) {
        plan.want = false;
        player::Pause();
        plan.error.clear();
        int hh = 0, mm = 0;
        // Vorschlag: die nächste volle Stunde mit mindestens 30 Minuten Vorlauf (spät abends: morgen 9 Uhr)
        if (!ParseClock(plan.clock, hh, mm) || PlanTime(plan.day, hh, mm) < time(nullptr) + 120) {
            const time_t t = time(nullptr) + 30 * 60;
            tm lt = {};
            localtime_s(&lt, &t);
            const time_t today = PlanTime(0, 0, 0);
            plan.day = difftime(t, today) >= 86400 ? 1 : 0;
            int h = lt.tm_hour + 1;
            if (h >= 23) {
                plan.day++;
                h = 9;
            }
            snprintf(plan.clock, sizeof(plan.clock), "%02d:00", h);
        }
        ImGui::OpenPopup("##plan");
    }
    if (!BeginGlassModal("##plan", 460)) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool busy = g_planBusy.load();

    Text(F.display, 20, col::Text, s.dryRun ? "Probelauf planen" : "Post planen");
    Gap(2);
    TextWrapped(F.regular, 14, col::Text2, "ReelPost postet das Reel zur gew\xc3\xa4hlten Zeit von selbst \xe2\x80\x93 auch wenn die App dann geschlossen ist.");
    Gap(20);

    // Tag
    Label("TAG");
    Gap(8);
    {
        const float bw = S(36), boxW = ImGui::GetContentRegionAvail().x - bw * 2 - S(16);
        if (Button("prev", "", Btn::Secondary, Ico::ChevronLeft, bw, plan.day > 0 && !busy)) plan.day--;
        ImGui::SameLine(0, S(8));
        const ImVec2 bp = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(boxW, S(36)));
        Glass(dl, bp, ImVec2(bp.x + boxW, bp.y + S(36)), S(6), 0.7f, 0.5f);
        const std::string day = DayLabel(LocalDay(plan.day), true);
        const ImVec2 ds = Measure(F.medium, 14, day.c_str());
        TextAt(dl, F.medium, 14, ImVec2(bp.x + (boxW - ds.x) * 0.5f, bp.y + (S(36) - ds.y) * 0.5f), col::Text, day.c_str());
        ImGui::SameLine(0, S(8));
        if (Button("next", "", Btn::Secondary, Ico::ChevronRight, bw, plan.day < 60 && !busy)) plan.day++;
    }
    Gap(16);

    // Uhrzeit
    Label("UHRZEIT");
    Gap(8);
    {
        if (busy) ImGui::BeginDisabled();
        InputLine("##clock", "18:00", plan.clock, sizeof(plan.clock), S(92));
        static const char* quick[4] = {"09:00", "12:00", "17:00", "19:00"};
        for (int i = 0; i < 4; i++) {
            ImGui::SameLine(0, i ? S(4) : S(12));
            if (Button(quick[i], quick[i], strcmp(plan.clock, quick[i]) == 0 ? Btn::Secondary : Btn::Ghost)) strncpy_s(plan.clock, quick[i], _TRUNCATE);
        }
        if (busy) ImGui::EndDisabled();
    }
    Gap(18);

    // Zusammenfassung
    int hh = 0, mm = 0;
    const bool clockOk = ParseClock(plan.clock, hh, mm);
    const time_t at = clockOk ? PlanTime(plan.day, hh, mm) : 0;
    std::string problem;
    if (!clockOk)
        problem = "Uhrzeit bitte als HH:MM eingeben, z. B. 18:30.";
    else if (at < time(nullptr) + 60)
        problem = "Diese Uhrzeit ist heute schon vorbei.";
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = S(44);
        Glass(dl, p, ImVec2(p.x + w, p.y + h), S(8), problem.empty() ? 1.0f : 0.5f, 0.6f);
        std::string line;
        if (problem.empty()) {
            tm t = {};
            localtime_s(&t, &at);
            char clock[16];
            snprintf(clock, sizeof(clock), "%02d:%02d Uhr", t.tm_hour, t.tm_min);
            tm day = t;
            day.tm_hour = day.tm_min = day.tm_sec = 0;
            line = DayLabel(day, false) + ", " + clock + "  \xc2\xb7  " + Until(at);
        } else
            line = problem;
        Icon(dl, ImVec2(p.x + S(20), p.y + h * 0.5f), 13, problem.empty() ? col::Text : col::Amber, problem.empty() ? Ico::Clock : Ico::Alert, 1.4f);
        const ImVec2 ls = Measure(F.medium, 14, line.c_str());
        TextAtEllipsis(dl, F.medium, 14, ImVec2(p.x + S(38), p.y + (h - ls.y) * 0.5f), problem.empty() ? col::Text : col::Text2, line.c_str(), w - S(50));
        ImGui::Dummy(ImVec2(w, h));
    }
    Gap(12);
    TextWrapped(F.regular, 12.5f, col::Text3,
                "Der PC muss dann eingeschaltet sein oder im Energiesparmodus (er wird geweckt), und du musst bei Windows angemeldet sein. "
                "War er aus, holt ReelPost den Post beim n\xc3\xa4""chsten Start nach \xe2\x80\x93 bis zu 2 Stunden sp\xc3\xa4ter, danach nicht mehr.");
    if (!plan.error.empty()) {
        Gap(10);
        TextWrapped(F.regular, 13, col::Red, plan.error.c_str());
    }
    Gap(20);

    const char* go = busy ? "Wird geplant \xe2\x80\xa6" : s.dryRun ? "Probelauf planen" : "Planen";
    const float w1 = ButtonWidth("Abbrechen"), w2 = std::max(ButtonWidth("Wird geplant \xe2\x80\xa6"), ButtonWidth(go, Ico::Clock));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w1 - w2 - S(8));
    if (Button("no", "Abbrechen", Btn::Secondary, Ico::None, 0, !busy)) ImGui::CloseCurrentPopup();
    ImGui::SameLine(0, S(8));
    if (Button("yes", go, Btn::Primary, busy ? Ico::None : Ico::Clock, w2, problem.empty() && !busy && ValidateDraft().empty())) SchedulePost(at);
    if (plan.close) {
        plan.close = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Rückfrage zu einem geplanten Post: jetzt posten oder löschen
void PlanAskModal() {
    if (planAsk.want) {
        planAsk.want = false;
        ImGui::OpenPopup("##planask");
    }
    if (!BeginGlassModal("##planask", 440)) return;
    const Planned* p = nullptr;
    for (const auto& x : g_planned)
        if (x.id == planAsk.id) p = &x;
    if (!p) { // inzwischen erledigt oder gelöscht
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const std::string title = p->title.empty() ? FileName(p->video) : p->title;
    std::string names;
    int n = 0;
    for (int i = 0; i < 4; i++)
        if (p->plat[i]) names += (n++ ? ", " : "") + std::string(kNames[i]);
    if (planAsk.kind == 1) {
        const bool retry = !(p->status == "geplant" || p->status == "verpasst");
        Text(F.display, 20, col::Text, p->dryRun ? "Probelauf jetzt starten?" : "Jetzt posten?");
        Gap(2);
        std::string body = "\xe2\x80\x9e" + title + "\xe2\x80\x9c ";
        if (p->dryRun)
            body += "wird jetzt auf " + names + " ausgef\xc3\xbcllt, aber nicht ver\xc3\xb6""ffentlicht.";
        else if (retry)
            body += "wird jetzt noch einmal gepostet \xe2\x80\x93 nur dort, wo es nicht geklappt hat: " + names + ".";
        else
            body += "wird sofort ver\xc3\xb6""ffentlicht auf: " + names + ". Der geplante Termin entf\xc3\xa4llt damit.";
        body += "\n\nW\xc3\xa4hrenddessen \xc3\xb6""ffnet sich ein Chrome-Fenster \xe2\x80\x93 bitte nicht bedienen, bis ReelPost fertig ist.";
        TextWrapped(F.regular, 14, col::Text2, body.c_str());
    } else {
        Text(F.display, 20, col::Text, "Geplanten Post l\xc3\xb6schen?");
        Gap(2);
        const std::string body = "\xe2\x80\x9e" + title + "\xe2\x80\x9c (" + PlannedWhen(p->at) + ") wird nicht gepostet. Dein Originalvideo bleibt, wo es ist.";
        TextWrapped(F.regular, 14, col::Text2, body.c_str());
    }
    Gap(16);
    const char* yes = planAsk.kind == 1 ? (p->dryRun ? "Starten" : "Jetzt posten") : "L\xc3\xb6schen";
    const bool canRun = planAsk.kind != 1 || (!engine::Running() && !AnyPlannedBusy());
    const float w1 = ButtonWidth("Abbrechen"), w2 = ButtonWidth(yes);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - w1 - w2 - S(8));
    if (Button("no", "Abbrechen", Btn::Secondary)) ImGui::CloseCurrentPopup();
    ImGui::SameLine(0, S(8));
    if (Button("yes", yes, planAsk.kind == 1 ? Btn::Primary : Btn::Danger, Ico::None, 0, canRun)) {
        const std::string id = p->id;
        const int kind = planAsk.kind;
        ImGui::CloseCurrentPopup();
        if (kind == 1)
            PostPlannedNow(id);
        else
            RemovePlanned(id);
    }
    if (!canRun) {
        Gap(8);
        TextWrapped(F.regular, 12.5f, col::Text3, "Gerade l\xc3\xa4uft schon ein Upload \xe2\x80\x93 bitte warten, bis er fertig ist.");
    }
    ImGui::EndPopup();
}

void ViewComposeForm() {
    Header("Neuer Post", nullptr);

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();

    // Höhe: was zwischen Überschrift und Leiste frei ist. Die Vorschau bleibt 9:16 und wird nie
    // breiter als ein knappes Drittel der Spalte; daraus ergibt sich die Höhe beider Spalten.
    const float top = o.y + ImGui::GetScrollY();
    float H = vp->Size.y - DockReserve() - S(28) - top;
    H = std::min(H, (float)(int)(g_W * 0.30f * 16.0f / 9.0f));
    H = (float)(int)std::clamp(H, S(336), S(560));
    const float pw = (float)(int)(H * 9.0f / 16.0f), gap = S(44), rw = g_W - pw - gap;

    Preview(pw, H);

    const float x = o.x + pw + gap, bottom = o.y + H;
    const float lg = Measure(F.label, LabelSize, "A").y + S(8); // Beschriftung + Abstand zum Feld
    const float bg = S(20), rowH = S(40), cg = S(8);            // Abstand zwischen Blöcken, Zeilenhöhe, Spaltenabstand
    const float cw = (float)(int)((rw - cg * 3) / 4);           // Raster: vier Spalten
    auto labelRight = [&](float right, float y, const char* text, ImU32 color = col::Text3) { LabelAt(dl, ImVec2(right - Measure(F.label, LabelSize, text).x, y), text, color); };

    // Titel und Sichtbarkeit – beides gilt nur für YouTube und teilt sich die erste Zeile
    static const char* vis[3] = {"\xc3\x96""ffentlich", "Nicht gelistet", "Privat"};
    const float half = cw * 2 + cg; // zwei Rasterspalten
    const float segW = std::max(rw - half - cg, SegmentedWidth(vis, 3)), titleW = rw - segW - cg;
    float y = o.y;
    LabelAt(dl, ImVec2(x, y), "YOUTUBE-TITEL");
    LabelAt(dl, ImVec2(x + titleW + cg, y), "YOUTUBE-SICHTBARKEIT");
    ImGui::SetCursorScreenPos(ImVec2(x, y + lg));
    const bool emojis = emoji::Ready();
    const float fh = ImGui::GetFontSize() + ImGui::GetStyle().FramePadding.y * 2; // Höhe eines einzeiligen Felds
    const float titleIn = emojis ? titleW - fh - S(6) : titleW;
    InputLine("##title", "Leer = erste Zeile der Beschreibung", s.title, sizeof(s.title), titleIn);
    const ImVec2 titleA = ImGui::GetItemRectMin(), titleB = ImGui::GetItemRectMax();
    const float fieldH = ImGui::GetItemRectSize().y, fieldBottom = ImGui::GetItemRectMax().y;
    if (emojis) EmojiButton("title", ImVec2(titleB.x + S(6), titleA.y), fieldH, FieldId("##title"), s.title, sizeof(s.title), true, ImVec2(0, 0), ImVec2(0, 0)); // Auswahl klappt unter dem Knopf auf
    ImGui::SetCursorScreenPos(ImVec2(x + titleW + cg, y + lg));
    Segmented("##vis", vis, 3, &s.visibility, segW, fieldH);
    y = fieldBottom + bg;

    // Die beiden unteren Zeilen stehen fest am Fuß, die Beschreibung füllt den Rest
    const float lastY = bottom - rowH, platY = lastY - lg - bg - rowH, areaBottom = platY - lg - bg;

    // Beschreibung
    LabelAt(dl, ImVec2(x, y), "BESCHREIBUNG");
    char count[48];
    const int chars = emoji::Length(s.caption);
    snprintf(count, sizeof(count), "%d / 2.200", chars);
    labelRight(x + rw, y, count, chars > 2200 ? col::Amber : col::Text3);
    ImGui::SetCursorScreenPos(ImVec2(x, y + lg));
    {
        const ImVec2 ca(x, y + lg), cb(x + rw, std::max(y + lg + S(48), areaBottom));
        const float bar = emojis && cb.y - ca.y > S(150) ? S(38) : 0; // unten im Feld: Leiste mit dem Emoji-Knopf
        InputArea("##caption", "Text und #Hashtags f\xc3\xbcr alle Plattformen \xe2\x80\xa6", s.caption, sizeof(s.caption), ImVec2(rw, cb.y - ca.y), bar);
        if (bar > 0) {
            EmojiButton("caption", ImVec2(ca.x + S(6), cb.y - bar + S(2)), S(30), FieldId("##caption"), s.caption, sizeof(s.caption), false, ca, cb);
        } else if (emojis) { // niedriges Feld: der Knopf steht oben neben dem Zähler
            const float bs = S(24);
            EmojiButton("caption", ImVec2(x + rw - Measure(F.label, LabelSize, count).x - S(10) - bs, ca.y - S(4) - bs), bs, FieldId("##caption"), s.caption, sizeof(s.caption), false, ca, cb);
        }
    }

    // Plattformen
    LabelAt(dl, ImVec2(x, platY - lg), "PLATTFORMEN");
    for (int i = 0; i < 4; i++) {
        const float cx = x + i * (cw + cg);
        ImGui::SetCursorScreenPos(ImVec2(cx, platY));
        PlatformChip(i, i == 3 ? x + rw - cx : cw, rowH);
    }

    // Letzte Zeile: TikTok Shop (nur wenn das Konto Produkte hat) und Thumbnail, ausgerichtet am Raster darüber
    float tx = x;
    if (shop.available) {
        tx = x + half + cg;
        LabelAt(dl, ImVec2(x, lastY - lg), "TIKTOK SHOP");
        char cnt[40];
        if (s.plat[1] && !shop.picked.empty())
            snprintf(cnt, sizeof(cnt), "%d VERKN\xc3\x9cPFT", (int)shop.picked.size());
        else
            snprintf(cnt, sizeof(cnt), "%d PRODUKTE", (int)shop.products.size());
        labelRight(x + half, lastY - lg, cnt);
        ImGui::SetCursorScreenPos(ImVec2(x, lastY));
        ShopField(half, rowH);
    }
    LabelAt(dl, ImVec2(tx, lastY - lg), "THUMBNAIL");
    labelRight(x + rw, lastY - lg, "OPTIONAL");
    ImGui::SetCursorScreenPos(ImVec2(tx, lastY));
    ThumbField(x + rw - tx, rowH);

    ImGui::SetCursorScreenPos(o);
    ImGui::Dummy(ImVec2(g_W, H));
}

// ---------------------------------------------------------------- Seite: Neuer Post – Fortschritt

void ViewRun(const RunState& run) {
    int done = 0, good = 0;
    for (const auto& key : run.order) {
        auto it = run.platforms.find(key);
        if (it == run.platforms.end()) continue;
        const std::string& st = it->second.state;
        if (st != "waiting" && st != "running") done++;
        if (st == "ok" || st == "dry") good++;
    }
    const int total = (int)run.order.size();

    std::string title, sub;
    if (run.running) {
        title = run.dryRun ? "Probelauf l\xc3\xa4uft" : "Upload l\xc3\xa4uft";
        sub = "Chrome arbeitet gerade f\xc3\xbcr dich \xe2\x80\x93 bitte das Browserfenster nicht bedienen.";
    } else if (!run.fatal.empty() && total == 0) {
        title = "Das hat nicht geklappt";
        sub = "Der Vorgang konnte nicht gestartet werden.";
    } else if (good == total && total > 0) {
        title = run.dryRun ? "Probelauf erfolgreich" : "Ver\xc3\xb6""ffentlicht";
        sub = run.dryRun ? "Alles ausgef\xc3\xbcllt, nichts ver\xc3\xb6""ffentlicht." : "Dein Reel ist auf allen ausgew\xc3\xa4hlten Plattformen online.";
    } else {
        title = "Fertig \xe2\x80\x93 mit Auff\xc3\xa4lligkeiten";
        sub = "Bitte die markierten Plattformen pr\xc3\xbc""fen, bevor du etwas wiederholst.";
    }

    const float top = Header(title.c_str(), sub.c_str());
    const ImVec2 after = ImGui::GetCursorScreenPos();
    if (run.running) {
        HeaderActions(top, ButtonWidth("Abbrechen"));
        if (Button("cancel", "Abbrechen", Btn::Danger)) engine::Cancel();
    } else {
        const float b1 = ButtonWidth("Zur\xc3\xbc""ck zum Entwurf"), b2 = ButtonWidth("Neuer Post", Ico::Plus);
        HeaderActions(top, b1 + b2 + S(8));
        if (Button("back", "Zur\xc3\xbc""ck zum Entwurf", Btn::Secondary)) {
            s.showRun = false;
            if (!g_demo) engine::Clear();
        }
        ImGui::SameLine(0, S(8));
        if (Button("fresh", "Neuer Post", Btn::Primary, Ico::Plus)) {
            s.showRun = false;
            ResetDraft();
            if (!g_demo) engine::Clear();
        }
    }
    ImGui::SetCursorScreenPos(after);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto Notice = [&](const std::string& text, ImU32 color) {
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        Icon(dl, ImVec2(p.x + S(7), p.y + S(9)), 12, color, Ico::Alert, 1.3f);
        TextAtEllipsis(dl, F.regular, 13, ImVec2(p.x + S(24), p.y), col::Text2, text.c_str(), g_W - S(24));
        ImGui::Dummy(ImVec2(g_W, S(20)));
    };
    for (const auto& w : run.warnings) Notice(w, col::Amber);
    if (!run.fatal.empty()) Notice(run.fatal, col::Red);
    if (!run.warnings.empty() || !run.fatal.empty()) Gap(12);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
    if (total > 0) {
        // Gesamtfortschritt: eine einzige Linie, die sich füllt
        char prog[64];
        snprintf(prog, sizeof(prog), "%d VON %d ABGESCHLOSSEN", done, total);
        Label(prog);
        ImGui::Dummy(ImVec2(g_W, S(10)));
        {
            const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
            const float frac = Smooth(ImGui::GetID("##progress"), (float)done / total, 8.0f);
            dl->AddRectFilled(p, ImVec2(p.x + g_W, p.y + S(2)), WhiteA(0.09f));
            if (frac > 0) dl->AddRectFilled(p, ImVec2(p.x + g_W * frac, p.y + S(2)), run.running ? col::Text : (good == total ? col::Green : col::Amber));
            ImGui::Dummy(ImVec2(g_W, S(2)));
        }
        for (size_t r = 0; r < run.order.size(); r++) {
            const int i = PlatformIndex(run.order[r]);
            if (i < 0) continue;
            const PlatformRun& pr = run.platforms.at(run.order[r]);
            const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
            const float h = S(66);
            const bool active = pr.state != "waiting" && pr.state != "cancelled";
            BrandIcon(dl, ImVec2(p.x + S(12), p.y + h * 0.5f), 19, i, active, WhiteA(0.40f));

            float right = p.x + g_W;
            const StatusLook look = LookFor(pr.state);
            if (pr.state == "running") {
                Spinner(dl, ImVec2(right - S(8), p.y + h * 0.5f), S(6.5f));
                right -= S(28);
            } else {
                const ImVec2 ss = StatusSize(look.label);
                StatusAt(dl, ImVec2(right - ss.x, p.y + (h - ss.y) * 0.5f), look.label, look.color);
                right -= ss.x + S(22);
            }
            if (!pr.url.empty()) {
                const ImVec2 ls = LinkSize("\xc3\x96""ffnen", Ico::ArrowUpRight);
                ImGui::SetCursorScreenPos(ImVec2(right - ls.x, p.y + (h - ls.y) * 0.5f));
                ImGui::PushID(i);
                if (Link("open", "\xc3\x96""ffnen", col::Text2, Ico::ArrowUpRight)) host::OpenExternal(host::Wide(pr.url));
                ImGui::PopID();
                right -= ls.x + S(22);
            }

            const float tx = p.x + S(34);
            TextAt(dl, F.medium, 14, ImVec2(tx, p.y + S(14)), active ? col::Text : col::Text3, kNames[i]);
            std::string detail = pr.step;
            ImU32 dc = col::Text3;
            if (!pr.error.empty()) {
                detail = pr.error;
                dc = pr.state == "unconfirmed" ? col::Amber : col::Red;
            } else if (!pr.note.empty()) {
                detail = pr.note;
            } else if (pr.state == "waiting") {
                detail = "Wartet auf die vorherige Plattform";
            } else if (pr.state == "ok") {
                detail = std::string(kKinds[i]) + " ver\xc3\xb6""ffentlicht";
            } else if (pr.state == "dry") {
                detail = "Bis zum Ver\xc3\xb6""ffentlichen-Button gepr\xc3\xbc""ft";
            } else if (pr.state == "running" && detail.empty()) {
                detail = "Wird vorbereitet \xe2\x80\xa6";
            }
            TextAtEllipsis(dl, F.regular, 13, ImVec2(tx, p.y + S(35)), dc, detail.c_str(), right - tx);
            Hairline(dl, g_L, g_L + g_W, p.y + h);
            ImGui::SetCursorScreenPos(p);
            ImGui::Dummy(ImVec2(g_W, h + 1));
        }
    } else if (run.running) {
        const ImVec2 p(g_L, ImGui::GetCursorScreenPos().y);
        Spinner(dl, ImVec2(p.x + S(8), p.y + S(10)), S(6.5f));
        TextAt(dl, F.medium, 14, ImVec2(p.x + S(28), p.y + S(1)), col::Text, "Browser wird gestartet \xe2\x80\xa6");
        ImGui::Dummy(ImVec2(g_W, S(28)));
    }
    ImGui::PopStyleVar();

    Gap(14);
    if (Link("log", s.showLog ? "Protokoll ausblenden" : "Protokoll anzeigen", col::Text3, s.showLog ? Ico::ChevronDown : Ico::ChevronRight)) s.showLog = !s.showLog;
    if (s.showLog) {
        Gap(2);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, WhiteA(0.025f));
        ImGui::PushStyleColor(ImGuiCol_Border, col::Line);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(18), S(14)));
        ImGui::BeginChild("##logbox", ImVec2(g_W, S(190)), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, S(5)));
        for (const auto& line : run.log) Text(F.mono, 12, col::Text2, line.c_str());
        ImGui::PopStyleVar();
        if (run.running && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - S(30)) ImGui::SetScrollHereY(1.0f);
        ImGui::EndChild();
    }
}

// ---------------------------------------------------------------- Titelleiste

// Ersetzt die Windows-Titelleiste: Marke, Navigation, Status und Fensterknöpfe auf Milchglas.
void TitleBar(const RunState& run, float barH) {
    const float W = ImGui::GetMainViewport()->Size.x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    Frost(dl, ImVec2(0, 0), ImVec2(W, barH), 0, 0.55f);
    Hairline(dl, 0, W, barH - 1);
    std::vector<host::Rect> holes;
    const float mid = barH * 0.5f;

    float x = S(20);
    LogoMark(dl, ImVec2(x + S(6), mid), 13);
    const ImVec2 ws = Measure(F.semi, 14, "ReelPost");
    TextAt(dl, F.semi, 14, ImVec2(x + S(20), mid - ws.y * 0.5f), col::Text, "ReelPost");
    x += S(20) + ws.x + S(14);
    dl->AddLine(ImVec2(x, mid + S(9)), ImVec2(x + S(7), mid - S(9)), WhiteA(0.18f), Scale);
    x += S(7) + S(12);

    // Navigation: Die Glasmarke gleitet zum aktiven Eintrag.
    static const char* tabs[4] = {"\xc3\x9c""bersicht", "Neuer Post", "Verlauf", "Konten"};
    const float th = S(30), ty = (float)(int)((barH - th) * 0.5f), padX = S(12);
    float tx[4], tw[4];
    for (int i = 0; i < 4; i++) {
        tw[i] = Measure(F.medium, 13.5f, tabs[i]).x + padX * 2;
        tx[i] = x;
        x += tw[i] + S(2);
    }
    const float px = Smooth(ImGui::GetID("##pillx"), tx[s.page], 18.0f), pw = Smooth(ImGui::GetID("##pillw"), tw[s.page], 18.0f);
    Glass(dl, ImVec2(px, ty), ImVec2(px + pw, ty + th), S(7), 1.25f, 0.95f);
    for (int i = 0; i < 4; i++) {
        ImGui::SetCursorScreenPos(ImVec2(tx[i], ty));
        const bool clicked = ImGui::InvisibleButton(tabs[i], ImVec2(tw[i], th));
        const bool hov = ImGui::IsItemHovered();
        if (clicked) s.page = (Page)i;
        const ImVec2 ts = Measure(F.medium, 13.5f, tabs[i]);
        TextAt(dl, F.medium, 13.5f, ImVec2(tx[i] + padX, ty + (th - ts.y) * 0.5f), s.page == i || hov ? col::Text : col::Text2, tabs[i]);
        holes.push_back({tx[i], ty, tx[i] + tw[i], ty + th});
    }

    // Fensterknöpfe
    const float bw = S(46);
    const Ico icons[3] = {Ico::Minimize, host::IsMaximized() ? Ico::Restore : Ico::Maximize, Ico::Close};
    const host::WindowCmd cmds[3] = {host::WindowCmd::Minimize, host::WindowCmd::ToggleMaximize, host::WindowCmd::Close};
    const char* ids[3] = {"##min", "##max", "##close"};
    for (int k = 0; k < 3; k++) {
        const ImVec2 a(W - bw * (3 - k), 0), b(a.x + bw, barH - 1);
        ImGui::SetCursorScreenPos(a);
        const bool clicked = ImGui::InvisibleButton(ids[k], ImVec2(bw, barH - 1));
        const bool hov = ImGui::IsItemHovered();
        if (hov) dl->AddRectFilled(a, b, k == 2 ? IM_COL32(196, 43, 28, 255) : WhiteA(0.07f));
        Icon(dl, ImVec2(a.x + bw * 0.5f, mid), 10, hov ? col::Text : col::Text2, icons[k], 1.0f);
        if (clicked) host::Window(cmds[k]);
        holes.push_back({a.x, a.y, b.x, b.y});
    }

    // Status
    const char* st = "BEREIT";
    if (run.running) st = run.command == "post" ? (run.dryRun ? "PROBELAUF L\xc3\x84UFT" : "UPLOAD L\xc3\x84UFT") : run.command == "login" || run.command == "firefly" ? "LOGIN GE\xc3\x96""FFNET" : "PR\xc3\x9c""FUNG L\xc3\x84UFT";
    char zoomText[24];
    const bool showZoom = ImGui::GetTime() < s.zoomShownUntil;
    if (showZoom) {
        snprintf(zoomText, sizeof(zoomText), "GR\xc3\x96\xc3\x9f""E %d %%", (int)(s.zoom * 100 + 0.5f));
        st = zoomText;
        Animate();
    }
    const ImVec2 ss = Measure(F.label, LabelSize, st);
    const float sx = W - bw * 3 - S(18) - ss.x;
    LabelAt(dl, ImVec2(sx, mid - ss.y * 0.5f), st, run.running ? col::Text2 : col::Text3);
    if (run.running) {
        Spinner(dl, ImVec2(sx - S(14), mid), S(5), col::Text2);
    } else {
        dl->AddCircleFilled(ImVec2(sx - S(12), mid), S(6.5f), Alpha(col::Green, 0.14f), 20);
        dl->AddCircleFilled(ImVec2(sx - S(12), mid), S(3), col::Green, 16);
    }

    host::SetCaption(barH, holes);
}

} // namespace

// ---------------------------------------------------------------- app::

namespace app {

void Init(const std::vector<std::wstring>& args) {
    engine::Init();
    LoadSettings();
    LoadAccounts();
    LoadFirefly();
    LoadHistory();
    LoadStats();
    LoadProducts();
    LoadPlanned();

    // Entwicklerschalter für Screenshots und Selbsttests:
    // --page=0..3, --demo, --demo-history, --log, --zoom=, --size=BxH, --video=, --thumb=, --caption=, --only=, --autostart, --confirm
    bool autostart = false;
    int sizeW = 0, sizeH = 0;
    // Dateien als Argument (Video oder Bild auf die ReelPost.exe gezogen, "Öffnen mit") landen direkt im Entwurf
    std::vector<std::wstring> files;
    for (const auto& a : args) {
        if (a.rfind(L"--", 0) == 0) { g_devRun = true; continue; }
        files.push_back(a);
    }
    ClearThumbDir(); // Arbeitsdateien eines früheren Entwurfs (der Entwurf selbst wird nicht gespeichert)
    RefreshCodex();
    if (!files.empty()) OnDropFiles(files);
    for (const auto& a : args) {
        if (a.rfind(L"--page=", 0) == 0) s.page = (Page)std::clamp(_wtoi(a.c_str() + 7), 0, 3);
        if (a == L"--demo") {
            g_demo = true;
            s.page = PageCompose;
            s.showRun = true;
            g_demoRun.command = "post";
            g_demoRun.running = true;
            g_demoRun.order = {"youtube", "tiktok", "instagram", "facebook"};
            g_demoRun.platforms["youtube"].state = "ok";
            g_demoRun.platforms["youtube"].url = "https://youtube.com/shorts/demo";
            g_demoRun.platforms["tiktok"].state = "running";
            g_demoRun.platforms["tiktok"].step = "Beschreibung eintragen \xe2\x80\xa6";
            g_demoRun.platforms["instagram"].state = "waiting";
            g_demoRun.platforms["facebook"].state = "waiting";
            g_demoRun.log = {"YouTube  \xc2\xb7  Datei ausw\xc3\xa4hlen \xe2\x80\xa6", "YouTube  \xc2\xb7  Fertig.", "TikTok  \xc2\xb7  Beschreibung eintragen \xe2\x80\xa6"};
        }
        if (a == L"--demo-history") g_demoHistory = true;
        if (a == L"--stats-busy") g_statsLoading = true; // Anzeige „Klicks werden geladen“ (holt nichts)
        if (a == L"--demo-firefly") {                    // Anzeige „Firefly verbunden“ (verbindet nichts)
            firefly.loggedIn = true;
            firefly.name = "Demo";
            firefly.email = "demo@example.com";
            s.aiProvider = 1;
        }
        if (a == L"--play") g_devPlay = true;            // Video sofort abspielen
        if (a == L"--mute") s.muted = true;              // ohne Ton
        if (a.rfind(L"--player-log=", 0) == 0) g_devPlayerLog = a.substr(13);
        if (a.rfind(L"--seek=", 0) == 0) {               // an eine Stelle springen (Sekunden) und dort stehen bleiben
            g_devPlay = true;
            g_devSeek = _wtof(a.c_str() + 7);
        }
        if (a == L"--log") s.showLog = true;
        if (a.rfind(L"--zoom=", 0) == 0) s.zoom = std::clamp((float)_wtof(a.c_str() + 7), host::ZoomMin, host::ZoomMax);
        if (a.rfind(L"--video=", 0) == 0) SetVideo(a.substr(8));
        if (a.rfind(L"--thumb=", 0) == 0) SetThumb(a.substr(8));
        if (a.rfind(L"--caption=", 0) == 0) strncpy_s(s.caption, host::Utf8(a.substr(10)).c_str(), _TRUNCATE);
        if (a.rfind(L"--emoji-check=", 0) == 0) {
            // Selbsttest: Beschreibung in die innere Schreibweise und zurück; schreibt beides in eine Datei und beendet die App
            const std::string in = emoji::ToInternal(s.caption), out = emoji::ToExternal(in);
            std::ofstream f(a.substr(14), std::ios::binary);
            f << out << "\n" << in << "\n" << emoji::Length(in.c_str()) << "\n";
            f.close();
            ExitProcess(0);
        }
        if (a.rfind(L"--only=", 0) == 0) // nur eine Plattform (0..3)
            for (int i = 0; i < 4; i++) s.plat[i] = i == _wtoi(a.c_str() + 7);
        if (a.rfind(L"--size=", 0) == 0) swscanf_s(a.c_str() + 7, L"%dx%d", &sizeW, &sizeH);
        if (a == L"--autostart") autostart = true;
        if (a == L"--confirm") s.wantConfirm = true; // Rückfrage sofort zeigen
        if (a == L"--dry") s.dryRun = true;          // Probelauf eingeschaltet (z. B. zum Testen von „Planen“)
        if (a == L"--plan") plan.want = true;        // Fenster „Post planen“ sofort zeigen
        if (a == L"--products") shop.wantOpen = true; // Produktauswahl sofort zeigen
        if (a == L"--studio") studio.wantOpen = true;  // Thumbnail-Studio sofort zeigen
        if (a.rfind(L"--studio-t=", 0) == 0) g_devStudioT = _wtof(a.c_str() + 11); // Stelle im Video (Sekunden)
        if (a.rfind(L"--studio-ref=", 0) == 0) g_devRefs.push_back(a.substr(13));  // Vorlage für die KI vorbelegen
        if (a.rfind(L"--query=", 0) == 0) strncpy_s(shop.query, host::Utf8(a.substr(8)).c_str(), _TRUNCATE);
        if (a.rfind(L"--pick=", 0) == 0) { // Produkte vorwählen: Positionen in der Liste, z. B. --pick=0,3
            std::wistringstream in(a.substr(7));
            for (std::wstring part; std::getline(in, part, L',');) {
                const size_t i = (size_t)_wtoi(part.c_str());
                if (i < shop.products.size() && !FindPicked(shop.products[i].id)) TogglePicked(shop.products[i]);
            }
        }
    }
    if (g_demoHistory) DemoHistory();
    // Konten ohne Namen (z. B. nach einem Update): einmal im Hintergrund nachlesen, auf welchem Profil gepostet wird
    if (!g_devRun)
        for (const auto& a : s.accounts)
            if (a.loggedIn && a.name.empty() && a.handle.empty()) {
                RefreshProfiles();
                break;
            }
    // Produktliste beim Start auffrischen, wenn sie fehlt oder älter als zehn Minuten ist
    if (!g_devRun && s.accounts[1].loggedIn && (!shop.known || time(nullptr) - shop.fetchedAt > 600)) RefreshProducts();
    s.zoom = host::FitZoom(s.zoom); // kleine Bildschirme: so verkleinern, dass das Fenster ganz draufpasst
    host::SetZoom(s.zoom, true);
    if (sizeW > 0 && sizeH > 0)
        host::RestoreWindow(sizeW, sizeH, false);
    else if (!g_devRun && s.winW > 0 && s.winH > 0)
        host::RestoreWindow(s.winW, s.winH, s.winMax);
    // Selbsttest: startet sofort einen Probelauf (veröffentlicht nie etwas)
    if (autostart && ValidateDraft().empty()) {
        s.dryRun = true;
        s.page = PageCompose;
        StartPost();
    }
}

void Shutdown() {
    if (!g_devRun) SaveSettings(); // Entwicklerschalter sollen keine Einstellungen hinterlassen
    player::Close();
    host::FreeTexture(s.videoTex);
    host::FreeTexture(s.thumbTex);
    for (auto& a : s.accounts) host::FreeTexture(a.tex);
    for (auto& p : shop.products) host::FreeTexture(p.tex);
    for (auto& kv : g_plannedTex) host::FreeTexture(kv.second);
    ResetStudio(true); // der Entwurf endet mit der App – Standbilder und KI-Versionen werden nicht aufgehoben
    CancelCodexLogin(); // eine offene Anmeldung nicht verwaist weiterlaufen lassen
    engine::Shutdown();
}

bool Animating() {
    if (g_uiAnimating || g_demo || g_playerMoving || g_planBusy.load() || AnyPlannedBusy() || g_shopLoading.load() || g_statsLoading.load() || g_profilesLoading.load() || g_aiBusy.load() || g_codexLogin.load() || g_scrubPending.load()) return true;
    if (engine::Running()) return true;
    return !s.video.empty() && s.videoMeta.empty(); // Vorschau wird noch erzeugt
}

bool ConfirmClose(HWND__* hwnd) {
    const RunState run = engine::Snapshot();
    if (!run.running || run.command != "post") return true;
    return MessageBoxW(hwnd, L"Es läuft gerade ein Upload. Wenn du ReelPost jetzt schließt, wird er abgebrochen.\n\nPlattformen, die schon fertig sind, bleiben veröffentlicht.\n\nTrotzdem schließen?", L"ReelPost",
                       MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

void OnDropFiles(const std::vector<std::wstring>& files) {
    for (const auto& f : files) {
        const std::string ext = LowerExt(f);
        if (ext == "jpg" || ext == "jpeg" || ext == "png") {
            if (g_studioOpen)
                AddRefImage(f); // im Thumbnail-Studio abgelegt: Vorlage für die KI
            else
                SetThumb(f);
        } else if (ext == "mp4" || ext == "mov" || ext == "m4v" || ext == "webm" || ext == "mkv" || ext == "avi")
            SetVideo(f);
    }
    if (!engine::Running()) {
        s.page = PageCompose;
        s.showRun = false;
    }
}

void Frame() {
    PollProbe();
    PollStudio();
    PollCodex();
    PollPlanned();
    PollPlan();
    // Player: läuft nur, solange die Vorschau zu sehen ist; sonst anhalten und ffmpeg beenden
    if (player::IsOpen() && g_previewFrame < ImGui::GetFrameCount() - 1) player::Suspend();
    if (g_devPlay && s.videoTex.srv && s.videoDur > 0) { // Entwicklerschalter --play / --seek=
        g_devPlay = false;
        if (EnsurePlayer()) {
            if (g_devSeek >= 0) player::Seek(g_devSeek);
            else player::Play();
        }
    }
    g_playerMoving = player::Update();
    if (!g_devPlayerLog.empty()) {
        static double last = -1;
        if (ImGui::GetTime() - last >= 0.5) {
            last = ImGui::GetTime();
            std::ofstream f(g_devPlayerLog, std::ios::app);
            f << ImGui::GetTime() << "  " << player::DebugInfo() << "\n";
        }
        host::RequestRedraw();
    }
    g_coverLoads = 0;
    if (g_shopReady.exchange(false)) LoadProducts();
    if (g_statsReady.exchange(false)) LoadStats();
    if (g_accountsReady.exchange(false)) LoadAccounts();

    // Größe der Oberfläche: Strg + Plus / Minus / 0
    if (ImGui::GetIO().KeyCtrl) {
        float z = s.zoom;
        if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd)) z += 0.05f;
        if (ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract)) z -= 0.05f;
        if (ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false)) z = host::ZoomDefault;
        z = std::clamp(z, host::ZoomMin, host::ZoomMax);
        if (z != s.zoom) {
            s.zoom = z;
            host::SetZoom(z, false);
            if (!g_devRun) SaveSettings();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Equal) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd) || ImGui::IsKeyPressed(ImGuiKey_Minus) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract) ||
            ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false))
            s.zoomShownUntil = ImGui::GetTime() + 1.6;
    }
    const RunState run = g_demo ? g_demoRun : engine::Snapshot();

    // Ein Vorgang ist gerade zu Ende gegangen
    if (s.wasRunning && !run.running) {
        LoadAccounts();
        if (!g_demoHistory) LoadHistory();
        // frisch veröffentlicht: die Posts zuordnen, damit die Logos im Verlauf gleich zu ihnen führen
        if (s.lastCommand == "post" && !run.dryRun && !g_devRun) RefreshStats();
        // Veröffentlicht: Standbilder und KI-Versionen werden nicht mehr gebraucht
        if (s.lastCommand == "post" && run.ok && !run.dryRun) {
            if (InThumbDir(s.thumb)) SetThumb(L"");
            ResetStudio(true);
        }
        if (s.lastCommand == "planned") {
            LoadPlanned();
            if (!run.dryRun && !g_devRun) RefreshStats();
        }
        if (s.lastCommand == "check" || s.lastCommand == "firefly") LoadFirefly();
        if (s.lastCommand == "login" || s.lastCommand == "check" || s.lastCommand == "firefly") s.notice = run.fatal;
        if (s.lastCommand == "login" && run.ok)
            StartEngine("check", L"check");
        else if (s.lastCommand == "check" && !g_devRun)
            RefreshProducts(); // das TikTok-Konto kann gewechselt haben
    }
    s.wasRunning = run.running;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float barH = S(52);
    const bool form = s.page == PageCompose && !s.showRun;

    // Inhalt: ein Fenster über die ganze Fläche, das unter der Titelleiste durchscrollt
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    {
        static int lastView = -1;
        const int view = (int)s.page * 2 + (form ? 0 : 1);
        if (view != lastView) ImGui::SetScrollY(0);
        lastView = view;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        // Licht von oben – steht fest, während der Inhalt scrollt
        const Texture& glow = host::Glow();
        if (glow.srv) {
            const float gx = (float)(int)((vp->Size.x - (float)glow.w) * 0.5f);
            dl->AddImage(ImTextureRef((ImTextureID)(intptr_t)glow.srv), ImVec2(gx, 0), ImVec2(gx + (float)glow.w, (float)glow.h));
        }

        if (form) PreviewHalo(dl);

        g_W = (float)(int)std::min(vp->Size.x - S(56) * 2, S(1040));
        g_L = (float)(int)((vp->Size.x - g_W) * 0.5f);
        ImGui::Indent(g_L);
        ImGui::SetCursorPosY(barH + S(36));

        switch (s.page) {
        case PageDashboard: ViewDashboard(); break;
        case PageCompose:
            if (s.showRun)
                ViewRun(run);
            else
                ViewComposeForm();
            break;
        case PageHistory: ViewHistory(); break;
        case PageAccounts: ViewAccounts(run); break;
        }
        if (form)
            ImGui::Dummy(ImVec2(0, DockReserve() + S(28) - ImGui::GetStyle().ItemSpacing.y - S(2)));
        else
            Gap(56);
        ImGui::Unindent(g_L);

        // schmale Anzeige statt Scrollleiste
        const float maxY = ImGui::GetScrollMaxY();
        if (maxY > 0) {
            const float viewH = vp->Size.y - barH, trackH = viewH - S(12);
            const float thumbH = std::max(S(36), trackH * viewH / (viewH + maxY));
            const float y = barH + S(6) + (trackH - thumbH) * (ImGui::GetScrollY() / maxY);
            dl->PushClipRectFullScreen();
            dl->AddRectFilled(ImVec2(vp->Size.x - S(7), y), ImVec2(vp->Size.x - S(4), y + thumbH), WhiteA(0.16f), S(2));
            dl->PopClipRect();
        }
    }
    ImGui::End();

    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(ImVec2(vp->Size.x, barH));
    ImGui::Begin("##bar", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    TitleBar(run, barH);
    ImGui::End();

    PlanModal();    // bleibt auch nach dem Wechsel zur Übersicht zuständig, bis es sich schließt
    PlanAskModal();
    if (form) {
        ComposeDock();
        ConfirmModal();
        ProductPicker();
        ThumbStudioModal();
        EmojiPicker();
    }

    g_uiAnimating = TakeAnimating();
}

} // namespace app

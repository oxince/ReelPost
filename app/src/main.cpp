// ReelPost – Fenster, DirectX 11 und Hauptschleife. Die Oberfläche selbst steht in app.cpp.
#include <windows.h>
#include <commdlg.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "stb_image.h"

#include "emoji.h"
#include "host.h"
#include "ui.h"
#include <algorithm>
#include <string>
#include <vector>
#include <sstream>
#include <cmath>
#include <d3dcompiler.h>

static ID3D11Device* g_device = nullptr;
static ID3D11DeviceContext* g_context = nullptr;
static IDXGISwapChain* g_swapChain = nullptr;
static ID3D11RenderTargetView* g_rtv = nullptr;
static HWND g_hwnd = nullptr;
static UINT g_resizeW = 0, g_resizeH = 0;
static int g_normalW = 0, g_normalH = 0; // Fenstergröße im nicht maximierten Zustand
static bool g_isMaximized = false, g_startMaximized = false;
static bool g_occluded = false;
static float g_pendingScale = 0;
static float g_dpiScale = 1.0f; // Skalierung des Monitors
static const int kDefaultW = 1160, kDefaultH = 740, kMinW = 900, kMinH = 600; // Fenstergröße bei 100 %
static float g_zoom = host::ZoomDefault;    // Größe der Oberfläche, vom Nutzer einstellbar

static const UINT WM_APP_REDRAW = WM_APP + 1;
static const ULONG_PTR kHandover = 0x5250; // Kennung für Dateien aus einem zweiten Start

// Eigene Titelleiste (von der App jedes Bild gemeldet)
static float g_captionHeight = 0;
static std::vector<host::Rect> g_captionHoles;

static bool WindowMaximized(HWND hwnd) {
    WINDOWPLACEMENT wp = {sizeof(wp)};
    return GetWindowPlacement(hwnd, &wp) && wp.showCmd == SW_SHOWMAXIMIZED;
}

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

// ---------------------------------------------------------------- host::

namespace host {

std::wstring Wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    std::wstring p(buf, n);
    size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : p.substr(0, slash);
}

std::wstring DataDir() {
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetEnvironmentVariableW(L"REELPOST_HOME", buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n > 0 && n < sizeof(buf) / sizeof(buf[0])) {
        CreateDirectoryW(buf, nullptr);
        return buf;
    }
    std::wstring dir = L".";
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) dir = buf;
    dir += L"\\ReelPost";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

bool LoadTexture(const std::wstring& path, Texture& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load_from_file(f, &w, &h, &n, 4);
    fclose(f);
    if (!px) return false;

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sub = {};
    sub.pSysMem = px;
    sub.SysMemPitch = w * 4;
    ID3D11Texture2D* tex = nullptr;
    HRESULT hr = g_device->CreateTexture2D(&desc, &sub, &tex);
    stbi_image_free(px);
    if (FAILED(hr)) return false;
    ID3D11ShaderResourceView* srv = nullptr;
    hr = g_device->CreateShaderResourceView(tex, nullptr, &srv);
    tex->Release();
    if (FAILED(hr)) return false;
    FreeTexture(out);
    out.srv = srv;
    out.w = w;
    out.h = h;
    return true;
}

bool UpdateTexture(Texture& t, const unsigned char* rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) return false;
    if (!t.srv || t.w != w || t.h != h) {
        FreeTexture(t);
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Texture2D* tex = nullptr;
        if (FAILED(g_device->CreateTexture2D(&desc, nullptr, &tex))) return false;
        ID3D11ShaderResourceView* srv = nullptr;
        const HRESULT hr = g_device->CreateShaderResourceView(tex, nullptr, &srv);
        tex->Release();
        if (FAILED(hr)) return false;
        t.srv = srv;
        t.w = w;
        t.h = h;
    }
    ID3D11Resource* res = nullptr;
    ((ID3D11ShaderResourceView*)t.srv)->GetResource(&res);
    if (!res) return false;
    D3D11_MAPPED_SUBRESOURCE map = {};
    const bool ok = SUCCEEDED(g_context->Map(res, 0, D3D11_MAP_WRITE_DISCARD, 0, &map));
    if (ok) {
        for (int y = 0; y < h; y++) memcpy((unsigned char*)map.pData + (size_t)y * map.RowPitch, rgba + (size_t)y * w * 4, (size_t)w * 4);
        g_context->Unmap(res, 0);
    }
    res->Release();
    return ok;
}

// Die Zeichenliste des laufenden Bildes kann noch auf die Textur zeigen – freigegeben wird erst nach dem Anzeigen.
static std::vector<ID3D11ShaderResourceView*> g_retired;
void FreeTexture(Texture& t) {
    if (t.srv) g_retired.push_back((ID3D11ShaderResourceView*)t.srv);
    t = Texture();
}
static void ReleaseRetired() {
    for (auto* srv : g_retired) srv->Release();
    g_retired.clear();
}

std::wstring OpenFileDialog(const wchar_t* title, const wchar_t* filter) {
    wchar_t file[MAX_PATH * 4] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_hwnd;
    ofn.lpstrTitle = title;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = file;
    ofn.nMaxFile = (DWORD)(sizeof(file) / sizeof(file[0]));
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    return GetOpenFileNameW(&ofn) ? std::wstring(file) : L"";
}

void OpenExternal(const std::wstring& target) { ShellExecuteW(g_hwnd, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void RequestRedraw() {
    if (g_hwnd) PostMessageW(g_hwnd, WM_APP_REDRAW, 0, 0);
}

void SetCaption(float height, const std::vector<Rect>& interactive) {
    g_captionHeight = height;
    g_captionHoles = interactive;
}

void Window(WindowCmd cmd) {
    if (!g_hwnd) return;
    const WPARAM sc = cmd == WindowCmd::Minimize ? SC_MINIMIZE : cmd == WindowCmd::Close ? SC_CLOSE : WindowMaximized(g_hwnd) ? SC_RESTORE : SC_MAXIMIZE;
    PostMessageW(g_hwnd, WM_SYSCOMMAND, sc, 0);
}

bool IsMaximized() { return g_hwnd && WindowMaximized(g_hwnd); }

// Arbeitsbereich des Monitors, auf dem das Fenster liegt
static bool WorkArea(int& w, int& h) {
    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) return false;
    w = mi.rcWork.right - mi.rcWork.left, h = mi.rcWork.bottom - mi.rcWork.top;
    return true;
}

// Kleinste Fenstergröße: das Layout braucht kMinW × kMinH, aber nie mehr, als der Bildschirm hat
static POINT MinSize(float scale) {
    POINT p = {(LONG)(kMinW * scale), (LONG)(kMinH * scale)};
    int w = 0, h = 0;
    if (WorkArea(w, h)) p.x = (std::min)(p.x, (LONG)w), p.y = (std::min)(p.y, (LONG)h);
    return p;
}

float FitZoom(float zoom) {
    int w = 0, h = 0;
    if (!WorkArea(w, h)) return zoom;
    const float fit = (std::min)((float)w / (kMinW * g_dpiScale), (float)h / (kMinH * g_dpiScale));
    return (std::max)(ZoomMin, (std::min)(zoom, fit));
}

void SetZoom(float zoom, bool fitWindow) {
    g_zoom = (std::min)(ZoomMax, (std::max)(ZoomMin, zoom));
    g_pendingScale = g_dpiScale * g_zoom; // wird vor dem nächsten Bild übernommen
    if (!g_hwnd) return;
    if (!fitWindow) {
        // Beim Vergrößern der Oberfläche wächst das Fenster mit, wenn es sonst unter die Mindestgröße fiele
        if (WindowMaximized(g_hwnd) || IsIconic(g_hwnd)) return;
        RECT wr;
        if (!GetWindowRect(g_hwnd, &wr)) return;
        const int cw = wr.right - wr.left, ch = wr.bottom - wr.top;
        const POINT least = MinSize(g_pendingScale);
        const int w = (std::max)(cw, (int)least.x), h = (std::max)(ch, (int)least.y);
        if (w != cw || h != ch) SetWindowPos(g_hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        return;
    }
    // Fenster passend zur Größe der Oberfläche, aber nie größer als der Arbeitsbereich
    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) return;
    const int ww = mi.rcWork.right - mi.rcWork.left, wh = mi.rcWork.bottom - mi.rcWork.top;
    const int w = (std::min)(ww, (int)(kDefaultW * g_pendingScale)), h = (std::min)(wh, (int)(kDefaultH * g_pendingScale));
    SetWindowPos(g_hwnd, nullptr, mi.rcWork.left + (ww - w) / 2, mi.rcWork.top + (wh - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

bool WindowSize(int& w, int& h, bool& maximized) {
    if (g_normalW <= 0 || g_normalH <= 0) return false;
    w = g_normalW, h = g_normalH, maximized = g_isMaximized;
    return true;
}

void RestoreWindow(int w, int h, bool maximized) {
    if (!g_hwnd) return;
    MONITORINFO mi = {sizeof(mi)};
    if (!GetMonitorInfoW(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) return;
    const int ww = mi.rcWork.right - mi.rcWork.left, wh = mi.rcWork.bottom - mi.rcWork.top;
    w = (std::min)(ww, w), h = (std::min)(wh, h);
    SetWindowPos(g_hwnd, nullptr, mi.rcWork.left + (ww - w) / 2, mi.rcWork.top + (wh - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    g_startMaximized = maximized;
}

} // namespace host

// ---------------------------------------------------------------- Glas: Weichzeichner und Lichtschein

namespace glass {

struct Target {
    ID3D11Texture2D* tex = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    void Release() {
        if (srv) srv->Release();
        if (rtv) rtv->Release();
        if (tex) tex->Release();
        tex = nullptr, rtv = nullptr, srv = nullptr;
    }
};

static ID3D11VertexShader* vs = nullptr;
static ID3D11PixelShader* psDown = nullptr;
static ID3D11PixelShader* psBlur = nullptr;
static ID3D11SamplerState* sampler = nullptr;
static ID3D11RasterizerState* raster = nullptr;
static ID3D11Buffer* constants = nullptr;
static Target scene, a, b; // scene: Kopie des Bildes; a/b: Viertelgröße
static UINT fullW = 0, fullH = 0, quarterW = 0, quarterH = 0;
static bool ready = false;
static Texture glow;

static const char* kVS = R"(
struct VO { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };
VO main(uint id : SV_VertexID) {
    VO o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
})";

// 4 bilineare Abgriffe = 4x4-Mittel der Quelle
static const char* kPSDown = R"(
Texture2D tex : register(t0);
SamplerState smp : register(s0);
cbuffer C : register(b0) { float2 step; float2 pad; };
float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
    float4 c = tex.Sample(smp, uv + step * float2(-1, -1));
    c += tex.Sample(smp, uv + step * float2(1, -1));
    c += tex.Sample(smp, uv + step * float2(-1, 1));
    c += tex.Sample(smp, uv + step * float2(1, 1));
    return float4(c.rgb * 0.25, 1);
})";

// Gauß mit 9 Stützstellen in 5 Abgriffen, in eine Richtung
static const char* kPSBlur = R"(
Texture2D tex : register(t0);
SamplerState smp : register(s0);
cbuffer C : register(b0) { float2 step; float2 pad; };
float4 main(float4 pos : SV_POSITION, float2 uv : TEXCOORD0) : SV_TARGET {
    float4 c = tex.Sample(smp, uv) * 0.2270270270;
    c += tex.Sample(smp, uv + step * 1.3846153846) * 0.3162162162;
    c += tex.Sample(smp, uv - step * 1.3846153846) * 0.3162162162;
    c += tex.Sample(smp, uv + step * 3.2307692308) * 0.0702702703;
    c += tex.Sample(smp, uv - step * 3.2307692308) * 0.0702702703;
    return float4(c.rgb, 1);
})";

static ID3DBlob* Compile(const char* src, const char* target) {
    ID3DBlob* blob = nullptr;
    ID3DBlob* err = nullptr;
    D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, "main", target, 0, 0, &blob, &err);
    if (err) err->Release();
    return blob;
}

static void Init() {
    ID3DBlob* v = Compile(kVS, "vs_4_0");
    ID3DBlob* d = Compile(kPSDown, "ps_4_0");
    ID3DBlob* g = Compile(kPSBlur, "ps_4_0");
    bool ok = v && d && g;
    if (ok) ok = SUCCEEDED(g_device->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &vs));
    if (ok) ok = SUCCEEDED(g_device->CreatePixelShader(d->GetBufferPointer(), d->GetBufferSize(), nullptr, &psDown));
    if (ok) ok = SUCCEEDED(g_device->CreatePixelShader(g->GetBufferPointer(), g->GetBufferSize(), nullptr, &psBlur));
    if (v) v->Release();
    if (d) d->Release();
    if (g) g->Release();

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (ok) ok = SUCCEEDED(g_device->CreateSamplerState(&sd, &sampler));
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (ok) ok = SUCCEEDED(g_device->CreateRasterizerState(&rd, &raster));
    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = 16;
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (ok) ok = SUCCEEDED(g_device->CreateBuffer(&bd, nullptr, &constants));
    ready = ok;
}

static bool MakeTarget(Target& t, UINT w, UINT h, bool renderTarget) {
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (renderTarget ? D3D11_BIND_RENDER_TARGET : 0);
    if (FAILED(g_device->CreateTexture2D(&desc, nullptr, &t.tex))) return false;
    if (FAILED(g_device->CreateShaderResourceView(t.tex, nullptr, &t.srv))) return false;
    if (renderTarget && FAILED(g_device->CreateRenderTargetView(t.tex, nullptr, &t.rtv))) return false;
    return true;
}

// Vor jedem Bild: Texturen an die Fenstergröße anpassen (Zeiger bleiben danach für das ganze Bild gültig).
static void Ensure() {
    if (!ready) return;
    ID3D11Texture2D* back = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (!back) return;
    D3D11_TEXTURE2D_DESC desc;
    back->GetDesc(&desc);
    back->Release();
    if (desc.Width == fullW && desc.Height == fullH && scene.tex) return;
    scene.Release();
    a.Release();
    b.Release();
    fullW = desc.Width;
    fullH = desc.Height;
    quarterW = (std::max)(1u, fullW / 4);
    quarterH = (std::max)(1u, fullH / 4);
    if (!MakeTarget(scene, fullW, fullH, false) || !MakeTarget(a, quarterW, quarterH, true) || !MakeTarget(b, quarterW, quarterH, true)) {
        scene.Release();
        a.Release();
        b.Release();
        fullW = fullH = 0;
    }
}

static void Pass(ID3D11PixelShader* ps, ID3D11ShaderResourceView* src, Target& dst, float sx, float sy) {
    ID3D11ShaderResourceView* none = nullptr;
    g_context->PSSetShaderResources(0, 1, &none);
    g_context->OMSetRenderTargets(1, &dst.rtv, nullptr);
    const float c[4] = {sx, sy, 0, 0};
    g_context->UpdateSubresource(constants, 0, nullptr, c, 0, 0);
    g_context->PSSetShader(ps, nullptr, 0);
    g_context->PSSetShaderResources(0, 1, &src);
    g_context->Draw(3, 0);
}

// Läuft mitten im Zeichnen: kopiert das bisherige Bild und zeichnet es weich.
static void Callback(const ImDrawList*, const ImDrawCmd*) {
    if (!ready || !scene.tex) return;
    ID3D11Texture2D* back = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (!back) return;
    g_context->CopyResource(scene.tex, back);
    back->Release();

    D3D11_VIEWPORT vp = {0, 0, (float)quarterW, (float)quarterH, 0, 1};
    const D3D11_RECT full = {0, 0, (LONG)fullW, (LONG)fullH};
    const float blend[4] = {0, 0, 0, 0};
    g_context->RSSetViewports(1, &vp);
    g_context->RSSetScissorRects(1, &full);
    g_context->RSSetState(raster);
    g_context->OMSetBlendState(nullptr, blend, 0xffffffff);
    g_context->IASetInputLayout(nullptr);
    g_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    g_context->VSSetShader(vs, nullptr, 0);
    g_context->PSSetSamplers(0, 1, &sampler);
    g_context->PSSetConstantBuffers(0, 1, &constants);

    Pass(psDown, scene.srv, a, 1.0f / fullW, 1.0f / fullH);
    const float spread[3] = {1.0f, 2.0f, 3.0f};
    for (float s : spread) {
        const float k = s * (ui::Scale > 0 ? ui::Scale : 1.0f);
        Pass(psBlur, a.srv, b, k / quarterW, 0);
        Pass(psBlur, b.srv, a, 0, k / quarterH);
    }
    ID3D11ShaderResourceView* none = nullptr;
    g_context->PSSetShaderResources(0, 1, &none);
    g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
}

// Lichtschein: weicher Fleck, oben mittig am hellsten. Zufälliges Runden verhindert Streifen im Verlauf.
static void MakeGlow(float scale) {
    const int w = (int)(1500 * scale), h = (int)(780 * scale);
    std::vector<unsigned char> px((size_t)w * h * 4);
    unsigned seed = 0x9E3779B9u;
    for (int y = 0; y < h; y++) {
        const float ny = (float)y / h;
        for (int x = 0; x < w; x++) {
            const float nx = ((float)x / w) * 2 - 1;
            float v = expf(-(nx * nx * 6.0f + ny * ny * 9.0f));
            float ex = 1 - fabsf(nx), ey = 1 - ny;
            ex = ex > 0.3f ? 1 : ex / 0.3f;
            ey = ey > 0.3f ? 1 : ey / 0.3f;
            v *= ex * ex * (3 - 2 * ex) * ey * ey * (3 - 2 * ey);
            seed ^= seed << 13, seed ^= seed >> 17, seed ^= seed << 5;
            const float alpha = v * 0.072f * 255.0f + (seed & 0xFFFF) / 65536.0f;
            unsigned char* p = &px[((size_t)y * w + x) * 4];
            p[0] = 226, p[1] = 233, p[2] = 255;
            p[3] = (unsigned char)(alpha > 255 ? 255 : alpha);
        }
    }
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sub = {};
    sub.pSysMem = px.data();
    sub.SysMemPitch = w * 4;
    ID3D11Texture2D* tex = nullptr;
    if (FAILED(g_device->CreateTexture2D(&desc, &sub, &tex))) return;
    ID3D11ShaderResourceView* srv = nullptr;
    g_device->CreateShaderResourceView(tex, nullptr, &srv);
    tex->Release();
    host::FreeTexture(glow);
    glow.srv = srv;
    glow.w = w;
    glow.h = h;
}

static void Shutdown() {
    scene.Release();
    a.Release();
    b.Release();
    host::FreeTexture(glow);
    if (vs) vs->Release();
    if (psDown) psDown->Release();
    if (psBlur) psBlur->Release();
    if (sampler) sampler->Release();
    if (raster) raster->Release();
    if (constants) constants->Release();
}

} // namespace glass

namespace host {

void* CaptureBlur(ImDrawList* dl) {
    if (!glass::ready || !glass::a.srv) return nullptr;
    dl->AddCallback(glass::Callback, nullptr);
    dl->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState, nullptr);
    return glass::a.srv;
}

bool CanBlur() { return glass::ready && glass::a.srv; }

const Texture& Glow() { return glass::glow; }

} // namespace host

// ---------------------------------------------------------------- DirectX

static void CreateRenderTarget() {
    ID3D11Texture2D* back = nullptr;
    g_swapChain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (back) {
        g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
        back->Release();
    }
}

static void CleanupRenderTarget() {
    if (g_rtv) {
        g_rtv->Release();
        g_rtv = nullptr;
    }
}

static bool CreateDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &level, &g_context);
    if (hr == DXGI_ERROR_UNSUPPORTED) // ohne Grafiktreiber: Software-Renderer
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &sd, &g_swapChain, &g_device, &level, &g_context);
    if (FAILED(hr)) return false;
    CreateRenderTarget();
    return true;
}

static void CleanupDevice() {
    CleanupRenderTarget();
    if (g_swapChain) g_swapChain->Release();
    if (g_context) g_context->Release();
    if (g_device) g_device->Release();
}

// ---------------------------------------------------------------- Fenster

static void ApplyWindowChrome(HWND hwnd) {
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    COLORREF caption = RGB(0, 0, 0), border = RGB(44, 44, 44);
    DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
}

// Rahmenbreite der unsichtbaren Größenänderungs-Ränder
static int FrameThickness(HWND hwnd) {
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

static LRESULT WINAPI WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) return true;
    switch (msg) {
    case WM_NCCALCSIZE:
        // Die App zeichnet ihre Titelleiste selbst: Der Client-Bereich reicht bis zur Oberkante,
        // links, rechts und unten bleiben die normalen (unsichtbaren) Ränder zum Ziehen.
        if (wParam) {
            RECT& r = ((NCCALCSIZE_PARAMS*)lParam)->rgrc[0];
            const int f = FrameThickness(hwnd);
            r.left += f;
            r.right -= f;
            r.bottom -= f;
            if (WindowMaximized(hwnd)) r.top += f;
            return 0;
        }
        break;
    case WM_NCHITTEST: {
        const LRESULT hit = DefWindowProcW(hwnd, msg, wParam, lParam);
        if (hit != HTCLIENT) return hit;
        POINT pt = {(short)LOWORD(lParam), (short)HIWORD(lParam)};
        ScreenToClient(hwnd, &pt);
        RECT rc;
        GetClientRect(hwnd, &rc);
        const float s = ui::Scale > 0 ? ui::Scale : 1.0f;
        const int edge = (int)(6 * s);
        if (!WindowMaximized(hwnd) && pt.y < edge) {
            if (pt.x < edge * 3) return HTTOPLEFT;
            if (pt.x >= rc.right - edge * 3) return HTTOPRIGHT;
            return HTTOP;
        }
        if (pt.y < (int)g_captionHeight) {
            for (const auto& h : g_captionHoles)
                if (pt.x >= h.x0 && pt.x < h.x1 && pt.y >= h.y0 && pt.y < h.y1) return HTCLIENT;
            return HTCAPTION;
        }
        return HTCLIENT;
    }
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) return 0;
        g_isMaximized = wParam == SIZE_MAXIMIZED;
        if (wParam == SIZE_RESTORED) {
            RECT wr;
            if (GetWindowRect(hwnd, &wr)) g_normalW = wr.right - wr.left, g_normalH = wr.bottom - wr.top;
        }
        g_resizeW = (UINT)LOWORD(lParam);
        g_resizeH = (UINT)HIWORD(lParam);
        return 0;
    case WM_GETMINMAXINFO: {
        ((MINMAXINFO*)lParam)->ptMinTrackSize = host::MinSize(g_dpiScale * g_zoom);
        return 0;
    }
    case WM_DPICHANGED: {
        g_dpiScale = HIWORD(wParam) / 96.0f;
        g_pendingScale = g_dpiScale * g_zoom;
        const RECT* r = (const RECT*)lParam;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wParam;
        std::vector<std::wstring> files;
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; i++) {
            wchar_t path[MAX_PATH * 4];
            if (DragQueryFileW(drop, i, path, (UINT)(sizeof(path) / sizeof(path[0])))) files.emplace_back(path);
        }
        DragFinish(drop);
        app::OnDropFiles(files);
        SetForegroundWindow(hwnd);
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0; // kein ALT-Menü
        break;
    case WM_CLOSE:
        if (!app::ConfirmClose(hwnd)) return 0;
        break;
    case WM_COPYDATA: { // ein zweiter Start reicht seine Dateien herüber (eine je Zeile)
        const COPYDATASTRUCT* cd = (const COPYDATASTRUCT*)lParam;
        if (!cd || cd->dwData != kHandover) break;
        std::vector<std::wstring> files;
        std::wistringstream in(std::wstring((const wchar_t*)cd->lpData, cd->cbData / sizeof(wchar_t)));
        for (std::wstring line; std::getline(in, line);)
            if (!line.empty()) files.push_back(line);
        if (!files.empty()) app::OnDropFiles(files);
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
        return TRUE;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Zwischenablage: nach außen geht echter Text, nach innen kommt die Emoji-Schreibweise der Eingabefelder.
static const char* (*g_clipGet)(ImGuiContext*) = nullptr;
static void (*g_clipSet)(ImGuiContext*, const char*) = nullptr;

static const char* ClipboardGet(ImGuiContext* ctx) {
    static std::string text;
    const char* raw = g_clipGet ? g_clipGet(ctx) : nullptr;
    if (!raw) return nullptr;
    text = emoji::ToInternal(raw);
    return text.c_str();
}

static void ClipboardSet(ImGuiContext* ctx, const char* text) {
    if (g_clipSet) g_clipSet(ctx, emoji::ToExternal(text ? text : "").c_str());
}

static void LoadFonts(float scale) {
    ImGuiIO& io = ImGui::GetIO();
    const std::string dir = host::Utf8(host::ExeDir()) + "\\assets\\fonts\\";
    // tracking: zusätzlicher Zeichenabstand in Pixeln (für Überschriften negativ, für Versalien positiv)
    auto load = [&](const char* file, const char* fallback, float tracking = 0) -> ImFont* {
        ImFontConfig cfg;
        cfg.Flags |= ImFontFlags_NoLoadError;
        cfg.GlyphExtraAdvanceX = tracking * scale;
        ImFont* f = io.Fonts->AddFontFromFileTTF((dir + file).c_str(), 14.0f, &cfg);
        if (!f && fallback) f = io.Fonts->AddFontFromFileTTF(fallback, 14.0f, &cfg);
        return f ? f : io.Fonts->AddFontDefault();
    };
    ui::F.regular = load("Geist-Regular.ttf", "C:\\Windows\\Fonts\\segoeui.ttf");
    ui::F.medium = load("Geist-Medium.ttf", "C:\\Windows\\Fonts\\seguisb.ttf");
    ui::F.semi = load("Geist-SemiBold.ttf", "C:\\Windows\\Fonts\\seguisb.ttf");
    ui::F.display = load("Geist-SemiBold.ttf", "C:\\Windows\\Fonts\\seguisb.ttf", -0.7f);
    ui::F.mono = load("GeistMono-Regular.ttf", "C:\\Windows\\Fonts\\consola.ttf");
    ui::F.label = load("GeistMono-Medium.ttf", "C:\\Windows\\Fonts\\consola.ttf", 0.35f);
    io.FontDefault = ui::F.regular;

    // Emoji-Bilder an alle Textschriften anhängen. Mitgeliefert ist emoji.pak (Noto); wer sich selbst eine
    // apple.pak baut (app\tools\build-emoji.mjs), bekommt stattdessen die Apple-Bilder.
    const std::wstring emojiDir = host::ExeDir() + L"\\assets\\emoji\\";
    if (emoji::Load(emojiDir + L"apple.pak") || emoji::Load(emojiDir + L"emoji.pak"))
        for (ImFont* f : {ui::F.regular, ui::F.medium, ui::F.semi, ui::F.display, ui::F.mono, ui::F.label}) emoji::AddToFont(f);
}

// Läuft ReelPost schon, bekommt das offene Fenster die Dateien und dieser Start endet. Zwei Instanzen würden sich
// sonst gegenseitig den Arbeitsordner für Thumbnails leeren.
static bool HandOver(const std::vector<std::wstring>& files, const wchar_t* className) {
    static HANDLE mutex = nullptr; // bleibt bis zum Ende des Programms offen
    for (int i = 0; i < 50; i++) {
        mutex = CreateMutexW(nullptr, TRUE, L"Local\\ReelPost.Fenster");
        if (!mutex || GetLastError() != ERROR_ALREADY_EXISTS) return false;
        CloseHandle(mutex);
        if (HWND other = FindWindowW(className, nullptr)) {
            std::wstring text;
            for (const auto& f : files) {
                wchar_t full[MAX_PATH * 4];
                const DWORD n = GetFullPathNameW(f.c_str(), (DWORD)(sizeof(full) / sizeof(full[0])), full, nullptr);
                text += (n > 0 && n < sizeof(full) / sizeof(full[0]) ? std::wstring(full, n) : f) + L"\n";
            }
            COPYDATASTRUCT cd = {kHandover, (DWORD)(text.size() * sizeof(wchar_t)), text.data()};
            DWORD pid = 0;
            GetWindowThreadProcessId(other, &pid);
            AllowSetForegroundWindow(pid);
            DWORD_PTR done = 0;
            if (SendMessageTimeoutW(other, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 5000, &done) && done) return true;
        }
        Sleep(100); // startet oder beendet sich gerade
    }
    MessageBoxW(nullptr, L"ReelPost läuft schon, antwortet aber nicht.", L"ReelPost", MB_ICONWARNING);
    return true;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    ImGui_ImplWin32_EnableDpiAwareness();

    std::vector<std::wstring> args;
    bool selfTest = false; // Entwicklerschalter (--…): darf neben der normalen App laufen
    for (int i = 1; i < __argc; i++) {
        args.emplace_back(__wargv[i]);
        if (args.back().rfind(L"--", 0) == 0) selfTest = true;
    }
    const wchar_t* className = selfTest ? L"ReelPostTest" : L"ReelPostWindow";
    if (!selfTest && HandOver(args, className)) return 0;

    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(RGB(0, 0, 0));
    wc.lpszClassName = className;
    RegisterClassExW(&wc);

    // Startgröße an den Monitor anpassen
    POINT origin = {0, 0};
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY));
    const int w = (int)(kDefaultW * scale), h = (int)(kDefaultH * scale);
    const int sx = GetSystemMetrics(SM_CXSCREEN), sy = GetSystemMetrics(SM_CYSCREEN);
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"ReelPost", WS_OVERLAPPEDWINDOW, (std::max)(0, (sx - w) / 2), (std::max)(0, (sy - h) / 2 - 20), w, h, nullptr, nullptr, instance, nullptr);
    ApplyWindowChrome(g_hwnd);
    SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER); // WM_NCCALCSIZE auslösen

    if (!CreateDevice(g_hwnd)) {
        MessageBoxW(g_hwnd, L"DirectX 11 konnte nicht gestartet werden.", L"ReelPost", MB_ICONERROR);
        return 1;
    }
    DragAcceptFiles(g_hwnd, TRUE);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr; // keine imgui.ini
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigInputTextCursorBlink = true;
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);
    g_dpiScale = ImGui_ImplWin32_GetDpiScaleForHwnd(g_hwnd);
    LoadFonts(g_dpiScale * g_zoom);
    {
        ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
        g_clipGet = pio.Platform_GetClipboardTextFn;
        g_clipSet = pio.Platform_SetClipboardTextFn;
        pio.Platform_GetClipboardTextFn = ClipboardGet;
        pio.Platform_SetClipboardTextFn = ClipboardSet;
    }
    ui::ApplyTheme(g_dpiScale * g_zoom);
    glass::Init();
    g_pendingScale = g_dpiScale * g_zoom; // erzeugt auch den Lichtschein

    app::Init(args);

    ShowWindow(g_hwnd, g_startMaximized ? SW_SHOWMAXIMIZED : SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);

    // Gezeichnet wird nur bei Bedarf: nach Eingaben ein paar Bilder, sonst schläft die App.
    int framesLeft = 3;
    bool done = false;
    while (!done) {
        if (framesLeft <= 0 && !app::Animating()) MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);

        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            framesLeft = 3;
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        if (g_occluded && g_swapChain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
            Sleep(50);
            continue;
        }
        g_occluded = false;

        if (g_pendingScale > 0) {
            ui::ApplyTheme(g_pendingScale);
            glass::MakeGlow(g_pendingScale);
            g_pendingScale = 0;
        }
        if (g_resizeW != 0 && g_resizeH != 0) {
            CleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeW = g_resizeH = 0;
            CreateRenderTarget();
        }
        glass::Ensure();

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        app::Frame();
        ImGui::Render();

        const float clear[4] = {0, 0, 0, 1.0f};
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_context->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        const HRESULT shown = g_swapChain->Present(1, 0);
        host::ReleaseRetired();
        g_occluded = shown == DXGI_STATUS_OCCLUDED;
        if (shown == DXGI_ERROR_DEVICE_REMOVED || shown == DXGI_ERROR_DEVICE_RESET) {
            // z. B. Treiber-Update: Alle Bilder im Grafikspeicher sind weg. Ein laufender Upload arbeitet weiter, solange die Meldung steht.
            MessageBoxW(g_hwnd, L"Der Grafiktreiber wurde neu gestartet. Bitte ReelPost neu öffnen.\n\nLäuft gerade ein Upload, warte mit OK, bis Chrome sich geschlossen hat.", L"ReelPost", MB_ICONWARNING);
            break;
        }

        // Solange Text bearbeitet wird, weiterzeichnen (Cursor blinkt)
        if (ImGui::GetIO().WantTextInput) framesLeft = 3;
        framesLeft--;
    }

    app::Shutdown();
    host::ReleaseRetired();
    glass::Shutdown();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDevice();
    DestroyWindow(g_hwnd);
    UnregisterClassW(wc.lpszClassName, instance);
    return 0;
}

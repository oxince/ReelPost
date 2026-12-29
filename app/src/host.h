// Schnittstelle zwischen Fenster/Grafik (main.cpp) und der eigentlichen App (app.cpp).
#pragma once
#include <string>
#include <vector>

struct ImDrawList;
struct HWND__;

struct Texture {
    void* srv = nullptr; // ID3D11ShaderResourceView*
    int w = 0, h = 0;
};

namespace host {
std::wstring Wide(const std::string& utf8);
std::string Utf8(const std::wstring& wide);
std::wstring ExeDir();  // Ordner der ReelPost.exe
std::wstring DataDir(); // %LOCALAPPDATA%\ReelPost (oder REELPOST_HOME, wie in der Engine)

bool LoadTexture(const std::wstring& path, Texture& out);
void FreeTexture(Texture& t);
// Legt eine Textur für laufend wechselnde Bilder an bzw. füllt sie neu (RGBA, w*h*4 Bytes) – für den Videoplayer.
bool UpdateTexture(Texture& t, const unsigned char* rgba, int w, int h);

std::wstring OpenFileDialog(const wchar_t* title, const wchar_t* filter);
void OpenExternal(const std::wstring& target); // Datei, Ordner oder URL mit dem Standardprogramm öffnen
void RequestRedraw();                          // darf aus jedem Thread aufgerufen werden

// Glas: Hält fest, was bis zu dieser Stelle der Zeichenliste gezeichnet wurde, und liefert es
// weichgezeichnet als Textur in Fenstergröße (UV 0..1 = ganzes Fenster).
void* CaptureBlur(ImDrawList* dl);
bool CanBlur();
// Weiches Licht von oben; Textur wird 1:1 gezeichnet, damit das Dithering erhalten bleibt.
const Texture& Glow();

// Eigene Titelleiste: Höhe und die Bereiche darin, die Klicks selbst verarbeiten (Client-Pixel).
struct Rect {
    float x0, y0, x1, y1;
};
void SetCaption(float height, const std::vector<Rect>& interactive);
enum class WindowCmd { Minimize, ToggleMaximize, Close };
void Window(WindowCmd cmd);
bool IsMaximized();

// Größe der Oberfläche (1.0 = 100 %). fitWindow passt zusätzlich die Fenstergröße an.
constexpr float ZoomMin = 0.9f, ZoomMax = 1.5f, ZoomDefault = 1.25f;
void SetZoom(float zoom, bool fitWindow);
float FitZoom(float zoom); // verkleinert, bis die Mindestgröße des Fensters auf den Bildschirm passt
// Fenstergröße (Pixel, nicht maximierter Zustand) lesen bzw. beim Start wiederherstellen.
bool WindowSize(int& w, int& h, bool& maximized);
void RestoreWindow(int w, int h, bool maximized);
} // namespace host

namespace app {
void Init(const std::vector<std::wstring>& args);
void Frame();
void Shutdown();
void OnDropFiles(const std::vector<std::wstring>& files);
bool ConfirmClose(HWND__* hwnd); // fragt nach, wenn gerade ein Upload läuft; true = schließen
bool Animating(); // true, solange etwas läuft, das laufend neu gezeichnet werden muss
} // namespace app

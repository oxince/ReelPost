// Videoplayer für die Vorschau: ffmpeg dekodiert Bild und Ton (damit läuft jedes Format, das ReelPost annimmt),
// die App zeigt die Bilder als Textur und gibt den Ton über Windows aus. Alle Funktionen gehören in den UI-Thread.
#pragma once
#include "host.h"
#include <string>

namespace player {
// Öffnet ein Video und zeigt das Bild an der Stelle `at`. w/h: Größe, in der dekodiert wird (gerade Zahlen).
void Open(const std::wstring& video, double duration, int w, int h, double fps, double at = 0);
void Close();
void Suspend(); // hält an und beendet ffmpeg; Bild und Stelle bleiben, Play/Seek machen dort weiter
bool IsOpen();
const std::wstring& Video();

void Play();
void Pause();
void Seek(double t); // springt genau an die Stelle; läuft danach weiter, wenn gerade abgespielt wurde
bool Playing();
bool Waiting(); // nach einem Sprung ist das Bild noch nicht da
bool Ended();   // am Ende stehen geblieben
double Time();

void SetVolume(float v); // 0..1
void SetMuted(bool muted);

// Einmal je Bild der Oberfläche aufrufen: übernimmt das fällige Videobild. Liefert true, wenn sich etwas bewegt.
bool Update();
const Texture& Frame();
std::string DebugInfo(); // Zustand in einer Zeile (für Selbsttests)
} // namespace player

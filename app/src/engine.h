// Startet die Upload-Engine (Node-Skript) als unsichtbaren Kindprozess und liest deren JSON-Ereignisse.
#pragma once
#include <map>
#include <string>
#include <vector>

struct PlatformRun {
    std::string state; // waiting | running | ok | dry | fail | unconfirmed | login
    std::string step;  // letzter Arbeitsschritt
    std::string url, error, note;
    bool loggedIn = false; // nur bei "check"
};

struct RunState {
    std::string command; // post | check | login
    bool running = false;
    bool finished = false;
    bool ok = false;
    bool dryRun = false;
    std::vector<std::string> order; // Plattformen in Laufreihenfolge
    std::map<std::string, PlatformRun> platforms;
    std::vector<std::string> log;
    std::vector<std::string> warnings;
    std::string fatal;
};

namespace engine {
void Init();
void Shutdown();
// args: alles nach "cli.js", z. B. L"check". Liefert false und eine Meldung, wenn der Start scheitert.
bool Start(const std::string& command, const std::wstring& args, std::string* error);
void Cancel();
bool Running();
RunState Snapshot();
void Clear();

// Führt ein Programm unsichtbar aus und liefert dessen Ausgabe (für ffmpeg/ffprobe und kurze Engine-Abfragen).
// Alles, was das Programm startet (z. B. ein unsichtbares Chrome), endet mit ihm, beim Zeitablauf und beim Schließen
// der App. keepChildren: Kindprozesse leben weiter (die Codex-Anmeldung öffnet den Browser des Nutzers).
std::string RunCapture(const std::wstring& commandLine, unsigned long timeoutMs = 20000, bool keepChildren = false);

// Name eines Hilfsprogramms (node, ffmpeg, ffprobe) für die Befehlszeile: der volle Pfad aus PATH in Anführungszeichen.
// Gesucht wird nur in PATH – nicht im Ordner der App oder im aktuellen Verzeichnis, wie Windows es sonst tut.
std::wstring Tool(const wchar_t* name);
bool HasTool(const wchar_t* name);
} // namespace engine

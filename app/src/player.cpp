#include "player.h"
#include "engine.h"

#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

const int kRate = 48000;         // Ton: 48 kHz, Stereo, 16 Bit
const int kChunk = kRate / 20 * 4; // 50 ms in Bytes
const int kBuffers = 6;
const size_t kQueue = 4;         // so viele Videobilder liegen höchstens bereit

double Now() {
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)freq.QuadPart;
}

// Startet ffmpeg unsichtbar; die Ausgabe kommt über die Pipe.
bool Spawn(const std::wstring& args, HANDLE& process, HANDLE& pipe) {
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 1 << 20)) return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si = {sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = writePipe;
    si.hStdError = nul;
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = engine::Tool(L"ffmpeg") + L" -v error -nostdin " + args;
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(writePipe);
    CloseHandle(nul);
    if (!ok) {
        CloseHandle(readPipe);
        return false;
    }
    CloseHandle(pi.hThread);
    process = pi.hProcess;
    pipe = readPipe;
    return true;
}

// Liest genau `size` Bytes. Bricht ab, wenn `stop` gesetzt wird oder ffmpeg zu Ende ist (dann false).
bool ReadExact(HANDLE pipe, HANDLE process, const std::atomic<bool>& stop, unsigned char* out, size_t size, size_t* got = nullptr) {
    size_t have = 0;
    while (have < size && !stop.load()) {
        DWORD available = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) break;
        if (available == 0) {
            if (WaitForSingleObject(process, 2) == WAIT_OBJECT_0 && (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) || available == 0)) break;
            continue;
        }
        DWORD read = 0;
        if (!ReadFile(pipe, out + have, (DWORD)std::min<size_t>(available, size - have), &read, nullptr) || read == 0) break;
        have += read;
    }
    if (got) *got = have;
    return have == size;
}

std::wstring Num(double v) {
    wchar_t b[32];
    swprintf_s(b, L"%.3f", v);
    return b;
}

struct VideoFrame {
    double pts = 0;
    std::vector<unsigned char> px;
};

// Bild: ein ffmpeg-Lauf ab einer Stelle. Liest voraus, bis die Warteschlange voll ist – so wartet ffmpeg in der Pause von selbst.
struct VideoRun {
    std::atomic<bool> stop{false}, first{false}, eof{false};
    HANDLE process = nullptr, pipe = nullptr;
    std::thread thread;
    std::mutex mu;
    std::condition_variable cv;
    std::deque<VideoFrame> frames;
    std::vector<std::vector<unsigned char>> spare; // gebrauchte Puffer zum Wiederverwenden

    ~VideoRun() {
        {
            std::lock_guard<std::mutex> lock(mu);
            stop = true;
        }
        cv.notify_all();
        if (process) TerminateProcess(process, 0);
        if (thread.joinable()) thread.join();
        if (process) CloseHandle(process);
        if (pipe) CloseHandle(pipe);
    }
};

void VideoThread(VideoRun* run, double start, int w, int h, double fps) {
    const size_t bytes = (size_t)w * h * 4;
    for (long long n = 0; !run->stop.load(); n++) {
        VideoFrame f;
        {
            std::lock_guard<std::mutex> lock(run->mu);
            if (!run->spare.empty()) {
                f.px = std::move(run->spare.back());
                run->spare.pop_back();
            }
        }
        f.px.resize(bytes);
        if (!ReadExact(run->pipe, run->process, run->stop, f.px.data(), bytes)) break;
        f.pts = start + (double)n / fps;
        std::unique_lock<std::mutex> lock(run->mu);
        run->cv.wait(lock, [&] { return run->frames.size() < kQueue || run->stop.load(); });
        if (run->stop.load()) break;
        run->frames.push_back(std::move(f));
        run->first = true;
        lock.unlock();
        host::RequestRedraw();
    }
    run->eof = true;
    host::RequestRedraw();
}

// Ton: ein ffmpeg-Lauf vom Abspielen bis zur nächsten Pause oder zum nächsten Sprung.
struct AudioRun {
    std::atomic<bool> stop{false}, started{false}, done{false};
    std::atomic<float> gain{1.0f};
    std::shared_ptr<VideoRun> video; // der Ton setzt erst ein, wenn das erste Bild da ist
    double from = 0;
    HANDLE process = nullptr, pipe = nullptr;
    HWAVEOUT out = nullptr;
    std::thread thread;

    ~AudioRun() {
        stop = true;
        if (process) TerminateProcess(process, 0);
        if (thread.joinable()) thread.join();
        if (process) CloseHandle(process);
        if (pipe) CloseHandle(pipe);
    }
};

void AudioThread(AudioRun* run) {
    WAVEFORMATEX fmt = {};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = 2;
    fmt.nSamplesPerSec = kRate;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = 4;
    fmt.nAvgBytesPerSec = kRate * 4;
    HWAVEOUT out = nullptr;
    std::vector<std::vector<unsigned char>> data(kBuffers, std::vector<unsigned char>(kChunk));
    WAVEHDR headers[kBuffers] = {};
    bool opened = waveOutOpen(&out, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR;
    if (opened) waveOutPause(out);
    int written = 0;
    bool running = false;
    const double began = Now();
    auto start = [&] {
        if (running || !opened) return;
        // erst loslegen, wenn das erste Bild da ist (höchstens 2,5 s warten)
        while (!run->stop.load() && run->video && !run->video->first.load() && !run->video->eof.load() && Now() - began < 2.5) Sleep(3);
        if (run->stop.load()) return;
        run->out = out;
        waveOutRestart(out);
        running = true;
        run->started = true;
        host::RequestRedraw();
    };
    while (opened && !run->stop.load()) {
        // freien Puffer suchen; höchstens vier dürfen gleichzeitig anstehen, sonst reagiert die Lautstärke träge
        int slot = -1, queued = 0;
        for (int i = 0; i < kBuffers; i++) {
            const bool busy = (headers[i].dwFlags & WHDR_PREPARED) && !(headers[i].dwFlags & WHDR_DONE);
            if (busy)
                queued++;
            else if (slot < 0)
                slot = i;
        }
        if (slot < 0 || queued >= 4) {
            if (!running) start();
            Sleep(4);
            continue;
        }
        size_t got = 0;
        ReadExact(run->pipe, run->process, run->stop, data[slot].data(), kChunk, &got);
        got -= got % 4;
        if (got == 0) break; // Tonspur zu Ende (oder keine vorhanden)
        const float gain = run->gain.load();
        if (gain < 0.999f) {
            short* s = (short*)data[slot].data();
            for (size_t i = 0; i < got / 2; i++) s[i] = (short)((float)s[i] * gain);
        }
        if (headers[slot].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(out, &headers[slot], sizeof(WAVEHDR));
        headers[slot] = {};
        headers[slot].lpData = (LPSTR)data[slot].data();
        headers[slot].dwBufferLength = (DWORD)got;
        waveOutPrepareHeader(out, &headers[slot], sizeof(WAVEHDR));
        waveOutWrite(out, &headers[slot], sizeof(WAVEHDR));
        if (++written >= 2 && !running) start();
    }
    if (opened && written > 0 && !run->stop.load()) {
        start();
        // ausklingen lassen
        for (bool busy = true; busy && !run->stop.load();) {
            busy = false;
            for (auto& hd : headers) busy |= (hd.dwFlags & WHDR_PREPARED) && !(hd.dwFlags & WHDR_DONE);
            if (busy) Sleep(5);
        }
    }
    run->done = true; // ab hier läuft die Uhr ohne den Ton weiter
    host::RequestRedraw();
    while (!run->stop.load()) Sleep(10); // das Gerät bleibt offen, solange die Uhr noch daraus lesen könnte
    if (opened) {
        run->out = nullptr;
        waveOutReset(out);
        for (auto& hd : headers)
            if (hd.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(out, &hd, sizeof(WAVEHDR));
        waveOutClose(out);
    }
}

struct State {
    std::wstring video;
    double dur = 0, fps = 30;
    int w = 0, h = 0;
    double pos = 0;       // Stelle, solange nicht abgespielt wird; sonst der letzte Stand der Uhr
    double wall = 0;      // Zeitpunkt der letzten Uhr-Abfrage
    bool playing = false, ended = false;
    bool shown = false;   // das erste Bild seit dem letzten Sprung wird angezeigt
    float volume = 1.0f;
    bool muted = false;
    double lastSpawn = 0;
    double pending = -1;  // Sprungziel, das auf das laufende ffmpeg wartet
    std::shared_ptr<VideoRun> v;
    std::unique_ptr<AudioRun> a;
    Texture tex;
} g;

float Gain() { return g.muted ? 0.0f : g.volume * g.volume; } // quadratisch: fühlt sich gleichmäßiger an

void StartAudio() {
    g.a.reset();
    if (!g.v) return;
    auto a = std::make_unique<AudioRun>();
    a->from = g.pos;
    a->video = g.v;
    a->gain = Gain();
    if (!Spawn(L"-ss " + Num(g.pos) + L" -i \"" + g.video + L"\" -vn -sn -ac 2 -ar " + std::to_wstring(kRate) + L" -f s16le -", a->process, a->pipe)) return;
    a->thread = std::thread(AudioThread, a.get());
    g.a = std::move(a);
}

void StartVideo(double at) {
    g.a.reset();
    g.v.reset();
    g.pos = at;
    g.shown = false;
    g.ended = false;
    g.pending = -1;
    g.lastSpawn = Now();
    auto v = std::make_shared<VideoRun>();
    wchar_t vf[160];
    swprintf_s(vf, L"fps=%.3f,scale=%d:%d:flags=bilinear", g.fps, g.w, g.h);
    if (!Spawn(L"-ss " + Num(at) + L" -i \"" + g.video + L"\" -an -sn -vf " + vf + L" -pix_fmt rgba -f rawvideo -", v->process, v->pipe)) return;
    v->thread = std::thread(VideoThread, v.get(), at, g.w, g.h, g.fps);
    g.v = std::move(v);
    if (g.playing) StartAudio();
    g.wall = Now();
}

// Die Uhr: läuft mit dem Ton, solange es welchen gibt, sonst mit der Systemzeit.
double Clock() {
    const double now = Now();
    if (!g.playing || !g.v) return g.pos;
    if (!g.v->first.load()) { // Bild noch nicht da: warten
        g.wall = now;
        return g.pos;
    }
    if (g.a && !g.a->done.load()) {
        if (g.a->started.load() && g.a->out) {
            MMTIME mm = {};
            mm.wType = TIME_SAMPLES;
            if (waveOutGetPosition(g.a->out, &mm, sizeof(mm)) == MMSYSERR_NOERROR) {
                const double samples = mm.wType == TIME_SAMPLES ? (double)mm.u.sample : mm.wType == TIME_BYTES ? (double)mm.u.cb / 4.0 : -1;
                if (samples >= 0) g.pos = std::max(g.pos, g.a->from + samples / kRate);
            }
        }
        g.wall = now; // (noch nicht gestartet: die Uhr steht, bis der Ton einsetzt)
        return g.pos;
    }
    g.pos += now - g.wall;
    g.wall = now;
    return g.pos;
}

} // namespace

namespace player {

void Open(const std::wstring& video, double duration, int w, int h, double fps, double at) {
    Close();
    if (video.empty() || w <= 0 || h <= 0) return;
    g.video = video;
    g.dur = std::max(0.0, duration);
    g.w = w & ~1;
    g.h = h & ~1;
    g.fps = fps > 1 && fps < 240 ? std::min(fps, 60.0) : 30.0;
    g.playing = false;
    StartVideo(std::clamp(at, 0.0, std::max(0.0, g.dur - 0.05)));
}

void Close() {
    g.a.reset();
    g.v.reset();
    g.video.clear();
    g.playing = g.ended = g.shown = false;
    g.pos = 0;
    g.pending = -1;
    host::FreeTexture(g.tex);
}

void Suspend() {
    if (!IsOpen()) return;
    g.pos = Clock();
    g.playing = false;
    g.pending = -1;
    g.a.reset();
    g.v.reset();
}

bool IsOpen() { return !g.video.empty(); }
const std::wstring& Video() { return g.video; }

void Play() {
    if (!IsOpen() || g.playing) return;
    g.playing = true;
    if (g.ended || (g.dur > 0 && g.pos >= g.dur - 0.08)) {
        StartVideo(0); // am Ende: von vorn
        return;
    }
    if (!g.v) { // ffmpeg war zwischendurch beendet (Suspend): an der alten Stelle weiter
        StartVideo(g.pos);
        return;
    }
    g.wall = Now();
    StartAudio();
}

void Pause() {
    if (!g.playing) return;
    g.pos = Clock();
    g.playing = false;
    g.a.reset();
}

void Seek(double t) {
    if (!IsOpen()) return;
    t = std::clamp(t, 0.0, std::max(0.0, g.dur - 0.05));
    // Beim Ziehen kommen viele Sprünge: erst das laufende ffmpeg sein Bild liefern lassen, dann den neuesten ausführen
    if (g.v && !g.v->first.load() && !g.v->eof.load() && Now() - g.lastSpawn < 0.6) {
        g.pending = t;
        g.pos = t;
        return;
    }
    StartVideo(t);
}

bool Playing() { return g.playing; }
bool Waiting() { return IsOpen() && (g.pending >= 0 || (g.v && !g.v->first.load() && !g.v->eof.load())); }
bool Ended() { return g.ended; }
double Time() { return std::clamp(g.pending >= 0 ? g.pending : g.pos, 0.0, g.dur > 0 ? g.dur : 1e9); }

void SetVolume(float v) {
    g.volume = std::clamp(v, 0.0f, 1.0f);
    if (g.a) g.a->gain = Gain();
}

void SetMuted(bool muted) {
    g.muted = muted;
    if (g.a) g.a->gain = Gain();
}

bool Update() {
    if (!IsOpen()) return false;
    if (g.pending >= 0 && (!g.v || g.v->first.load() || g.v->eof.load() || Now() - g.lastSpawn >= 0.6)) StartVideo(g.pending);
    if (!g.v) return false;
    const double t = Clock();
    VideoFrame cur;
    bool have = false, empty = false;
    {
        std::lock_guard<std::mutex> lock(g.v->mu);
        auto take = [&] {
            if (have) g.v->spare.push_back(std::move(cur.px)); // übersprungenes Bild: Puffer zurückgeben
            cur = std::move(g.v->frames.front());
            g.v->frames.pop_front();
            have = true;
        };
        if (!g.shown && !g.v->frames.empty()) take(); // nach einem Sprung das erste Bild sofort zeigen
        if (g.playing)
            while (!g.v->frames.empty() && g.v->frames.front().pts <= t + 0.5 / g.fps) take();
        empty = g.v->frames.empty();
    }
    if (have) {
        g.v->cv.notify_all();
        host::UpdateTexture(g.tex, cur.px.data(), g.w, g.h);
        g.shown = true;
        std::lock_guard<std::mutex> lock(g.v->mu);
        if (g.v->spare.size() < kQueue) g.v->spare.push_back(std::move(cur.px));
    }
    // Ende: alle Bilder gezeigt (und die Uhr ist am Schluss angekommen)
    if (g.playing && g.v->eof.load() && empty && (g.dur <= 0 || t >= g.dur - 0.25 || !g.a || g.a->done.load())) {
        g.playing = false;
        g.ended = true;
        g.pos = g.dur > 0 ? g.dur : t;
        g.a.reset();
    }
    return g.playing || Waiting();
}

const Texture& Frame() { return g.tex; }

std::string DebugInfo() {
    char b[256];
    long samples = -1;
    if (g.a && g.a->started.load() && g.a->out) {
        MMTIME mm = {};
        mm.wType = TIME_SAMPLES;
        if (waveOutGetPosition(g.a->out, &mm, sizeof(mm)) == MMSYSERR_NOERROR && mm.wType == TIME_SAMPLES) samples = (long)mm.u.sample;
    }
    size_t queued = 0;
    if (g.v) {
        std::lock_guard<std::mutex> lock(g.v->mu);
        queued = g.v->frames.size();
    }
    snprintf(b, sizeof(b), "pos=%.2f playing=%d ended=%d video(first=%d eof=%d queue=%d) audio(run=%d started=%d done=%d samples=%ld)", g.pos, g.playing, g.ended, g.v ? (int)g.v->first.load() : -1,
             g.v ? (int)g.v->eof.load() : -1, (int)queued, g.a ? 1 : 0, g.a ? (int)g.a->started.load() : -1, g.a ? (int)g.a->done.load() : -1, samples);
    return b;
}

} // namespace player

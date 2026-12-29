#include "engine.h"
#include "host.h"
#include "json.hpp"

#include <windows.h>
#include <map>
#include <mutex>
#include <thread>

using json = nlohmann::json;

namespace {

std::mutex g_mu;
RunState g_state;
HANDLE g_job = nullptr;
HANDLE g_process = nullptr;
std::thread g_reader;

std::string Str(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

bool Flag(const json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

const char* DisplayName(const std::string& key) {
    if (key == "youtube") return "YouTube";
    if (key == "tiktok") return "TikTok";
    if (key == "instagram") return "Instagram";
    if (key == "facebook") return "Facebook";
    return "";
}

void HandleLine(const std::string& line) {
    if (line.empty()) return;
    json j = json::parse(line, nullptr, false);
    std::lock_guard<std::mutex> lock(g_mu);
    if (j.is_discarded() || !j.is_object()) {
        g_state.log.push_back(line); // z. B. Warnungen von Node
        return;
    }
    const std::string type = Str(j, "type");
    const std::string platform = Str(j, "platform");
    if (type == "start") {
        g_state.dryRun = Flag(j, "dryRun");
        if (j.contains("platforms") && j["platforms"].is_array()) {
            for (const auto& p : j["platforms"]) {
                if (!p.is_string()) continue;
                const std::string key = p.get<std::string>();
                g_state.order.push_back(key);
                g_state.platforms[key].state = "waiting";
            }
        }
    } else if (type == "log") {
        const std::string message = Str(j, "message");
        if (!platform.empty()) g_state.platforms[platform].step = message;
        g_state.log.push_back(platform.empty() ? message : std::string(DisplayName(platform)) + "  \xc2\xb7  " + message);
    } else if (type == "platform") {
        PlatformRun& p = g_state.platforms[platform];
        p.state = Str(j, "state");
        if (p.state != "running") {
            p.url = Str(j, "url");
            p.error = Str(j, "error");
            p.note = Str(j, "note");
        }
    } else if (type == "account") {
        PlatformRun& p = g_state.platforms[platform];
        p.loggedIn = Flag(j, "loggedIn");
        p.state = p.loggedIn ? "ok" : "login";
    } else if (type == "warning") {
        g_state.warnings.push_back(Str(j, "message"));
    } else if (type == "error") {
        g_state.fatal = Str(j, "message");
    } else if (type == "done") {
        g_state.ok = Flag(j, "ok");
        g_state.finished = true;
    }
}

void ReaderThread(HANDLE pipe, HANDLE process) {
    std::string buffer;
    char chunk[4096];
    bool exited = false;
    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) break;
        if (available > 0) {
            DWORD read = 0;
            if (!ReadFile(pipe, chunk, sizeof(chunk), &read, nullptr) || read == 0) break;
            buffer.append(chunk, read);
            size_t pos;
            while ((pos = buffer.find('\n')) != std::string::npos) {
                std::string line = buffer.substr(0, pos);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                buffer.erase(0, pos + 1);
                HandleLine(line);
            }
            host::RequestRedraw();
            continue;
        }
        if (exited) break; // Prozess beendet und Pipe leer
        // Nicht auf das Schließen der Pipe warten: Chrome kann das Handle geerbt haben.
        exited = WaitForSingleObject(process, 40) == WAIT_OBJECT_0;
    }
    if (!buffer.empty()) HandleLine(buffer);

    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (!g_state.finished) {
            g_state.finished = true;
            g_state.ok = false;
            if (g_state.fatal.empty()) g_state.fatal = "Der Vorgang wurde abgebrochen oder unerwartet beendet.";
        }
        g_state.running = false;
        for (auto& kv : g_state.platforms)
            if (kv.second.state == "running" || kv.second.state == "waiting") kv.second.state = g_state.command == "check" ? "" : "cancelled";
    }
    CloseHandle(pipe);
    host::RequestRedraw();
}

void JoinReader() {
    if (g_reader.joinable()) g_reader.join();
    if (g_process) {
        CloseHandle(g_process);
        g_process = nullptr;
    }
}

// Job, der alles beendet, was darin läuft, sobald sein letztes Handle zugeht (auch wenn die App abstürzt).
HANDLE KillOnCloseJob() {
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return nullptr;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info));
    return job;
}

std::wstring FindTool(const std::wstring& name) {
    static std::mutex mu;
    static std::map<std::wstring, std::wstring> known;
    std::lock_guard<std::mutex> lock(mu);
    auto it = known.find(name);
    if (it != known.end()) return it->second;
    std::wstring found, path(GetEnvironmentVariableW(L"PATH", nullptr, 0), 0);
    if (!path.empty()) {
        path.resize(GetEnvironmentVariableW(L"PATH", path.data(), (DWORD)path.size()));
        wchar_t buf[MAX_PATH * 4];
        const DWORD n = SearchPathW(path.c_str(), name.c_str(), L".exe", (DWORD)(sizeof(buf) / sizeof(buf[0])), buf, nullptr);
        if (n > 0 && n < sizeof(buf) / sizeof(buf[0])) found.assign(buf, n);
    }
    return known[name] = found;
}

} // namespace

namespace engine {

std::wstring Tool(const wchar_t* name) {
    const std::wstring path = FindTool(name);
    // nicht gefunden: ein Pfad, den es nicht gibt – der Start scheitert dann sauber
    return L"\"" + (path.empty() ? std::wstring(L"?:\\") + name + L".exe" : path) + L"\"";
}

bool HasTool(const wchar_t* name) { return !FindTool(name).empty(); }

void Init() {
    // Alles, was die Engine startet (Node, Chrome), endet mit der App.
    g_job = KillOnCloseJob();
}

void Shutdown() {
    Cancel();
    JoinReader();
    if (g_job) CloseHandle(g_job);
}

bool Running() {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_state.running;
}

RunState Snapshot() {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_state;
}

void Clear() {
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_state.running) g_state = RunState();
}

bool Start(const std::string& command, const std::wstring& args, std::string* error) {
    if (Running()) {
        if (error) *error = "Es l\xc3\xa4uft bereits ein Vorgang.";
        return false;
    }
    JoinReader();

    const std::wstring engineDir = host::ExeDir() + L"\\engine";
    const std::wstring cli = engineDir + L"\\src\\cli.js";
    if (GetFileAttributesW(cli.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (error) *error = "Die Upload-Engine fehlt (Ordner \"engine\" neben der ReelPost.exe).";
        return false;
    }
    if (!HasTool(L"node")) {
        if (error) *error = "Node.js wurde nicht gefunden. Bitte Node.js installieren (nodejs.org) und ReelPost neu starten.";
        return false;
    }
    if (GetFileAttributesW((engineDir + L"\\node_modules\\playwright-core\\package.json").c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (error) *error = "Die Upload-Engine ist noch nicht eingerichtet. Bitte einmal setup.bat im ReelPost-Ordner ausführen.";
        return false;
    }

    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 1 << 16)) return false;
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

    STARTUPINFOW si = {sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = Tool(L"node") + L" \"" + cli + L"\" " + args + L" --json";
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, engineDir.c_str(), &si, &pi);
    CloseHandle(writePipe);
    CloseHandle(nul);
    if (!ok) {
        CloseHandle(readPipe);
        if (error) *error = "Node.js ließ sich nicht starten.";
        return false;
    }
    if (g_job) AssignProcessToJobObject(g_job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    g_process = pi.hProcess;

    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_state = RunState();
        g_state.command = command;
        g_state.running = true;
    }
    g_reader = std::thread(ReaderThread, readPipe, pi.hProcess);
    return true;
}

void Cancel() {
    if (!Running()) return;
    // Beendet Node und das ferngesteuerte Chrome; das Job-Objekt selbst bleibt für den nächsten Lauf bestehen.
    if (g_job) TerminateJobObject(g_job, 1);
}

std::string RunCapture(const std::wstring& commandLine, unsigned long timeoutMs, bool keepChildren) {
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    HANDLE readPipe = nullptr, writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 1 << 16)) return "";
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si = {sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = writePipe;
    si.hStdError = nul;
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = commandLine;
    HANDLE job = keepChildren ? nullptr : KillOnCloseJob();
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | (job ? CREATE_SUSPENDED : 0), nullptr, nullptr, &si, &pi);
    if (ok && job) {
        AssignProcessToJobObject(job, pi.hProcess);
        ResumeThread(pi.hThread);
    }
    CloseHandle(writePipe);
    CloseHandle(nul);
    std::string out;
    if (ok) {
        const DWORD start = GetTickCount();
        char chunk[4096];
        for (;;) {
            DWORD available = 0;
            if (!PeekNamedPipe(readPipe, nullptr, 0, nullptr, &available, nullptr)) break;
            if (available > 0) {
                DWORD read = 0;
                if (!ReadFile(readPipe, chunk, sizeof(chunk), &read, nullptr) || read == 0) break;
                out.append(chunk, read);
                continue;
            }
            if (WaitForSingleObject(pi.hProcess, 30) == WAIT_OBJECT_0) {
                if (!PeekNamedPipe(readPipe, nullptr, 0, nullptr, &available, nullptr) || available == 0) break;
            } else if (GetTickCount() - start > timeoutMs) {
                if (!job || !TerminateJobObject(job, 1)) TerminateProcess(pi.hProcess, 1);
                break;
            }
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    if (job) CloseHandle(job);
    CloseHandle(readPipe);
    return out;
}

} // namespace engine

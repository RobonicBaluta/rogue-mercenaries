// The online leaderboards' HTTPS calls (leaderboard_net.h).
#include "leaderboard_net.h"

#include <windows.h>

#include <winhttp.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "log.h"
#include "rm/leaderboard.h"
#include "version.h"

namespace rmre5::boardnet {

namespace {

struct Call {
    int id = 0;
    std::string path;
    std::string body;
};

// Never destroyed: the thread may still run while the process exits.
struct Shared {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Call> calls;
    std::vector<Answer> answers;
    int next = 1;
    int busy = 0;
    bool started = false;
};
Shared& S() {
    static Shared* s = new Shared();
    return *s;
}

// winhttp.dll's functions, found once on the worker thread.
struct WinHttp {
    bool ok = false;
    std::string why;
    decltype(&WinHttpOpen) Open = nullptr;
    decltype(&WinHttpConnect) Connect = nullptr;
    decltype(&WinHttpOpenRequest) OpenRequest = nullptr;
    decltype(&WinHttpSetTimeouts) SetTimeouts = nullptr;
    decltype(&WinHttpSetOption) SetOption = nullptr;
    decltype(&WinHttpSendRequest) SendRequest = nullptr;
    decltype(&WinHttpReceiveResponse) ReceiveResponse = nullptr;
    decltype(&WinHttpQueryHeaders) QueryHeaders = nullptr;
    decltype(&WinHttpQueryDataAvailable) QueryDataAvailable = nullptr;
    decltype(&WinHttpReadData) ReadData = nullptr;
    decltype(&WinHttpCloseHandle) CloseHandle = nullptr;
    HINTERNET session = nullptr;
};

template <typename T>
bool Find(HMODULE dll, const char* name, T& out) {
    out = reinterpret_cast<T>(GetProcAddress(dll, name));
    return out != nullptr;
}

WinHttp LoadWinHttp() {
    WinHttp w;
    HMODULE dll = LoadLibraryW(L"winhttp.dll");
    if (!dll) {
        w.why = "winhttp.dll did not load (error " + std::to_string(GetLastError()) + ")";
        return w;
    }
    const bool found = Find(dll, "WinHttpOpen", w.Open) && Find(dll, "WinHttpConnect", w.Connect) &&
                       Find(dll, "WinHttpOpenRequest", w.OpenRequest) && Find(dll, "WinHttpSetTimeouts", w.SetTimeouts) &&
                       Find(dll, "WinHttpSetOption", w.SetOption) && Find(dll, "WinHttpSendRequest", w.SendRequest) &&
                       Find(dll, "WinHttpReceiveResponse", w.ReceiveResponse) && Find(dll, "WinHttpQueryHeaders", w.QueryHeaders) &&
                       Find(dll, "WinHttpQueryDataAvailable", w.QueryDataAvailable) && Find(dll, "WinHttpReadData", w.ReadData) &&
                       Find(dll, "WinHttpCloseHandle", w.CloseHandle);
    if (!found) {
        w.why = "winhttp.dll lacks a function the mod uses";
        return w;
    }
    // A generic client name: nothing of the player's in it.
    const std::string agent = std::string("RogueMercenaries/") + kModVersion;
    const std::wstring wagent(agent.begin(), agent.end());
    w.session = w.Open(wagent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!w.session) {
        w.why = "WinHttpOpen failed (error " + std::to_string(GetLastError()) + ")";
        return w;
    }
    // TLS 1.2 and 1.3 where the system has 1.3; 1.2 alone where it doesn't.
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | 0x00002000 /* WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 */;
    if (!w.SetOption(w.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        w.SetOption(w.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    }
    w.SetTimeouts(w.session, 10000, 10000, 15000, 20000);  // resolve, connect, send, receive (ms)
    w.ok = true;
    return w;
}

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ASCII host, paths and headers

Answer Do(WinHttp& w, const Call& call) {
    Answer a;
    a.id = call.id;
    if (!w.ok) {
        a.error = w.why;
        return a;
    }
    const auto started = std::chrono::steady_clock::now();
    HINTERNET connection = w.Connect(w.session, Wide(rm::leaderboard::kHost).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connection ? w.OpenRequest(connection, L"POST", Wide(call.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                                   WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                   : nullptr;
    const std::wstring headers = L"Content-Type: application/json\r\nAccept: application/json\r\napikey: " +
                                 Wide(rm::leaderboard::kPublishableKey) + L"\r\n";
    bool sent = request && w.SendRequest(request, headers.c_str(), static_cast<DWORD>(-1L), const_cast<char*>(call.body.data()),
                                         static_cast<DWORD>(call.body.size()), static_cast<DWORD>(call.body.size()), 0);
    if (sent) sent = w.ReceiveResponse(request, nullptr) != FALSE;
    if (!sent) {
        a.error = std::string(!connection ? "no connection" : !request ? "no request" : "no answer") + " (error " +
                  std::to_string(GetLastError()) + ")";
    } else {
        DWORD status = 0, size = sizeof(status);
        w.QueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                       WINHTTP_NO_HEADER_INDEX);
        a.status = static_cast<int>(status);
        for (;;) {
            DWORD available = 0;
            if (!w.QueryDataAvailable(request, &available) || available == 0) break;
            std::string chunk(available, '\0');
            DWORD read = 0;
            if (!w.ReadData(request, chunk.data(), available, &read) || read == 0) break;
            a.body.append(chunk.data(), read);
            // A board's rows carry their runs' arenas, about 134 bytes each: 15 rows of the service's longest (receipt.ts,
            // LIMITS.arenas 500) come to 1 MB.
            if (a.body.size() > 2 * 1024 * 1024) break;
        }
    }
    if (request) w.CloseHandle(request);
    if (connection) w.CloseHandle(connection);
    a.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    return a;
}

void Worker() {
    WinHttp w = LoadWinHttp();
    if (!w.ok) RM_LOGW("leaderboards: %s; the boards stay offline", w.why.c_str());
    Shared& s = S();
    for (;;) {
        Call call;
        {
            std::unique_lock lock(s.mutex);
            s.wake.wait(lock, [&] { return !s.calls.empty(); });
            call = std::move(s.calls.front());
            s.calls.pop_front();
            ++s.busy;
        }
        Answer a = Do(w, call);
        std::lock_guard lock(s.mutex);
        --s.busy;
        s.answers.push_back(std::move(a));
    }
}

}  // namespace

int Post(const std::string& path, const std::string& body) {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    if (!s.started) {
        s.started = true;
        std::thread(Worker).detach();
    }
    const int id = s.next++;
    s.calls.push_back(Call{id, path, body});
    s.wake.notify_one();
    return id;
}

std::vector<Answer> TakeAnswers() {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    std::vector<Answer> out;
    out.swap(s.answers);
    return out;
}

int Pending() {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    return static_cast<int>(s.calls.size()) + s.busy;
}

}  // namespace rmre5::boardnet

// Rogue Launcher's newest versions, asked once a start (update_check.h).
#include "update_check.h"

#include <windows.h>

#include <winhttp.h>

#include <mutex>
#include <thread>

#include "log.h"
#include "rm/launcher.h"
#include "version.h"

namespace rmre5::updatecheck {

namespace {

// Never destroyed: the thread may still run while the process exits.
struct Shared {
    std::mutex mutex;
    bool started = false;
    std::optional<std::string> answer;
};
Shared& S() {
    static Shared* s = new Shared();
    return *s;
}

template <typename T>
bool Find(HMODULE dll, const char* name, T& out) {
    out = reinterpret_cast<T>(GetProcAddress(dll, name));
    return out != nullptr;
}

std::wstring Wide(std::string_view s) { return std::wstring(s.begin(), s.end()); }  // ASCII host, path and client name

// The request, start to end; "" when there is no answer to read.
std::string Ask() {
    HMODULE dll = LoadLibraryW(L"winhttp.dll");
    if (!dll) {
        RM_LOGW("update check: winhttp.dll did not load (error %lu)", GetLastError());
        return {};
    }
    decltype(&WinHttpOpen) Open = nullptr;
    decltype(&WinHttpConnect) Connect = nullptr;
    decltype(&WinHttpOpenRequest) OpenRequest = nullptr;
    decltype(&WinHttpSetTimeouts) SetTimeouts = nullptr;
    decltype(&WinHttpSendRequest) SendRequest = nullptr;
    decltype(&WinHttpReceiveResponse) ReceiveResponse = nullptr;
    decltype(&WinHttpQueryHeaders) QueryHeaders = nullptr;
    decltype(&WinHttpQueryDataAvailable) QueryDataAvailable = nullptr;
    decltype(&WinHttpReadData) ReadData = nullptr;
    decltype(&WinHttpCloseHandle) CloseHandle = nullptr;
    if (!(Find(dll, "WinHttpOpen", Open) && Find(dll, "WinHttpConnect", Connect) && Find(dll, "WinHttpOpenRequest", OpenRequest) &&
          Find(dll, "WinHttpSetTimeouts", SetTimeouts) && Find(dll, "WinHttpSendRequest", SendRequest) &&
          Find(dll, "WinHttpReceiveResponse", ReceiveResponse) && Find(dll, "WinHttpQueryHeaders", QueryHeaders) &&
          Find(dll, "WinHttpQueryDataAvailable", QueryDataAvailable) && Find(dll, "WinHttpReadData", ReadData) &&
          Find(dll, "WinHttpCloseHandle", CloseHandle))) {
        RM_LOGW("update check: winhttp.dll lacks a function it uses");
        return {};
    }
    const std::wstring agent = Wide(std::string("RogueMercenaries/") + kModVersion);
    HINTERNET session = Open(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return {};
    SetTimeouts(session, 10000, 10000, 10000, 15000);  // resolve, connect, send, receive (ms)
    // Each of the server's addresses in turn, until one answers.
    std::string body;
    DWORD status = 0;
    for (const std::string_view host : rm::launcher::kServerHosts) {
        HINTERNET connection = Connect(session, Wide(std::string(host)).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET request = connection ? OpenRequest(connection, L"GET", Wide(std::string(rm::launcher::kLatestPath)).c_str(), nullptr,
                                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                       : nullptr;
        if (request && SendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && ReceiveResponse(request, nullptr)) {
            DWORD size = sizeof(status);
            QueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                         WINHTTP_NO_HEADER_INDEX);
            for (;;) {
                DWORD available = 0;
                if (!QueryDataAvailable(request, &available) || available == 0) break;
                std::string chunk(available, '\0');
                DWORD read = 0;
                if (!ReadData(request, chunk.data(), available, &read) || read == 0) break;
                body.append(chunk.data(), read);
                if (body.size() > 16 * 1024) break;  // the answer is a few dozen bytes
            }
        } else {
            RM_LOGI("update check: no answer from %s (error %lu)", std::string(host).c_str(), GetLastError());
        }
        if (request) CloseHandle(request);
        if (connection) CloseHandle(connection);
        if (status != 0) break;  // an answer, good or not: the next address would say the same
    }
    CloseHandle(session);
    if (status != 0 && status != 200) RM_LOGI("update check: the server answered %lu", status);
    return status == 200 ? body : std::string();
}

}  // namespace

void Start() {
    Shared& s = S();
    {
        std::lock_guard lock(s.mutex);
        if (s.started) return;
        s.started = true;
    }
    std::thread([] {
        std::string body = Ask();
        Shared& shared = S();
        std::lock_guard lock(shared.mutex);
        shared.answer = std::move(body);
    }).detach();
}

std::optional<std::string> Take() {
    Shared& s = S();
    std::lock_guard lock(s.mutex);
    std::optional<std::string> out;
    out.swap(s.answer);
    return out;
}

}  // namespace rmre5::updatecheck

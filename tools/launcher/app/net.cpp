#include "net.h"

#include <windows.h>
#include <winhttp.h>

#include <cstdio>
#include <memory>
#include <vector>

namespace rl::net {
namespace {

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET x = nullptr) : h(x) {}
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

// In the player's words: what went wrong first, WinHTTP's number after (for a report). Unknown ones name the step.
std::string LastError(const char* what) {
    const DWORD e = GetLastError();
    const char* why = nullptr;
    switch (e) {
        case ERROR_WINHTTP_TIMEOUT: why = "the server took too long to answer"; break;
        case ERROR_WINHTTP_NAME_NOT_RESOLVED: why = "the server's name could not be looked up (offline?)"; break;
        case ERROR_WINHTTP_CANNOT_CONNECT: why = "no answer from the server"; break;
        case ERROR_WINHTTP_CONNECTION_ERROR: why = "the connection dropped"; break;
        case ERROR_WINHTTP_SECURE_FAILURE:
        case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
        case ERROR_WINHTTP_SECURE_INVALID_CA:
        case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
        case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID: why = "the server's secure connection was refused"; break;
        default: break;
    }
    char text[160];
    if (why) std::snprintf(text, sizeof(text), "%s (%lu)", why, static_cast<unsigned long>(e));
    else std::snprintf(text, sizeof(text), "%s failed, error %lu", what, static_cast<unsigned long>(e));
    return text;
}

HINTERNET Session() {
    // One session for the process: WinHTTP keeps the connections to the server alive between requests.
    static HINTERNET s = [] {
        HINTERNET h = WinHttpOpen(L"RogueLauncher/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!h) h = WinHttpOpen(L"RogueLauncher/1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (h) {
            DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
            protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
            if (!WinHttpSetOption(h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
                protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
                WinHttpSetOption(h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
            }
        }
        return h;
    }();
    return s;
}

struct Open {
    std::unique_ptr<Handle> connection, request;
    std::string error;
};

Open OpenRequest(const std::string& method, const std::string& url, int timeoutMs) {
    Open o;
    if (!Session()) { o.error = LastError("WinHttpOpen"); return o; }
    const std::wstring w = Wide(url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof(u);
    wchar_t host[256] = {}, path[2048] = {};
    u.lpszHostName = host;
    u.dwHostNameLength = 255;
    u.lpszUrlPath = path;
    u.dwUrlPathLength = 2047;
    wchar_t extra[2048] = {};
    u.lpszExtraInfo = extra;
    u.dwExtraInfoLength = 2047;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &u)) { o.error = "a bad address: " + url; return o; }
    const bool https = u.nScheme == INTERNET_SCHEME_HTTPS;
    o.connection = std::make_unique<Handle>(WinHttpConnect(Session(), host, u.nPort, 0));
    if (!o.connection->h) { o.error = LastError("WinHttpConnect"); return o; }
    const std::wstring target = std::wstring(path) + extra;
    o.request = std::make_unique<Handle>(WinHttpOpenRequest(o.connection->h, Wide(method).c_str(), target.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                            WINHTTP_DEFAULT_ACCEPT_TYPES, https ? WINHTTP_FLAG_SECURE : 0));
    if (!o.request->h) { o.error = LastError("WinHttpOpenRequest"); return o; }
    WinHttpSetTimeouts(o.request->h, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(o.request->h, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));
    return o;
}

bool Send(Open& o, const std::string& headers, const std::string& body, int& status) {
    const std::wstring h = Wide(headers);
    if (!WinHttpSendRequest(o.request->h, h.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : h.c_str(), h.empty() ? 0 : static_cast<DWORD>(-1L),
                            body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
                            static_cast<DWORD>(body.size()), 0)) {
        o.error = LastError("sending");
        return false;
    }
    if (!WinHttpReceiveResponse(o.request->h, nullptr)) {
        o.error = LastError("the answer");
        return false;
    }
    DWORD code = 0, size = sizeof(code);
    WinHttpQueryHeaders(o.request->h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size,
                        WINHTTP_NO_HEADER_INDEX);
    status = static_cast<int>(code);
    return true;
}

}  // namespace

Reply Request(const std::string& method, const std::string& url, const std::string& headers, const std::string& body, int timeoutMs) {
    Reply r;
    Open o = OpenRequest(method, url, timeoutMs);
    if (!o.error.empty()) { r.error = o.error; return r; }
    int status = 0;
    if (!Send(o, headers, body, status)) { r.error = o.error; return r; }
    wchar_t sig[160] = {};
    DWORD sigSize = sizeof(sig);
    if (WinHttpQueryHeaders(o.request->h, WINHTTP_QUERY_CUSTOM, L"X-RL-Signature", sig, &sigSize, WINHTTP_NO_HEADER_INDEX))
        for (const wchar_t* c = sig; *c; ++c) r.signature += static_cast<char>(*c < 128 ? *c : '?');
    std::vector<char> buf(64 * 1024);
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(o.request->h, buf.data(), static_cast<DWORD>(buf.size()), &got)) { r.error = LastError("reading"); return r; }
        if (got == 0) break;
        r.body.append(buf.data(), got);
        if (r.body.size() > 64ull * 1024 * 1024) { r.error = "the answer is too big"; return r; }
    }
    r.status = status;
    return r;
}

bool Download(const std::string& url, const std::string& headers, const std::wstring& file, const std::function<void(std::uint64_t)>& progress,
              const std::atomic<bool>* cancel, std::string& error, int* statusOut) {
    Open o = OpenRequest("GET", url, 60000);
    if (!o.error.empty()) { error = o.error; return false; }
    int status = 0;
    if (!Send(o, headers, {}, status)) { error = o.error; return false; }
    if (statusOut) *statusOut = status;
    if (status != 200) {
        error = "the server answered " + std::to_string(status);
        return false;
    }
    HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { error = "the download could not be written (" + std::to_string(GetLastError()) + ")"; return false; }
    std::vector<char> buf(256 * 1024);
    std::uint64_t total = 0;
    bool ok = true;
    for (;;) {
        if (cancel && cancel->load()) { error = "stopped"; ok = false; break; }
        DWORD got = 0;
        if (!WinHttpReadData(o.request->h, buf.data(), static_cast<DWORD>(buf.size()), &got)) { error = LastError("downloading"); ok = false; break; }
        if (got == 0) break;
        DWORD wrote = 0;
        if (!WriteFile(f, buf.data(), got, &wrote, nullptr) || wrote != got) { error = "the disk is full or the file is locked"; ok = false; break; }
        total += got;
        if (progress) progress(total);
    }
    CloseHandle(f);
    if (!ok) DeleteFileW(file.c_str());
    return ok;
}

}  // namespace rl::net

#pragma once

// Rogue Launcher's HTTP (WinHTTP, called from the worker thread only): the launcher's server, Discord's sign-in page through
// the browser, and the logs service. https by default; http only for a server given by hand (an SSH tunnel's 127.0.0.1).

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace rl::net {

struct Reply {
    int status = 0;        // 0: no answer (error says why)
    std::string body;
    std::string error;
    std::string signature;  // its X-RL-Signature header: publish.py's signature of the body, as the server keeps it
    bool ok() const { return status >= 200 && status < 300; }
};

/// `headers`: extra request headers, each "Name: value\r\n".
Reply Request(const std::string& method, const std::string& url, const std::string& headers = {}, const std::string& body = {},
              int timeoutMs = 30000);
inline Reply Get(const std::string& url, const std::string& headers = {}) { return Request("GET", url, headers); }

/// Streams a URL's body into `file` (replaced). `progress(bytesSoFar)` after each piece; `cancel` stops it. False with
/// `error` set when it did not finish.
bool Download(const std::string& url, const std::string& headers, const std::wstring& file, const std::function<void(std::uint64_t)>& progress,
              const std::atomic<bool>* cancel, std::string& error, int* status = nullptr);

}  // namespace rl::net

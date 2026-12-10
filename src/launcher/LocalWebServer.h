#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace swmp {

struct HttpResponse {
    int                  status      = 200;
    std::string          statusText  = "OK";
    std::string          contentType = "application/octet-stream";
    std::vector<uint8_t> body;
    std::string          extraHeaders;
};

struct LocalWebHandlers {
    std::function<HttpResponse(const std::string& relPath)>                         onAsset;
    std::function<std::string()>                                                    onCatalog;
    std::function<std::string(uint64_t clientRev, uint64_t clientCatRev, bool& ch)> onState;
    std::function<std::string(const std::string& jsonBody)>                         onCommand;
};

class LocalWebServer final {
public:
    LocalWebServer() = default;
    ~LocalWebServer();

    LocalWebServer(const LocalWebServer&) = delete;
    LocalWebServer& operator=(const LocalWebServer&) = delete;

    bool Start(const std::string& uiDir, LocalWebHandlers handlers);
    void Stop();

    bool        IsRunning() const { return m_running.load(); }
    uint16_t    GetPort() const { return m_port; }
    std::string GetUrl() const;

private:
    void AcceptLoop();
    void HandleClient(uintptr_t clientSock);
    HttpResponse RouteRequest(const std::string& method, const std::string& target, const std::string& body);
    HttpResponse ServeStaticUiFile(const std::string& reqPath);

    std::string       m_uiDir;
    LocalWebHandlers  m_handlers{};
    uintptr_t         m_listenSock  = static_cast<uintptr_t>(~0ull);
    uint16_t          m_port        = 0;
    bool              m_wsaInit     = false;
    std::atomic<bool> m_running{ false };
    std::atomic<int>  m_activeWorkers{ 0 };
    std::thread       m_acceptThread;
};

} // namespace swmp

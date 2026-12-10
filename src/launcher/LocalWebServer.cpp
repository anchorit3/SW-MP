#include "LocalWebServer.h"
#include "../core/Logger.h"

#include <WinSock2.h>
#include <WS2tcpip.h>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace swmp {

namespace {

std::string ToLowerStr(std::string s) {
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string UrlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size()) {
            const auto hexVal = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                return -1;
            };
            const int hi = hexVal(s[i + 1]);
            const int lo = hexVal(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

const char* MimeFromPath(const std::string& path) {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos) return "application/octet-stream";
    const std::string ext = ToLowerStr(path.substr(dot));
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".js")   return "application/javascript; charset=utf-8";
    if (ext == ".css")  return "text/css; charset=utf-8";
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".png")  return "image/png";
    if (ext == ".svg")  return "image/svg+xml";
    if (ext == ".ico")  return "image/x-icon";
    if (ext == ".ogg")  return "audio/ogg";
    if (ext == ".wav")  return "audio/wav";
    return "application/octet-stream";
}

uint64_t ParseQueryUint64(const std::string& query, const char* key) {
    if (query.empty() || !key) return 0;
    const std::string needle = std::string(key) + "=";
    size_t pos = 0;
    while (pos < query.size()) {
        const size_t amp = query.find('&', pos);
        const std::string part = (amp == std::string::npos) ? query.substr(pos) : query.substr(pos, amp - pos);
        if (part.compare(0, needle.size(), needle) == 0) {
            return std::strtoull(part.substr(needle.size()).c_str(), nullptr, 10);
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return 0;
}

bool SendAll(SOCKET s, const char* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        const int chunk = static_cast<int>(std::min<size_t>(len - sent, 65536));
        const int n = send(s, data + sent, chunk, 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

} // namespace

LocalWebServer::~LocalWebServer() {
    Stop();
}

bool LocalWebServer::Start(const std::string& uiDir, LocalWebHandlers handlers) {
    Stop();

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        MP_LOG_ERROR("[WEB] WSAStartup failed (%d)", WSAGetLastError());
        return false;
    }
    m_wsaInit = true;
    m_uiDir = uiDir;
    while (!m_uiDir.empty() && (m_uiDir.back() == '\\' || m_uiDir.back() == '/')) {
        m_uiDir.pop_back();
    }
    m_handlers = std::move(handlers);

    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) {
        MP_LOG_ERROR("[WEB] socket() failed (%d)", WSAGetLastError());
        Stop();
        return false;
    }

    int opt = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
        MP_LOG_ERROR("[WEB] bind(127.0.0.1:0) failed (%d)", WSAGetLastError());
        closesocket(ls);
        Stop();
        return false;
    }

    int addrLen = sizeof(addr);
    if (getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &addrLen) == SOCKET_ERROR) {
        closesocket(ls);
        Stop();
        return false;
    }
    m_port = ntohs(addr.sin_port);

    if (listen(ls, 16) == SOCKET_ERROR) {
        MP_LOG_ERROR("[WEB] listen() failed (%d)", WSAGetLastError());
        closesocket(ls);
        Stop();
        return false;
    }

    m_listenSock = static_cast<uintptr_t>(ls);
    m_running.store(true);
    m_acceptThread = std::thread(&LocalWebServer::AcceptLoop, this);
    MP_LOG_INFO("[WEB] Local browser UI server listening at %s", GetUrl().c_str());
    return true;
}

void LocalWebServer::Stop() {
    m_running.store(false);
    if (m_listenSock != static_cast<uintptr_t>(~0ull)) {
        closesocket(static_cast<SOCKET>(m_listenSock));
        m_listenSock = static_cast<uintptr_t>(~0ull);
    }
    if (m_acceptThread.joinable()) {
        m_acceptThread.join();
    }
    for (int i = 0; i < 50 && m_activeWorkers.load() > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (m_wsaInit) {
        WSACleanup();
        m_wsaInit = false;
    }
    m_port = 0;
}

std::string LocalWebServer::GetUrl() const {
    if (m_port == 0) return std::string();
    char buf[64] = {};
    std::snprintf(buf, sizeof(buf), "http://127.0.0.1:%u/", static_cast<unsigned>(m_port));
    return std::string(buf);
}

void LocalWebServer::AcceptLoop() {
    const SOCKET ls = static_cast<SOCKET>(m_listenSock);
    while (m_running.load()) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(ls, &rfds);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 50000; // 50ms poll so Stop() never blocks on accept()
        const int sel = select(0, &rfds, nullptr, nullptr, &tv);
        if (sel == SOCKET_ERROR || !m_running.load()) {
            break;
        }
        if (sel == 0) {
            continue;
        }
        sockaddr_in peer{};
        int peerLen = sizeof(peer);
        SOCKET cs = accept(ls, reinterpret_cast<sockaddr*>(&peer), &peerLen);
        if (cs == INVALID_SOCKET) {
            if (!m_running.load()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }
        m_activeWorkers.fetch_add(1);
        std::thread([this, cs]() {
            HandleClient(static_cast<uintptr_t>(cs));
            m_activeWorkers.fetch_sub(1);
        }).detach();
    }
}

void LocalWebServer::HandleClient(uintptr_t clientSock) {
    const SOCKET cs = static_cast<SOCKET>(clientSock);
    const DWORD timeoutMs = 5000;
    setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
    setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));

    std::string reqBuf;
    reqBuf.reserve(4096);
    char tmp[4096];
    size_t headerEnd = std::string::npos;

    while (reqBuf.size() < 262144) {
        const int n = recv(cs, tmp, sizeof(tmp), 0);
        if (n <= 0) break;
        reqBuf.append(tmp, static_cast<size_t>(n));
        headerEnd = reqBuf.find("\r\n\r\n");
        if (headerEnd != std::string::npos) break;
    }
    if (headerEnd == std::string::npos) {
        closesocket(cs);
        return;
    }

    const std::string headersBlock = reqBuf.substr(0, headerEnd);
    std::string body = reqBuf.substr(headerEnd + 4);

    std::istringstream hss(headersBlock);
    std::string reqLine;
    std::getline(hss, reqLine);
    if (!reqLine.empty() && reqLine.back() == '\r') reqLine.pop_back();

    std::string method, target;
    {
        std::istringstream rls(reqLine);
        rls >> method >> target;
    }

    size_t contentLength = 0;
    std::string hLine;
    while (std::getline(hss, hLine)) {
        if (!hLine.empty() && hLine.back() == '\r') hLine.pop_back();
        const size_t colon = hLine.find(':');
        if (colon == std::string::npos) continue;
        const std::string k = ToLowerStr(hLine.substr(0, colon));
        if (k == "content-length") {
            contentLength = static_cast<size_t>(std::strtoul(hLine.substr(colon + 1).c_str(), nullptr, 10));
        }
    }

    if (contentLength > 1048576) contentLength = 1048576;
    while (body.size() < contentLength) {
        const int n = recv(cs, tmp, sizeof(tmp), 0);
        if (n <= 0) break;
        body.append(tmp, static_cast<size_t>(n));
    }
    if (body.size() > contentLength) {
        body.resize(contentLength);
    }

    HttpResponse resp = RouteRequest(method, target, body);

    std::ostringstream oss;
    oss << "HTTP/1.1 " << resp.status << " " << resp.statusText << "\r\n"
        << "Content-Type: " << resp.contentType << "\r\n"
        << "Content-Length: " << resp.body.size() << "\r\n"
        << "Connection: close\r\n"
        << "Access-Control-Allow-Origin: *\r\n";
    if (!resp.extraHeaders.empty()) {
        oss << resp.extraHeaders;
        if (resp.extraHeaders.back() != '\n') oss << "\r\n";
    }
    oss << "\r\n";

    const std::string hdrStr = oss.str();
    if (SendAll(cs, hdrStr.data(), hdrStr.size()) && !resp.body.empty()) {
        SendAll(cs, reinterpret_cast<const char*>(resp.body.data()), resp.body.size());
    }
    shutdown(cs, SD_SEND);
    closesocket(cs);
}

HttpResponse LocalWebServer::ServeStaticUiFile(const std::string& reqPath) {
    std::string rel = (reqPath == "/" || reqPath.empty()) ? "index.html" : reqPath;
    if (!rel.empty() && rel[0] == '/') rel.erase(0, 1);
    rel = UrlDecode(rel);
    if (rel.empty() || rel.find("..") != std::string::npos ||
        rel.find('\\') != std::string::npos || rel.find('\0') != std::string::npos) {
        return { 404, "Not Found", "text/plain", {}, "" };
    }

    const std::string full = m_uiDir + "\\" + rel;
    std::ifstream ifs(full, std::ios::binary | std::ios::ate);
    if (!ifs.is_open()) {
        return { 404, "Not Found", "text/plain", {}, "" };
    }
    const std::streamoff sz = ifs.tellg();
    if (sz < 0) {
        return { 500, "Internal Server Error", "text/plain", {}, "" };
    }
    ifs.seekg(0, std::ios::beg);

    HttpResponse resp;
    resp.status = 200;
    resp.statusText = "OK";
    resp.contentType = MimeFromPath(full);
    resp.extraHeaders = "Cache-Control: no-cache\r\n";
    resp.body.resize(static_cast<size_t>(sz));
    if (sz > 0) {
        ifs.read(reinterpret_cast<char*>(resp.body.data()), sz);
    }
    return resp;
}

HttpResponse LocalWebServer::RouteRequest(const std::string& method, const std::string& target, const std::string& body) {
    if (!m_running.load()) {
        return { 503, "Service Unavailable", "text/plain", {}, "" };
    }

    std::string path = target;
    std::string query;
    const size_t qPos = target.find('?');
    if (qPos != std::string::npos) {
        path = target.substr(0, qPos);
        query = target.substr(qPos + 1);
    }

    if (method == "OPTIONS") {
        return { 204, "No Content", "text/plain", {}, "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\nAccess-Control-Allow-Headers: Content-Type\r\n" };
    }

    if (method == "GET" && path == "/api/catalog") {
        const std::string json = m_handlers.onCatalog ? m_handlers.onCatalog() : "{}";
        HttpResponse r{ 200, "OK", "application/json; charset=utf-8", {}, "Cache-Control: no-store\r\n" };
        r.body.assign(json.begin(), json.end());
        return r;
    }

    if (method == "GET" && path == "/api/state") {
        const uint64_t clientRev = ParseQueryUint64(query, "rev");
        const uint64_t clientCatRev = ParseQueryUint64(query, "catRev");
        bool changed = true;
        const std::string json = m_handlers.onState ? m_handlers.onState(clientRev, clientCatRev, changed) : "{}";
        if (!changed) {
            return { 204, "No Content", "application/json; charset=utf-8", {}, "Cache-Control: no-store\r\n" };
        }
        HttpResponse r{ 200, "OK", "application/json; charset=utf-8", {}, "Cache-Control: no-store\r\n" };
        r.body.assign(json.begin(), json.end());
        return r;
    }

    if (method == "POST" && path == "/api/cmd") {
        const std::string json = m_handlers.onCommand ? m_handlers.onCommand(body) : "{\"ok\":true}";
        HttpResponse r{ 200, "OK", "application/json; charset=utf-8", {}, "Cache-Control: no-store\r\n" };
        r.body.assign(json.begin(), json.end());
        return r;
    }

    if (method == "GET" && path.compare(0, 8, "/assets/") == 0) {
        const std::string rel = UrlDecode(path.substr(8));
        if (m_handlers.onAsset) {
            return m_handlers.onAsset(rel);
        }
        return { 404, "Not Found", "text/plain", {}, "" };
    }

    if (method == "GET") {
        return ServeStaticUiFile(path);
    }

    return { 405, "Method Not Allowed", "text/plain", {}, "" };
}

} // namespace swmp

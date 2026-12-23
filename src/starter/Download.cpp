#include "Download.h"

#include <Windows.h>
#include <winhttp.h>

#include <memory>

namespace swmp::starter {

namespace {

constexpr int    kResolveTimeoutMs = 15000;
constexpr int    kConnectTimeoutMs = 8000;
constexpr int    kSendTimeoutMs = 5000;
constexpr int    kReceiveTimeoutMs = 15000;
constexpr size_t kMaxBodyBytes = 128u * 1024u * 1024u;

struct CloseInternetHandle {
    void operator()(void* handle) const { WinHttpCloseHandle(handle); }
};
using InternetHandle = std::unique_ptr<void, CloseInternetHandle>;

DWORD ReadNumber(HINTERNET request, DWORD header) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    WinHttpQueryHeaders(request, header | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &value, &size,
                        WINHTTP_NO_HEADER_INDEX);
    return value;
}

bool ReadBody(HINTERNET request, Bytes& body, const Progress& progress) {
    const size_t expected = ReadNumber(request, WINHTTP_QUERY_CONTENT_LENGTH);
    if (expected > kMaxBodyBytes) return false;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) return false;
        if (available == 0) break;
        const size_t offset = body.size();
        if (offset + available > kMaxBodyBytes) return false;
        body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request, body.data() + offset, available, &read)) return false;
        body.resize(offset + read);
        if (read == 0) break;
        if (progress && expected > 0) progress(static_cast<int>(uint64_t{body.size()} * 100 / expected));
    }
    return expected == 0 || body.size() == expected;
}

}

bool Download(const std::string& url, Bytes& body, const Progress& progress) {
    body.clear();
    const std::wstring wideUrl(url.begin(), url.end());
    wchar_t host[256] = {};
    wchar_t path[4096] = {};
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = ARRAYSIZE(host);
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = ARRAYSIZE(path);
    if (!WinHttpCrackUrl(wideUrl.c_str(), 0, 0, &parts)) return false;

    const InternetHandle session(WinHttpOpen(L"StarWolvesMP-Updater/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                             WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return false;
    WinHttpSetTimeouts(session.get(), kResolveTimeoutMs, kConnectTimeoutMs, kSendTimeoutMs, kReceiveTimeoutMs);
    const InternetHandle connection(WinHttpConnect(session.get(), host, parts.nPort, 0));
    if (!connection) return false;
    const InternetHandle request(WinHttpOpenRequest(connection.get(), L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                                    WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                    parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request) return false;
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        return false;
    }
    return ReadNumber(request.get(), WINHTTP_QUERY_STATUS_CODE) == HTTP_STATUS_OK && ReadBody(request.get(), body, progress);
}

}

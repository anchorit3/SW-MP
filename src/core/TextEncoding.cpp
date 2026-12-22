#include "TextEncoding.h"

#include <Windows.h>

namespace swmp {

namespace {

constexpr UINT kCentralEuropeanCodePage = 1250;

std::string Convert(const std::string& text, UINT from, UINT to) {
    if (text.empty()) return {};
    const int textLength = static_cast<int>(text.size());
    const int wideLength = MultiByteToWideChar(from, 0, text.c_str(), textLength, nullptr, 0);
    if (wideLength <= 0) return text;
    std::wstring wide(static_cast<size_t>(wideLength), L'\0');
    MultiByteToWideChar(from, 0, text.c_str(), textLength, wide.data(), wideLength);
    const int outLength = WideCharToMultiByte(to, 0, wide.c_str(), wideLength, nullptr, 0, nullptr, nullptr);
    if (outLength <= 0) return text;
    std::string out(static_cast<size_t>(outLength), '\0');
    WideCharToMultiByte(to, 0, wide.c_str(), wideLength, out.data(), outLength, nullptr, nullptr);
    return out;
}

}

std::string Utf8ToCp1250(const std::string& utf8) {
    return Convert(utf8, CP_UTF8, kCentralEuropeanCodePage);
}

std::string Cp1250ToUtf8(const std::string& cp1250) {
    return Convert(cp1250, kCentralEuropeanCodePage, CP_UTF8);
}

}

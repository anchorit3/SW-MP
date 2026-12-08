#include "GameAssets.h"
#include "Localization.h"
#include "../core/Logger.h"

#include <miniz.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace swmp {

namespace {

struct XmlAssetMeta {
    std::string locKey;      // uppercase #M_...
    std::string imageBase;   // <flat_image> or <face_texture>
    std::string mappingName; // <mapping_name> for hull slot blueprint
};

struct BlueprintMeta {
    std::string sheetName;
    int         sheetIndex = 0;
    std::vector<BlueprintSlot> slots;
};

std::string g_dataRootDir; // "<gameDir>\\DATA\\"
mz_zip_archive g_zip{};
bool g_zipOpen = false;
std::unordered_map<std::string, mz_uint> g_zipIndexByLowerPath;
std::unordered_map<std::string, std::string> g_ddsByCatAndBase; // "carcass|excalibur_player" -> full zip path

std::unordered_map<std::string, XmlAssetMeta> g_hullMeta;
std::unordered_map<std::string, XmlAssetMeta> g_pilotMeta;
std::unordered_map<std::string, XmlAssetMeta> g_moduleMeta;
std::unordered_map<std::string, BlueprintMeta> g_blueprintCache;
std::unordered_map<std::string, AudioAsset> g_audioCache;

std::unordered_map<std::string, std::wstring> g_gameLocStrings;
std::unordered_map<std::string, HBITMAP> g_bmpCache;
std::unordered_map<std::string, std::vector<uint8_t>> g_pngCache;
HBITMAP g_logoBmp = nullptr;
std::vector<uint8_t> g_logoPng;
std::string g_loadedLocFolder;

std::string ToLowerAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string ToUpperAscii(std::string s) {
    for (char& c : s) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return s;
}

std::string NormalizeSlash(std::string s) {
    for (char& c : s) {
        if (c == '\\') c = '/';
    }
    return ToLowerAscii(std::move(s));
}

std::string TrimAscii(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

bool ReadDiskFile(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
        std::fclose(f);
        return false;
    }
    out.resize(static_cast<size_t>(sz));
    const size_t n = std::fread(out.data(), 1, static_cast<size_t>(sz), f);
    std::fclose(f);
    return n == static_cast<size_t>(sz);
}

std::string GetLauncherExeDir() {
    char buf[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string full(buf);
    const size_t slash = full.find_last_of("\\/");
    return (slash != std::string::npos) ? full.substr(0, slash + 1) : ".\\";
}

const std::vector<uint8_t>* LoadVariantPngCached(const std::string& cacheKey, const std::string& fileName) {
    auto cit = g_pngCache.find(cacheKey);
    if (cit != g_pngCache.end()) {
        return cit->second.empty() ? nullptr : &cit->second;
    }
    const std::string exeDir = GetLauncherExeDir();
    std::vector<uint8_t> pngBytes;
    const std::string candidates[2] = {
        exeDir + "assets\\variants\\" + fileName,
        exeDir + "..\\assets\\variants\\" + fileName,
    };
    for (const auto& p : candidates) {
        if (ReadDiskFile(p, pngBytes)) {
            break;
        }
    }
    auto [insIt, ok] = g_pngCache.emplace(cacheKey, std::move(pngBytes));
    (void)ok;
    return insIt->second.empty() ? nullptr : &insIt->second;
}

bool ReadZipEntry(const std::string& lowerPath, std::vector<uint8_t>& out) {
    if (!g_zipOpen) return false;
    auto it = g_zipIndexByLowerPath.find(NormalizeSlash(lowerPath));
    if (it == g_zipIndexByLowerPath.end()) return false;
    size_t sz = 0;
    void* ptr = mz_zip_reader_extract_to_heap(&g_zip, it->second, &sz, 0);
    if (!ptr) return false;
    out.resize(sz);
    if (sz > 0) std::memcpy(out.data(), ptr, sz);
    mz_free(ptr);
    return true;
}

std::string ExtractXmlChild(const std::string& block, const char* tag) {
    const std::string open = std::string("<") + tag + ">";
    const std::string close = std::string("</") + tag + ">";
    const size_t p1 = block.find(open);
    if (p1 == std::string::npos) return std::string();
    const size_t start = p1 + open.size();
    const size_t p2 = block.find(close, start);
    if (p2 == std::string::npos) return std::string();
    return TrimAscii(block.substr(start, p2 - start));
}

void ParseSimpleXmlMeta(const std::vector<uint8_t>& bytes,
                        const char* nameTag,
                        const char* imgTag,
                        std::unordered_map<std::string, XmlAssetMeta>& outMap) {
    outMap.clear();
    const std::string xml(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    size_t pos = 0;
    while (true) {
        const size_t openPos = xml.find('<', pos);
        if (openPos == std::string::npos) break;
        const size_t gtPos = xml.find('>', openPos);
        if (gtPos == std::string::npos) break;

        const std::string tagHdr = xml.substr(openPos + 1, gtPos - openPos - 1);
        const size_t nmAttr = tagHdr.find("name=\"");
        if (nmAttr != std::string::npos && !tagHdr.empty() && tagHdr[0] != '/' && tagHdr[0] != '?' && tagHdr[0] != '!') {
            const size_t sp = tagHdr.find_first_of(" \t\r\n");
            const std::string tagName = (sp != std::string::npos) ? tagHdr.substr(0, sp) : tagHdr;
            const size_t q1 = nmAttr + 6;
            const size_t q2 = tagHdr.find('"', q1);
            if (q2 != std::string::npos) {
                const std::string objName = tagHdr.substr(q1, q2 - q1);
                const std::string closeTag = "</" + tagName + ">";
                const size_t closePos = xml.find(closeTag, gtPos + 1);
                if (closePos != std::string::npos) {
                    const std::string block = xml.substr(gtPos + 1, closePos - gtPos - 1);
                    XmlAssetMeta meta{};
                    meta.locKey = ToUpperAscii(ExtractXmlChild(block, nameTag));
                    meta.imageBase = ToLowerAscii(ExtractXmlChild(block, imgTag));
                    meta.mappingName = ToLowerAscii(ExtractXmlChild(block, "mapping_name"));
                    outMap[ToLowerAscii(objName)] = std::move(meta);
                    pos = closePos + closeTag.size();
                    continue;
                }
            }
        }
        pos = gtPos + 1;
    }
}

void ParseLocFile(const std::vector<uint8_t>& bytes) {
    const std::string raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        const std::string tr = TrimAscii(line);
        if (tr.empty() || tr[0] != '#') continue;
        const size_t eq = tr.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = ToUpperAscii(TrimAscii(tr.substr(0, eq)));
        const std::string val = TrimAscii(tr.substr(eq + 1));
        if (!key.empty() && !val.empty()) {
            g_gameLocStrings[key] = Cp1250ToWide(val);
        }
    }
}

// ---------- DDS Decoder (DXT1 / DXT3 / DXT5 / Uncompressed 16 & 32 bit) ----------

inline void DecodeRgb565(uint16_t c, uint8_t& r, uint8_t& g, uint8_t& b) {
    r = static_cast<uint8_t>(((c >> 11) & 0x1F) * 255 / 31);
    g = static_cast<uint8_t>(((c >> 5) & 0x3F) * 255 / 63);
    b = static_cast<uint8_t>((c & 0x1F) * 255 / 31);
}

inline uint8_t ExtractMaskedChannel(uint32_t pixel, uint32_t mask) {
    if (mask == 0) return 255u;
    uint32_t shift = 0;
    uint32_t m = mask;
    while ((m & 1u) == 0u) {
        ++shift;
        m >>= 1;
    }
    if (m == 0) return 255u;
    const uint32_t v = (pixel & mask) >> shift;
    return static_cast<uint8_t>((v * 255u) / m);
}

HBITMAP CreatePremulBitmapFromRgba(const std::vector<uint8_t>& rgba, int w, int h) {
    if (w <= 0 || h <= 0 || rgba.size() < static_cast<size_t>(w * h * 4)) return nullptr;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h; // top-down DIB
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HBITMAP hBmp = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);
    if (!hBmp || !bits) return nullptr;

    auto* dst = static_cast<uint8_t*>(bits);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const size_t si = static_cast<size_t>((y * w + x) * 4);
            const uint8_t r = rgba[si + 0];
            const uint8_t g = rgba[si + 1];
            const uint8_t b = rgba[si + 2];
            const uint8_t a = rgba[si + 3];
            // Windows AlphaBlend AC_SRC_ALPHA requires premultiplied BGRA
            dst[si + 0] = static_cast<uint8_t>((static_cast<uint32_t>(b) * a) / 255u);
            dst[si + 1] = static_cast<uint8_t>((static_cast<uint32_t>(g) * a) / 255u);
            dst[si + 2] = static_cast<uint8_t>((static_cast<uint32_t>(r) * a) / 255u);
            dst[si + 3] = a;
        }
    }
    return hBmp;
}

void CropRgbaToAlphaBounds(std::vector<uint8_t>& rgba, int& w, int& h) {
    if (w <= 0 || h <= 0 || rgba.size() < static_cast<size_t>(w * h * 4)) return;
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (rgba[(y * w + x) * 4 + 3] > 10u) {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
            }
        }
    }
    if (maxX < minX || maxY < minY) return;
    if (minX == 0 && minY == 0 && maxX == w - 1 && maxY == h - 1) return;

    const int outW = maxX - minX + 1;
    const int outH = maxY - minY + 1;
    std::vector<uint8_t> cropped(static_cast<size_t>(outW * outH * 4), 0);
    for (int y = 0; y < outH; ++y) {
        std::memcpy(
            cropped.data() + static_cast<size_t>(y * outW * 4),
            rgba.data() + static_cast<size_t>(((minY + y) * w + minX) * 4),
            static_cast<size_t>(outW * 4));
    }
    rgba = std::move(cropped);
    w = outW;
    h = outH;
}

bool DecodeDdsToRgba(const std::vector<uint8_t>& dds,
                     std::vector<uint8_t>& outRgba,
                     int& outW,
                     int& outH,
                     bool cropTransparent = false) {
    outRgba.clear();
    outW = 0;
    outH = 0;
    if (dds.size() < 128) return false;
    const uint32_t magic = *reinterpret_cast<const uint32_t*>(dds.data());
    if (magic != 0x20534444u) return false; // "DDS "

    const int h = static_cast<int>(*reinterpret_cast<const uint32_t*>(dds.data() + 12));
    const int w = static_cast<int>(*reinterpret_cast<const uint32_t*>(dds.data() + 16));
    if (w <= 0 || h <= 0 || w > 2048 || h > 2048) return false;

    const uint32_t pfFlags = *reinterpret_cast<const uint32_t*>(dds.data() + 80);
    const char* fourcc     = reinterpret_cast<const char*>(dds.data() + 84);
    const uint32_t bpp     = *reinterpret_cast<const uint32_t*>(dds.data() + 88);
    const uint32_t rMask   = *reinterpret_cast<const uint32_t*>(dds.data() + 92);
    const uint32_t gMask   = *reinterpret_cast<const uint32_t*>(dds.data() + 96);
    const uint32_t bMask   = *reinterpret_cast<const uint32_t*>(dds.data() + 100);
    const uint32_t aMask   = *reinterpret_cast<const uint32_t*>(dds.data() + 104);

    std::vector<uint8_t> rgba(static_cast<size_t>(w * h * 4), 0);
    const uint8_t* src = dds.data() + 128;
    const size_t srcBytes = dds.size() - 128;

    if (pfFlags & 0x4u) { // DDPF_FOURCC
        const bool isDxt1 = (std::memcmp(fourcc, "DXT1", 4) == 0);
        const bool isDxt3 = (std::memcmp(fourcc, "DXT3", 4) == 0);
        const bool isDxt5 = (std::memcmp(fourcc, "DXT5", 4) == 0);
        if (!isDxt1 && !isDxt3 && !isDxt5) return false;

        const int bw = (w + 3) / 4;
        const int bh = (h + 3) / 4;
        const size_t blockSize = isDxt1 ? 8u : 16u;
        if (srcBytes < static_cast<size_t>(bw * bh) * blockSize) return false;

        for (int by = 0; by < bh; ++by) {
            for (int bx = 0; bx < bw; ++bx) {
                const uint8_t* blk = src + (static_cast<size_t>(by * bw + bx) * blockSize);
                const uint8_t* colBlk = isDxt1 ? blk : (blk + 8);

                const uint16_t c0 = *reinterpret_cast<const uint16_t*>(colBlk + 0);
                const uint16_t c1 = *reinterpret_cast<const uint16_t*>(colBlk + 2);
                const uint32_t lut = *reinterpret_cast<const uint32_t*>(colBlk + 4);

                uint8_t cr[4]{}, cg[4]{}, cb[4]{}, ca[4]{ 255, 255, 255, 255 };
                DecodeRgb565(c0, cr[0], cg[0], cb[0]);
                DecodeRgb565(c1, cr[1], cg[1], cb[1]);
                if (!isDxt1 || c0 > c1) {
                    cr[2] = static_cast<uint8_t>((2 * cr[0] + cr[1]) / 3);
                    cg[2] = static_cast<uint8_t>((2 * cg[0] + cg[1]) / 3);
                    cb[2] = static_cast<uint8_t>((2 * cb[0] + cb[1]) / 3);
                    cr[3] = static_cast<uint8_t>((cr[0] + 2 * cr[1]) / 3);
                    cg[3] = static_cast<uint8_t>((cg[0] + 2 * cg[1]) / 3);
                    cb[3] = static_cast<uint8_t>((cb[0] + 2 * cb[1]) / 3);
                } else {
                    cr[2] = static_cast<uint8_t>((cr[0] + cr[1]) / 2);
                    cg[2] = static_cast<uint8_t>((cg[0] + cg[1]) / 2);
                    cb[2] = static_cast<uint8_t>((cb[0] + cb[1]) / 2);
                    ca[3] = 0u;
                }

                uint8_t dxt5Alphas[8]{};
                uint64_t dxt5Idx = 0;
                if (isDxt5) {
                    const uint8_t a0 = blk[0], a1 = blk[1];
                    dxt5Alphas[0] = a0;
                    dxt5Alphas[1] = a1;
                    if (a0 > a1) {
                        for (int k = 1; k <= 6; ++k) {
                            dxt5Alphas[1 + k] = static_cast<uint8_t>(((7 - k) * a0 + k * a1) / 7);
                        }
                    } else {
                        for (int k = 1; k <= 4; ++k) {
                            dxt5Alphas[1 + k] = static_cast<uint8_t>(((5 - k) * a0 + k * a1) / 5);
                        }
                        dxt5Alphas[6] = 0u;
                        dxt5Alphas[7] = 255u;
                    }
                    std::memcpy(&dxt5Idx, blk + 2, 6);
                }

                for (int py = 0; py < 4; ++py) {
                    const int gy = by * 4 + py;
                    if (gy >= h) continue;
                    for (int px = 0; px < 4; ++px) {
                        const int gx = bx * 4 + px;
                        if (gx >= w) continue;
                        const int pIdx = py * 4 + px;
                        const uint32_t ci = (lut >> (pIdx * 2)) & 0x3u;
                        uint8_t alpha = ca[ci];
                        if (isDxt3) {
                            const uint8_t ab = blk[pIdx / 2];
                            const uint8_t nib = (pIdx & 1) ? ((ab >> 4) & 0xFu) : (ab & 0xFu);
                            alpha = static_cast<uint8_t>(nib * 17u);
                        } else if (isDxt5) {
                            const uint32_t ai = static_cast<uint32_t>((dxt5Idx >> (pIdx * 3)) & 0x7u);
                            alpha = dxt5Alphas[ai];
                        }
                        const size_t di = static_cast<size_t>((gy * w + gx) * 4);
                        rgba[di + 0] = cr[ci];
                        rgba[di + 1] = cg[ci];
                        rgba[di + 2] = cb[ci];
                        rgba[di + 3] = alpha;
                    }
                }
            }
        }
    } else if (pfFlags & 0x40u) { // DDPF_RGB
        const size_t stride = (bpp == 16) ? 2u : (bpp == 32 ? 4u : 0u);
        if (stride == 0 || srcBytes < static_cast<size_t>(w * h) * stride) return false;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const size_t si = static_cast<size_t>(y * w + x) * stride;
                const uint32_t pix = (stride == 2)
                    ? static_cast<uint32_t>(*reinterpret_cast<const uint16_t*>(src + si))
                    : *reinterpret_cast<const uint32_t*>(src + si);
                const size_t di = static_cast<size_t>((y * w + x) * 4);
                rgba[di + 0] = ExtractMaskedChannel(pix, rMask ? rMask : 0xFF0000u);
                rgba[di + 1] = ExtractMaskedChannel(pix, gMask ? gMask : 0x00FF00u);
                rgba[di + 2] = ExtractMaskedChannel(pix, bMask ? bMask : 0x0000FFu);
                rgba[di + 3] = (pfFlags & 0x1u) ? ExtractMaskedChannel(pix, aMask) : 255u;
            }
        }
    } else {
        return false;
    }

    int rw = w, rh = h;
    if (cropTransparent) {
        CropRgbaToAlphaBounds(rgba, rw, rh);
    }
    outRgba = std::move(rgba);
    outW = rw;
    outH = rh;
    return true;
}

HBITMAP DecodeDdsToBitmap(const std::vector<uint8_t>& dds, bool cropTransparent = false) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!DecodeDdsToRgba(dds, rgba, w, h, cropTransparent)) return nullptr;
    return CreatePremulBitmapFromRgba(rgba, w, h);
}

bool EncodeRgbaToPng(const std::vector<uint8_t>& rgba, int w, int h, std::vector<uint8_t>& outPng) {
    outPng.clear();
    if (w <= 0 || h <= 0 || rgba.size() < static_cast<size_t>(w * h * 4)) return false;
    size_t pngLen = 0;
    void* pngMem = tdefl_write_image_to_png_file_in_memory_ex(rgba.data(), w, h, 4, &pngLen, 1, MZ_FALSE);
    if (!pngMem || pngLen == 0) {
        if (pngMem) mz_free(pngMem);
        return false;
    }
    outPng.assign(static_cast<const uint8_t*>(pngMem), static_cast<const uint8_t*>(pngMem) + pngLen);
    mz_free(pngMem);
    return true;
}

bool DecodeDdsToPng(const std::vector<uint8_t>& dds, std::vector<uint8_t>& outPng, bool cropTransparent = false) {
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!DecodeDdsToRgba(dds, rgba, w, h, cropTransparent)) return false;
    return EncodeRgbaToPng(rgba, w, h, outPng);
}

bool CropRgbaRect(const std::vector<uint8_t>& src,
                  int srcW,
                  int srcH,
                  int x,
                  int y,
                  int cw,
                  int ch,
                  std::vector<uint8_t>& outRgba) {
    outRgba.clear();
    if (x < 0 || y < 0 || cw <= 0 || ch <= 0 || x + cw > srcW || y + ch > srcH) {
        return false;
    }
    if (src.size() < static_cast<size_t>(srcW * srcH * 4)) return false;
    outRgba.resize(static_cast<size_t>(cw * ch * 4), 0);
    for (int row = 0; row < ch; ++row) {
        std::memcpy(
            outRgba.data() + static_cast<size_t>(row * cw * 4),
            src.data() + static_cast<size_t>(((y + row) * srcW + x) * 4),
            static_cast<size_t>(cw * 4));
    }
    return true;
}

void TintRgbaMultiply(std::vector<uint8_t>& rgba, uint8_t tr, uint8_t tg, uint8_t tb) {
    const size_t n = rgba.size() / 4;
    for (size_t i = 0; i < n; ++i) {
        const size_t o = i * 4;
        rgba[o + 0] = static_cast<uint8_t>((static_cast<uint32_t>(rgba[o + 0]) * tr) / 255u);
        rgba[o + 1] = static_cast<uint8_t>((static_cast<uint32_t>(rgba[o + 1]) * tg) / 255u);
        rgba[o + 2] = static_cast<uint8_t>((static_cast<uint32_t>(rgba[o + 2]) * tb) / 255u);
    }
}

const std::vector<uint8_t>* DecodeCropToCachedPng(const std::string& cacheKey,
                                                  const std::string& zipPath,
                                                  int x,
                                                  int y,
                                                  int cw,
                                                  int ch,
                                                  bool applyTint = false,
                                                  uint8_t tr = 255,
                                                  uint8_t tg = 255,
                                                  uint8_t tb = 255) {
    if (!g_zipOpen) return nullptr;
    auto cit = g_pngCache.find(cacheKey);
    if (cit != g_pngCache.end()) {
        return cit->second.empty() ? nullptr : &cit->second;
    }

    std::vector<uint8_t> ddsBytes;
    std::vector<uint8_t> pngBytes;
    if (ReadZipEntry(zipPath, ddsBytes)) {
        std::vector<uint8_t> rgba;
        int w = 0, h = 0;
        if (DecodeDdsToRgba(ddsBytes, rgba, w, h, false)) {
            if (cw > 0 && ch > 0) {
                std::vector<uint8_t> cropped;
                if (CropRgbaRect(rgba, w, h, x, y, cw, ch, cropped)) {
                    if (applyTint) TintRgbaMultiply(cropped, tr, tg, tb);
                    EncodeRgbaToPng(cropped, cw, ch, pngBytes);
                }
            } else {
                if (applyTint) TintRgbaMultiply(rgba, tr, tg, tb);
                EncodeRgbaToPng(rgba, w, h, pngBytes);
            }
        }
    }
    auto [insIt, ok] = g_pngCache.emplace(cacheKey, std::move(pngBytes));
    (void)ok;
    return insIt->second.empty() ? nullptr : &insIt->second;
}

const BlueprintMeta* GetOrLoadBlueprintMeta(const char* hullXmlName) {
    if (!g_zipOpen || !hullXmlName || !hullXmlName[0]) return nullptr;
    const std::string key = ToLowerAscii(hullXmlName);
    auto bit = g_blueprintCache.find(key);
    if (bit != g_blueprintCache.end()) {
        return bit->second.sheetName.empty() ? nullptr : &bit->second;
    }

    BlueprintMeta emptyMeta{};
    auto hit = g_hullMeta.find(key);
    if (hit == g_hullMeta.end() || hit->second.mappingName.empty()) {
        g_blueprintCache[key] = emptyMeta;
        return nullptr;
    }

    const std::string iniPath = "data/texture/interface/carcass/slots/" + hit->second.mappingName + ".ini";
    std::vector<uint8_t> bytes;
    if (!ReadZipEntry(iniPath, bytes)) {
        g_blueprintCache[key] = emptyMeta;
        return nullptr;
    }

    BlueprintMeta meta{};
    const std::string raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::istringstream iss(raw);
    std::string line;
    std::string section;
    BlueprintSlot curSlot{};
    bool inSlot = false;
    std::unordered_map<std::string, int> catCounters;

    auto flushSlot = [&]() {
        if (!inSlot || curSlot.type.empty()) return;
        curSlot.catIndex = catCounters[curSlot.type]++;
        meta.slots.push_back(curSlot);
        curSlot = BlueprintSlot{};
        inSlot = false;
    };

    while (std::getline(iss, line)) {
        const std::string tr = TrimAscii(line);
        if (tr.empty() || tr[0] == ';' || tr[0] == '#') continue;
        if (tr.front() == '[' && tr.back() == ']') {
            flushSlot();
            section = ToLowerAscii(tr.substr(1, tr.size() - 2));
            if (section.compare(0, 4, "slot") == 0) {
                inSlot = true;
                curSlot = BlueprintSlot{};
            }
            continue;
        }
        const size_t eq = tr.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = ToLowerAscii(TrimAscii(tr.substr(0, eq)));
        const std::string v = TrimAscii(tr.substr(eq + 1));

        if (section == "image") {
            if (k == "name") meta.sheetName = ToLowerAscii(v);
            else if (k == "index") meta.sheetIndex = std::atoi(v.c_str());
        } else if (inSlot) {
            if (k == "type") {
                curSlot.type = v;
            } else if (k == "image_coord") {
                int ix = 0, iy = 0;
                if (std::sscanf(v.c_str(), "%d %d", &ix, &iy) == 2) {
                    curSlot.x = ix;
                    curSlot.y = iy;
                }
            } else if (k == "text_aligment" || k == "text_alignment") {
                curSlot.alignRight = (ToLowerAscii(v).find("right") != std::string::npos);
            }
        }
    }
    flushSlot();

    auto [insIt, ok] = g_blueprintCache.emplace(key, std::move(meta));
    (void)ok;
    return insIt->second.sheetName.empty() ? nullptr : &insIt->second;
}

const std::vector<uint8_t>* GetCachedIconPng(const char* category,
                                             const char* xmlName,
                                             const std::unordered_map<std::string, XmlAssetMeta>& metaMap) {
    if (!g_zipOpen || !xmlName || !xmlName[0]) return nullptr;
    const std::string key = ToLowerAscii(xmlName);
    const std::string cacheKey = std::string(category) + "|" + key;
    auto cit = g_pngCache.find(cacheKey);
    if (cit != g_pngCache.end()) {
        return cit->second.empty() ? nullptr : &cit->second;
    }

    auto mit = metaMap.find(key);
    if (mit == metaMap.end() || mit->second.imageBase.empty()) {
        g_pngCache[cacheKey] = {};
        return nullptr;
    }

    const std::string ddsLookup = std::string(category) + "|" + mit->second.imageBase;
    auto dit = g_ddsByCatAndBase.find(ddsLookup);
    if (dit == g_ddsByCatAndBase.end()) {
        g_pngCache[cacheKey] = {};
        return nullptr;
    }

    std::vector<uint8_t> ddsBytes;
    std::vector<uint8_t> pngBytes;
    if (ReadZipEntry(dit->second, ddsBytes)) {
        DecodeDdsToPng(ddsBytes, pngBytes, false);
    }
    auto [insIt, ok] = g_pngCache.emplace(cacheKey, std::move(pngBytes));
    (void)ok;
    return insIt->second.empty() ? nullptr : &insIt->second;
}

HBITMAP GetCachedIcon(const char* category,
                      const char* xmlName,
                      const std::unordered_map<std::string, XmlAssetMeta>& metaMap) {
    if (!g_zipOpen || !xmlName || !xmlName[0]) return nullptr;
    const std::string key = ToLowerAscii(xmlName);
    const std::string cacheKey = std::string(category) + "|" + key;
    auto cit = g_bmpCache.find(cacheKey);
    if (cit != g_bmpCache.end()) return cit->second;

    auto mit = metaMap.find(key);
    if (mit == metaMap.end() || mit->second.imageBase.empty()) {
        g_bmpCache[cacheKey] = nullptr;
        return nullptr;
    }

    const std::string ddsLookup = std::string(category) + "|" + mit->second.imageBase;
    auto dit = g_ddsByCatAndBase.find(ddsLookup);
    if (dit == g_ddsByCatAndBase.end()) {
        g_bmpCache[cacheKey] = nullptr;
        return nullptr;
    }

    std::vector<uint8_t> ddsBytes;
    HBITMAP bmp = ReadZipEntry(dit->second, ddsBytes) ? DecodeDdsToBitmap(ddsBytes, false) : nullptr;
    g_bmpCache[cacheKey] = bmp;
    return bmp;
}

std::wstring ResolveMetaName(const char* xmlName,
                             const char* fallbackDisplay,
                             const std::unordered_map<std::string, XmlAssetMeta>& metaMap,
                             bool useGameLoc) {
    if (useGameLoc && xmlName && xmlName[0]) {
        auto mit = metaMap.find(ToLowerAscii(xmlName));
        if (mit != metaMap.end() && !mit->second.locKey.empty()) {
            auto lit = g_gameLocStrings.find(mit->second.locKey);
            if (lit != g_gameLocStrings.end() && !lit->second.empty()) {
                return lit->second;
            }
        }
    }
    return Utf8ToWide(fallbackDisplay ? fallbackDisplay : "");
}

} // namespace

bool GameAssets::Init(const std::string& gameExePath) {
    Shutdown();

    std::string dir = gameExePath;
    const size_t slash = dir.find_last_of("\\/");
    if (slash == std::string::npos) return false;
    dir = dir.substr(0, slash + 1);
    g_dataRootDir = dir + "DATA\\";

    const std::string datPath = g_dataRootDir + "Data.dat";
    if (!mz_zip_reader_init_file(&g_zip, datPath.c_str(), 0)) {
        MP_LOG_ERROR("[ASSETS] Failed to open %s", datPath.c_str());
        return false;
    }
    g_zipOpen = true;

    const mz_uint numFiles = mz_zip_reader_get_num_files(&g_zip);
    for (mz_uint i = 0; i < numFiles; ++i) {
        char fname[512] = {};
        mz_zip_reader_get_filename(&g_zip, i, fname, sizeof(fname));
        const std::string lower = NormalizeSlash(fname);
        g_zipIndexByLowerPath[lower] = i;

        // Index Data/TEXTURE/Interface/{Carcass,Pilot,Module}/128/<base>.dds
        auto checkCat = [&](const char* prefix, const char* cat) {
            const size_t pLen = std::strlen(prefix);
            if (lower.size() > pLen + 4 &&
                lower.compare(0, pLen, prefix) == 0 &&
                lower.compare(lower.size() - 4, 4, ".dds") == 0) {
                const std::string base = lower.substr(pLen, lower.size() - pLen - 4);
                g_ddsByCatAndBase[std::string(cat) + "|" + base] = lower;
            }
        };
        checkCat("data/texture/interface/carcass/128/", "carcass");
        checkCat("data/texture/interface/pilot/128/",   "pilot");
        checkCat("data/texture/interface/module/128/",  "module");
    }

    std::vector<uint8_t> buf;
    if (ReadZipEntry("data/game/carcasses.xml", buf)) {
        ParseSimpleXmlMeta(buf, "short_name", "flat_image", g_hullMeta);
    }
    if (ReadZipEntry("data/game/pilots.xml", buf)) {
        ParseSimpleXmlMeta(buf, "callsign", "face_texture", g_pilotMeta);
    }
    if (ReadZipEntry("data/game/modules.xml", buf)) {
        ParseSimpleXmlMeta(buf, "short_name", "flat_image", g_moduleMeta);
    }

    MP_LOG_INFO("[ASSETS] Data.dat loaded (%u entries, %zu hulls, %zu pilots, %zu modules)",
                static_cast<unsigned>(numFiles),
                g_hullMeta.size(), g_pilotMeta.size(), g_moduleMeta.size());
    return true;
}

void GameAssets::LoadGameLocale(const std::string& locFolderName) {
    g_gameLocStrings.clear();
    g_loadedLocFolder = locFolderName.empty() ? "Polish" : locFolderName;

    const std::string folderLower = ToLowerAscii(g_loadedLocFolder);
    static constexpr const char* kLocFiles[] = {
        "m_carcasses.loc",
        "m_modules.loc",
        "m_bs_modules.loc",
        "m_pilots.loc",
    };

    std::vector<uint8_t> buf;
    for (const char* lf : kLocFiles) {
        const std::string diskPath = g_dataRootDir + "LocData\\" + g_loadedLocFolder + "\\" + lf;
        const std::string zipPath  = "data/locdata/" + folderLower + "/" + lf;
        if (ReadDiskFile(diskPath, buf) || ReadZipEntry(zipPath, buf)) {
            ParseLocFile(buf);
        }
    }

    // Fallback to Polish loc inside Data.dat only if requested folder had none
    if (g_gameLocStrings.empty() && folderLower != "polish") {
        // Keep empty intentionally so English displays English displayName cleanly
    }

    if (g_logoBmp) {
        DeleteObject(g_logoBmp);
        g_logoBmp = nullptr;
    }
    g_logoPng.clear();
    std::string logoPath = g_dataRootDir + "LocData\\" + g_loadedLocFolder + "\\Data\\Texture\\GUI\\swlogo.dds";
    if (!ReadDiskFile(logoPath, buf)) {
        logoPath = g_dataRootDir + "LocData\\English\\Data\\Texture\\GUI\\swlogo.dds";
        ReadDiskFile(logoPath, buf);
    }
    if (!buf.empty()) {
        g_logoBmp = DecodeDdsToBitmap(buf, true);
        DecodeDdsToPng(buf, g_logoPng, true);
    }

    MP_LOG_INFO("[ASSETS] Game locale '%s': %zu localized entries, logo=%s",
                g_loadedLocFolder.c_str(), g_gameLocStrings.size(), g_logoBmp ? "OK" : "NONE");
}

void GameAssets::Shutdown() {
    for (auto& [k, bmp] : g_bmpCache) {
        (void)k;
        if (bmp) DeleteObject(bmp);
    }
    g_bmpCache.clear();
    g_pngCache.clear();
    g_blueprintCache.clear();
    g_audioCache.clear();
    g_logoPng.clear();
    if (g_logoBmp) {
        DeleteObject(g_logoBmp);
        g_logoBmp = nullptr;
    }
    if (g_zipOpen) {
        mz_zip_reader_end(&g_zip);
        g_zipOpen = false;
    }
    g_zipIndexByLowerPath.clear();
    g_ddsByCatAndBase.clear();
    g_hullMeta.clear();
    g_pilotMeta.clear();
    g_moduleMeta.clear();
    g_gameLocStrings.clear();
}

bool GameAssets::HasPolishLocOnDisk() {
    if (g_dataRootDir.empty()) return false;
    const std::string p = g_dataRootDir + "LocData\\Polish";
    const DWORD attrs = GetFileAttributesA(p.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && (attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool GameAssets::IsDataLoaded() {
    return g_zipOpen;
}

std::wstring GameAssets::ResolveBaseHullName(bool useGameLoc) {
    return ResolveMetaName("Mothership", "Mothership", g_hullMeta, useGameLoc);
}

std::wstring GameAssets::ResolveHullName(const HullSpec& spec, bool useGameLoc) {
    return ResolveMetaName(spec.xmlName, spec.displayName, g_hullMeta, useGameLoc);
}

std::wstring GameAssets::ResolvePilotName(const PilotSpec& spec, bool useGameLoc) {
    return ResolveMetaName(spec.xmlName, spec.displayName, g_pilotMeta, useGameLoc);
}

std::wstring GameAssets::ResolveModuleName(const ModuleSpec& spec, bool useGameLoc) {
    if (!spec.xmlName || !spec.xmlName[0]) {
        return Localization::Tr("lbl.empty_item", L"[Empty]");
    }
    return ResolveMetaName(spec.xmlName, spec.displayName, g_moduleMeta, useGameLoc);
}

HBITMAP GameAssets::GetHullBitmap(const char* hullXmlName) {
    return GetCachedIcon("carcass", hullXmlName, g_hullMeta);
}

HBITMAP GameAssets::GetPilotBitmap(const char* pilotXmlName) {
    return GetCachedIcon("pilot", pilotXmlName, g_pilotMeta);
}

HBITMAP GameAssets::GetModuleBitmap(const char* moduleXmlName) {
    return GetCachedIcon("module", moduleXmlName, g_moduleMeta);
}

HBITMAP GameAssets::GetLogoBitmap() {
    return g_logoBmp;
}

const std::vector<uint8_t>* GameAssets::GetHullPng(const char* hullXmlName) {
    if (hullXmlName && hullXmlName[0]) {
        const std::string low = ToLowerAscii(hullXmlName);
        if (low.rfind("mothership_", 0) == 0 && low.size() > 11) {
            std::string pngName = "Mothership_" + low.substr(11) + ".png";
            if (const auto* v = LoadVariantPngCached("carcass|" + low, pngName.c_str())) {
                return v;
            }
        }
    }
    return GetCachedIconPng("carcass", hullXmlName, g_hullMeta);
}

const std::vector<uint8_t>* GameAssets::GetPilotPng(const char* pilotXmlName) {
    if (pilotXmlName && pilotXmlName[0]) {
        const std::string low = ToLowerAscii(pilotXmlName);
        if (low.size() > 5 && low.compare(0, 3, "mp_") == 0 && low.compare(low.size() - 2, 2, "_b") == 0) {
            std::string base = low.substr(3, low.size() - 5);
            if (!base.empty() && base[0] >= 'a' && base[0] <= 'z') {
                base[0] = static_cast<char>(base[0] - 'a' + 'A');
            }
            if (const auto* v = LoadVariantPngCached("pilot|" + low, base + "_b.png")) {
                return v;
            }
        }
    }
    return GetCachedIconPng("pilot", pilotXmlName, g_pilotMeta);
}

const std::vector<uint8_t>* GameAssets::GetModulePng(const char* moduleXmlName) {
    return GetCachedIconPng("module", moduleXmlName, g_moduleMeta);
}

const std::vector<uint8_t>* GameAssets::GetLogoPng() {
    return g_logoPng.empty() ? nullptr : &g_logoPng;
}

const std::vector<uint8_t>* GameAssets::GetBackgroundPng(int index) {
    const int safeIdx = std::clamp(index, 0, 5);
    char cacheKey[32] = {};
    std::snprintf(cacheKey, sizeof(cacheKey), "bgcrop|%d", safeIdx);
    char zipPath[64] = {};
    std::snprintf(zipPath, sizeof(zipPath), "data/texture/gui/bg-fon%02d.dds", safeIdx);
    // Star Wolves 800x600 UI backdrop artwork occupies (0,0,800,600) in the 1024x1024 texture
    return DecodeCropToCachedPng(cacheKey, zipPath, 0, 0, 800, 600);
}

const std::vector<uint8_t>* GameAssets::GetUiSpritePng(const char* spriteId) {
    if (!g_zipOpen || !spriteId || !spriteId[0]) return nullptr;
    const std::string id = ToLowerAscii(spriteId);
    const std::string cacheKey = "uispr|" + id;

    struct SpriteRect {
        const char* id;
        const char* zipPath;
        int x, y, w, h;
    };
    static constexpr SpriteRect kSprites[] = {
        { "bg-hangar",   "data/texture/gui/bg-fon02.dds",    0,   0, 800, 600 },
        { "bg-corridor", "data/texture/gui/bg-fon01.dds",    0,   0, 800, 600 },
        { "traces-vert", "data/texture/gui/bg-fon00.dds",  805,   0, 219, 620 },
        { "title-left",  "data/texture/gui/l-design.dds",    0,   0, 246,  31 },
        { "title-right", "data/texture/gui/l-design.dds",    0,  31, 241,  26 },
        { "btn-large",   "data/texture/gui/l-design2.dds",   0,   0, 217,  39 },
        { "btn-large-h", "data/texture/gui/l-design2.dds",   0,  40, 217,  39 },
        { "btn-small",   "data/texture/gui/l-design2.dds",   0,  82,  91,  40 },
        { "btn-small-h", "data/texture/gui/l-design2.dds",   0, 122,  91,  40 },
        { "btn-win",     "data/texture/gui/l-design.dds",    0,  57, 150,  40 },
        { "btn-win-h",   "data/texture/gui/l-design.dds",    0,  97, 150,  40 },
        { "btn-next",    "data/texture/gui/l-design.dds",  150,  57, 105,  40 },
        { "btn-next-h",  "data/texture/gui/l-design.dds",  150,  97, 105,  40 },
        { "win-frame",   "data/texture/gui/ingame-menu.dds", 0,   0, 200, 120 },
    };

    for (const auto& s : kSprites) {
        if (id == s.id) {
            return DecodeCropToCachedPng(cacheKey, s.zipPath, s.x, s.y, s.w, s.h);
        }
    }
    return nullptr;
}

const std::vector<uint8_t>* GameAssets::GetFramePng(const char* frameId) {
    if (!g_zipOpen || !frameId || !frameId[0]) return nullptr;
    const std::string id = ToLowerAscii(frameId);
    const std::string cacheKey = "fr82|" + id;

    // Exact cell rectangles from Data/TEXTURE/GUI/fr82.tuv & colors from Data/GUI/StandartColors.xml
    struct FrameSpec {
        const char* id;
        int x, y, w, h;
        uint8_t r, g, b;
    };
    static constexpr FrameSpec kFrames[] = {
        { "cargo",      2,   2, 82, 82, 0x40, 0xE0, 0xE0 }, // ColorCargo      FF40E0E0
        { "smallgun",  87,   2, 82, 82, 0xF0, 0xF0, 0x20 }, // ColorSmallGun   FFF0F020
        { "biggun",   172,   2, 82, 82, 0xFF, 0xC0, 0x40 }, // ColorBigGun     FFFFC040
        { "turret",     2,  87, 82, 82, 0xFF, 0xA0, 0x60 }, // ColorTurret     FFFFA060
        { "rocket",    87,  87, 82, 82, 0x80, 0xFF, 0x80 }, // ColorRocket     FF80FF80
        { "system",   172,  87, 82, 82, 0x40, 0xC0, 0xFF }, // ColorSystem     FF40C0FF
        { "basesystem", 2, 172, 82, 82, 0x60, 0xA0, 0xFF }, // ColorBaseSystem FF60A0FF
        { "fighter",   87, 172, 82, 82, 0xFF, 0xFF, 0xFF }, // ColorFighter    FFFFFFFF
        { "empty",      2,   2, 82, 82, 0x40, 0x80, 0x80 }, // IntFonPas       FF408080
    };

    for (const auto& f : kFrames) {
        if (id == f.id) {
            return DecodeCropToCachedPng(cacheKey, "data/texture/gui/fr82.dds",
                                         f.x, f.y, f.w, f.h,
                                         true, f.r, f.g, f.b);
        }
    }
    return nullptr;
}

const std::vector<uint8_t>* GameAssets::GetBlueprintPng(const char* hullXmlName) {
    const BlueprintMeta* meta = GetOrLoadBlueprintMeta(hullXmlName);
    if (!meta || meta->sheetName.empty()) return nullptr;
    const std::string key = ToLowerAscii(hullXmlName);
    const std::string cacheKey = "bp|" + key;
    const std::string zipPath = "data/texture/interface/carcass/slots/" + meta->sheetName + ".dds";
    const int col = meta->sheetIndex % 2;
    const int row = meta->sheetIndex / 2;
    return DecodeCropToCachedPng(cacheKey, zipPath, col * 512, row * 340, 512, 340);
}

std::vector<BlueprintSlot> GameAssets::GetHullBlueprintSlots(const char* hullXmlName) {
    const BlueprintMeta* meta = GetOrLoadBlueprintMeta(hullXmlName);
    return meta ? meta->slots : std::vector<BlueprintSlot>{};
}

const AudioAsset* GameAssets::GetAudioAsset(const char* audioId) {
    if (!g_zipOpen || !audioId || !audioId[0]) return nullptr;
    const std::string id = ToLowerAscii(audioId);
    auto cit = g_audioCache.find(id);
    if (cit != g_audioCache.end()) {
        return cit->second.bytes.empty() ? nullptr : &cit->second;
    }

    struct AudioMap {
        const char* id;
        const char* zipPath;
        const char* mime;
    };
    static constexpr AudioMap kAudio[] = {
        { "music_menu",     "data/music/menu.ogg",           "audio/ogg" },
        { "music_hangar",   "data/music/intermission1.ogg",  "audio/ogg" },
        { "music_ambient1", "data/music/ambient_1.ogg",      "audio/ogg" },
        { "music_ambient5", "data/music/ambient_5.ogg",      "audio/ogg" },
        { "sfx_hover",      "data/sound/gui/touch.wav",      "audio/wav" },
        { "sfx_click",      "data/sound/click.wav",          "audio/wav" },
        { "sfx_select",     "data/sound/gui/select.wav",     "audio/wav" },
        { "sfx_equip",      "data/sound/repair.wav",         "audio/wav" },
        { "sfx_connect",    "data/sound/gui/pm.wav",         "audio/wav" },
        { "sfx_chat",       "data/sound/ring.wav",           "audio/wav" },
        { "sfx_ready",      "data/sound/start_engine_2a.wav","audio/wav" },
        { "sfx_unready",    "data/sound/gui/pm1.wav",        "audio/wav" },
        { "sfx_launch",     "data/sound/s_ship_launcned.wav","audio/wav" },
        { "sfx_error",      "data/sound/gui/beep.wav",       "audio/wav" },
    };

    AudioAsset asset{};
    for (const auto& entry : kAudio) {
        if (id == entry.id) {
            if (ReadZipEntry(entry.zipPath, asset.bytes)) {
                asset.mimeType = entry.mime;
            }
            break;
        }
    }
    auto [insIt, ok] = g_audioCache.emplace(id, std::move(asset));
    (void)ok;
    return insIt->second.bytes.empty() ? nullptr : &insIt->second;
}

bool GameAssets::GetBitmapSize(HBITMAP bmp, int& outW, int& outH) {
    outW = 0;
    outH = 0;
    if (!bmp) return false;
    BITMAP bm{};
    if (GetObjectA(bmp, sizeof(bm), &bm) == 0) return false;
    outW = bm.bmWidth;
    outH = (bm.bmHeight < 0) ? -bm.bmHeight : bm.bmHeight;
    return outW > 0 && outH > 0;
}

void GameAssets::DrawBitmapAlpha(HDC dst, HBITMAP bmp, int dstX, int dstY, int dstW, int dstH) {
    if (!dst || !bmp || dstW <= 0 || dstH <= 0) return;
    int srcW = 0, srcH = 0;
    if (!GetBitmapSize(bmp, srcW, srcH)) return;

    HDC mem = CreateCompatibleDC(dst);
    if (!mem) return;
    HGDIOBJ old = SelectObject(mem, bmp);

    BLENDFUNCTION bf{};
    bf.BlendOp             = AC_SRC_OVER;
    bf.BlendFlags          = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat         = AC_SRC_ALPHA;
    AlphaBlend(dst, dstX, dstY, dstW, dstH, mem, 0, 0, srcW, srcH, bf);

    SelectObject(mem, old);
    DeleteDC(mem);
}

} // namespace swmp

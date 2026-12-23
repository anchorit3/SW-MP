#include "GuiKit.h"

#include "../core/Logger.h"
#include "../core/TextEncoding.h"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace swmp::gui {

namespace {

constexpr uintptr_t kGlobalRoot       = 0x006DA200;
constexpr uintptr_t kGetGuiManager    = 0x00418620;
constexpr uintptr_t kLoadScr          = 0x00464690;
constexpr uintptr_t kGetWindow        = 0x00463640;
constexpr uintptr_t kGetLoadFlags     = 0x004506A0;
constexpr uintptr_t kFindWidget       = 0x004669A0;
constexpr uintptr_t kStringCtor       = 0x0040A5C0;
constexpr uintptr_t kStringDtor       = 0x004035A0;
constexpr uintptr_t kStringAssign     = 0x0040A510;
constexpr uintptr_t kListGet          = 0x0053D440;
constexpr uintptr_t kMenuHover        = 0x004FE140;
constexpr uintptr_t kColorCtor        = 0x004075F0;
constexpr uintptr_t kColorHolderSet   = 0x0046C740;
constexpr uintptr_t kPointFromMessage = 0x00460FA0;
constexpr uintptr_t kPushScreen       = 0x004791B0;
constexpr uintptr_t kPopScreen        = 0x00479000;
constexpr uintptr_t kGetLocManager    = 0x00418670;
constexpr uintptr_t kLocKeyCtor       = 0x00451750;
constexpr uintptr_t kLocKeyDtor       = 0x00451770;
constexpr uintptr_t kLocMapFind       = 0x0046AD40;
constexpr uintptr_t kCopyColor        = 0x004075D0;
constexpr uintptr_t kTextSegment      = 0x0047C850;
constexpr uintptr_t kRefreshText      = 0x00475880;
constexpr uintptr_t kLoadTexture      = 0x0046F130;
constexpr uintptr_t kReadTextureFile  = 0x0046F860;
constexpr uintptr_t kGetPilotManager  = 0x0048F560;
constexpr uintptr_t kPilotTexture     = 0x004E9DC0;

constexpr size_t kScreenWindow       = 0x1C;
constexpr size_t kInterfaceScreens   = 0x8C;
constexpr size_t kStringChars        = 0x1C;
constexpr size_t kTextLength         = 0x174;
constexpr size_t kTextString         = 0x16C;
constexpr size_t kButtonLabel        = 0x16C;
constexpr size_t kPanelColorHolder   = 0x168;
constexpr size_t kMenuItems          = 0x178;
constexpr size_t kListCount          = 0x08;
constexpr size_t kListResult         = 0x0C;
constexpr size_t kClickHandler       = 0x7C;
constexpr size_t kHoverHandler       = 0x8C;
constexpr size_t kKeyInputEnabled    = 0x144;
constexpr size_t kEditCaret          = 0x27C;
constexpr size_t kLocMap             = 0x34;
constexpr size_t kLocMapEnd          = 0x3C;
constexpr size_t kLocValueChars      = 0x0C + kStringChars;
constexpr size_t kMouseMessagePoint  = 0x3C / 4;
constexpr size_t kTextureManager     = 0x2C;
constexpr size_t kTextFont           = 0x1A8;
constexpr size_t kTextFontColor      = 0x24;
constexpr size_t kTextSegments       = 0x190;
constexpr size_t kSegmentColor       = 0x40;
constexpr size_t kParent             = 0x58;
constexpr size_t kLeft               = 0x128;
constexpr size_t kTop                = 0x12C;

constexpr int kSlotAttachOwner = 0x20 / 4;
constexpr int kSlotSetVisible  = 0x2C / 4;
constexpr int kSlotSetTextureByName = 0x44 / 4;
constexpr int kSlotSetTexture  = 0x40 / 4;
constexpr int kSlotEnable      = 0x50 / 4;
constexpr int kSlotIsInside    = 0x7C / 4;

constexpr size_t kEngineStringSize = 0x100;

template <typename T>
T& Field(void* object, size_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

template <typename Function>
Function Native(uintptr_t address) {
    return reinterpret_cast<Function>(address);
}

template <typename Function>
Function Method(void* object, int slot) {
    return reinterpret_cast<Function>((*static_cast<void***>(object))[slot]);
}

using GetObjectFn = void*(__cdecl*)();
using StringCtorFn = void*(__thiscall*)(void*, const char*);
using StringDtorFn = void(__thiscall*)(void*);

void AssignText(void* widget, const char* text) {
    __try {
        alignas(16) uint8_t value[kEngineStringSize] = {};
        Native<StringCtorFn>(kStringCtor)(value, text);
        Native<void*(__thiscall*)(void*, const void*)>(kStringAssign)(&Field<uint8_t>(widget, kTextString), value);
        Native<StringDtorFn>(kStringDtor)(value);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void CopyChars(void* object, size_t charsOffset, char* out, size_t capacity) {
    __try {
        const char* text = Field<const char*>(object, charsOffset);
        if (text) std::strncpy(out, text, capacity - 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
    }
}

bool LookUpLocalizedChars(const char* upperKey, char* out, size_t capacity) {
    __try {
        void* manager = Native<GetObjectFn>(kGetLocManager)();
        if (!manager) return false;
        alignas(16) uint8_t text[kEngineStringSize] = {};
        void* key = nullptr;
        void* found = nullptr;
        Native<StringCtorFn>(kStringCtor)(text, upperKey);
        Native<void*(__thiscall*)(void*, const void*)>(kLocKeyCtor)(&key, text);
        Native<void**(__thiscall*)(void*, void**, const void*)>(kLocMapFind)(&Field<uint8_t>(manager, kLocMap), &found, &key);
        Native<void(__thiscall*)(void*)>(kLocKeyDtor)(&key);
        Native<StringDtorFn>(kStringDtor)(text);
        if (!found || found == Field<void*>(manager, kLocMapEnd)) return false;
        const char* chars = Field<const char*>(found, kLocValueChars);
        if (!chars) return false;
        std::strncpy(out, chars, capacity - 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}

bool LoadTextures(const char* path) {
    __try {
        void* textures = Field<void*>(Native<GetObjectFn>(kGetGuiManager)(), kTextureManager);
        return Native<int(__thiscall*)(void*, const char*)>(kReadTextureFile)(textures, path) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* LoadWindow(void* screen, const char* scrPath, const char* windowName) {
    __try {
        alignas(16) uint8_t name[kEngineStringSize] = {};
        void* manager = Native<GetObjectFn>(kGetGuiManager)();
        if (!manager) return nullptr;
        void* flags = Native<GetObjectFn>(kGetLoadFlags)();
        Native<StringCtorFn>(kStringCtor)(name, windowName);
        const int loaded = Native<int(__thiscall*)(void*, const char*, void*, void*, void*)>(kLoadScr)(
            manager, scrPath, screen, name, flags);
        void* window = loaded ? Native<void*(__thiscall*)(void*, void*)>(kGetWindow)(manager, name) : nullptr;
        Native<StringDtorFn>(kStringDtor)(name);
        if (!window) return nullptr;
        Field<void*>(screen, kScreenWindow) = window;
        Method<void(__thiscall*)(void*, void*)>(window, kSlotAttachOwner)(window, screen);
        return window;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* FindWidget(void* window, const char* name) {
    __try {
        return Native<void*(__thiscall*)(void*, const char*, int)>(kFindWidget)(window, name, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void SetText(void* textWidget, const std::string& utf8) {
    std::string text = utf8;
    std::replace(text.begin(), text.end(), '|', '/');
    SetLines(textWidget, text);
}

void SetLines(void* textWidget, const std::string& utf8) {
    if (!textWidget) return;
    const std::string text = Utf8ToCp1250(utf8);
    AssignText(textWidget, text.empty() ? " " : text.c_str());
}

std::string GetText(void* textWidget) {
    char buffer[128] = {};
    if (textWidget) CopyChars(textWidget, kTextString + kStringChars, buffer, sizeof(buffer));
    return Cp1250ToUtf8(buffer);
}

void SetVisible(void* widget, bool visible) {
    if (!widget) return;
    __try {
        Method<void(__thiscall*)(void*, int)>(widget, kSlotSetVisible)(widget, visible);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SetEnabled(void* widget, bool enabled) {
    if (!widget) return;
    __try {
        Method<void(__thiscall*)(void*, int)>(widget, kSlotEnable)(widget, enabled);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SetKeyboardFocus(void* edit, bool focused) {
    if (!edit) return;
    __try {
        Field<int32_t>(edit, kKeyInputEnabled) = focused;
        if (focused) Field<int32_t>(edit, kEditCaret) = (std::max)(0, Field<int32_t>(edit, kTextLength) - 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SetPanelColor(void* panel, uint32_t argb) {
    if (!panel) return;
    __try {
        alignas(16) uint8_t color[32] = {};
        Native<void*(__thiscall*)(void*, uint32_t)>(kColorCtor)(color, argb);
        void* holder = Field<void*>(panel, kPanelColorHolder);
        if (holder) Native<void(__thiscall*)(void*, const void*)>(kColorHolderSet)(holder, color);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SetTextColor(void* textWidget, uint32_t argb) {
    if (!textWidget) return;
    __try {
        alignas(16) uint8_t color[32] = {};
        Native<void*(__thiscall*)(void*, uint32_t)>(kColorCtor)(color, argb);
        const auto copyColor = Native<void*(__thiscall*)(void*, const void*)>(kCopyColor);
        copyColor(Field<uint8_t*>(textWidget, kTextFont) + kTextFontColor, color);
        if (!Field<int32_t>(textWidget, kTextSegments)) return;
        void* segment = Native<void*(__thiscall*)(void*, int)>(kTextSegment)(textWidget, 0);
        if (!segment) return;
        copyColor(&Field<uint8_t>(segment, kSegmentColor), color);
        Native<void(__thiscall*)(void*)>(kRefreshText)(textWidget);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SetFrame(void* panel, const char* textureName) {
    if (!panel) return;
    __try {
        alignas(16) uint8_t name[kEngineStringSize] = {};
        Native<StringCtorFn>(kStringCtor)(name, textureName);
        Method<void(__thiscall*)(void*, const void*, int)>(panel, kSlotSetTextureByName)(panel, name, 0);
        Native<StringDtorFn>(kStringDtor)(name);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        MP_LOG_ERROR("[LOBBY] Could not set frame %s", textureName);
    }
}

void SetPosition(void* widget, int left, int top) {
    if (!widget) return;
    __try {
        Field<int32_t>(widget, kLeft) = left;
        Field<int32_t>(widget, kTop) = top;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

Point CursorOf(const uint32_t* mouseMessage) {
    __try {
        alignas(16) int point[4] = {};
        Native<void*(__thiscall*)(void*, uint32_t)>(kPointFromMessage)(point, mouseMessage[kMouseMessagePoint]);
        return {point[0], point[1]};
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

bool Contains(void* widget, Point point) {
    if (!widget) return false;
    __try {
        return Method<int(__thiscall*)(void*, int, int)>(widget, kSlotIsInside)(widget, point.x, point.y) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

Point PositionWithin(void* widget, void* ancestor) {
    Point position;
    __try {
        for (void* current = widget; current && current != ancestor; current = Field<void*>(current, kParent)) {
            position.x += Field<int32_t>(current, kLeft);
            position.y += Field<int32_t>(current, kTop);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return position;
}

int ItemCount(void* menu) {
    if (!menu) return 0;
    __try {
        return Field<int32_t>(menu, kMenuItems + kListCount);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void* ItemAt(void* menu, int index) {
    if (index >= ItemCount(menu)) return nullptr;
    __try {
        void* list = &Field<uint8_t>(menu, kMenuItems);
        Native<void*(__thiscall*)(void*, int)>(kListGet)(list, index);
        void** slot = Field<void**>(list, kListResult);
        return slot ? *slot : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* ItemLabel(void* item) {
    if (!item) return nullptr;
    __try {
        return Field<void*>(item, kButtonLabel);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void SetClickHandler(void* item, ClickHandler handler) {
    if (!item) return;
    __try {
        if (handler) Field<ClickHandler>(item, kClickHandler) = handler;
        Field<uintptr_t>(item, kHoverHandler) = kMenuHover;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

namespace {

void* ScreenStack() {
    void* root = *reinterpret_cast<void**>(kGlobalRoot);
    void* gameInterface = root ? Field<void*>(root, 4) : nullptr;
    return gameInterface ? &Field<uint8_t>(gameInterface, kInterfaceScreens) : nullptr;
}

}

void OpenScreen(int32_t screenId) {
    __try {
        if (void* stack = ScreenStack()) Native<void(__thiscall*)(void*, int32_t, int32_t)>(kPushScreen)(stack, screenId, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        MP_LOG_ERROR("[LOBBY] Could not open screen 0x%X", screenId);
    }
}

void CloseTopScreen() {
    __try {
        if (void* stack = ScreenStack()) Native<int(__thiscall*)(void*, int32_t)>(kPopScreen)(stack, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        MP_LOG_ERROR("[LOBBY] Could not close the top screen");
    }
}

int32_t TopScreenId() {
    __try {
        void* stack = ScreenStack();
        if (!stack) return -1;
        void* topNode = Field<void*>(stack, 0x04);
        if (!topNode) return -1;
        void* screen = *static_cast<void**>(topNode);
        if (!screen) return -1;
        return Field<int32_t>(screen, 0x24);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

std::string Localize(const std::string& key) {
    std::string upper = key;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    char buffer[2048] = {};
    return LookUpLocalizedChars(upper.c_str(), buffer, sizeof(buffer)) ? Cp1250ToUtf8(buffer) : std::string();
}

namespace {

bool ShowTextureFile(void* panel, const char* image, const char* coordinates, int index) {
    __try {
        void* textures = Field<void*>(Native<GetObjectFn>(kGetGuiManager)(), kTextureManager);
        int32_t size[2] = {};
        void* unused = nullptr;
        void* texture = Native<void*(__thiscall*)(void*, const char*, const char*, int32_t*, int, int, void**)>(kLoadTexture)(
            textures, image, coordinates, size, 0, index, &unused);
        Method<void(__thiscall*)(void*, void*)>(panel, kSlotSetTexture)(panel, texture);
        return texture != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ShowPilotTexture(void* panel, const char* pilotXml) {
    __try {
        int32_t largeIcon = 2;
        void* pilots = Native<GetObjectFn>(kGetPilotManager)();
        void* texture = pilots ? Native<void*(__thiscall*)(void*, const char*, int32_t*)>(kPilotTexture)(pilots, pilotXml, &largeIcon)
                               : nullptr;
        Method<void(__thiscall*)(void*, void*)>(panel, kSlotSetTexture)(panel, texture);
        return texture != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ShowArt(void* panel, Art art, const std::string& name, int index) {
    constexpr const char* kSquare = "INTERFACE\\image_128.tuv";
    switch (art) {
    case Art::Pilot:
        return ShowPilotTexture(panel, name.c_str());
    case Art::Module:
        return ShowTextureFile(panel, ("INTERFACE\\MODULE\\128\\" + name + ".dds").c_str(), kSquare, 0);
    case Art::Ship:
        return ShowTextureFile(panel, ("INTERFACE\\CARCASS\\128\\" + name + ".dds").c_str(), kSquare, 0);
    case Art::Mission:
        return ShowTextureFile(panel, ("INTERFACE\\MISSIONS\\128\\" + name + ".dds").c_str(), kSquare, 0);
    case Art::Schematic:
        return ShowTextureFile(panel, ("INTERFACE\\CARCASS\\SLOTS\\" + name + ".dds").c_str(),
                               "INTERFACE\\CARCASS\\SLOTS\\ships.tuv", index);
    }
    return false;
}

}

void Picture::Bind(void* panel) {
    panel_ = panel;
    known_ = false;
}

void Picture::Show(Art art, const std::string& name, int index) {
    if (name.empty()) {
        Clear();
        return;
    }
    const std::string key = std::to_string(static_cast<int>(art)) + ":" + name + ":" + std::to_string(index);
    if (known_ && shown_ == key) return;
    known_ = true;
    shown_ = key;
    if (!panel_) return;
    const bool loaded = ShowArt(panel_, art, name, index);
    if (!loaded) MP_LOG_ERROR("[LOBBY] No picture for %s", key.c_str());
    gui::SetVisible(panel_, loaded);
}

void Picture::Clear() {
    if (known_ && shown_.empty()) return;
    known_ = true;
    shown_.clear();
    gui::SetVisible(panel_, false);
}

void Visibility::Bind(void* widget) {
    widget_ = widget;
    visible_ = -1;
}

void Visibility::Set(bool visible) {
    if (visible_ == static_cast<int>(visible)) return;
    gui::SetVisible(widget_, visible);
    visible_ = visible;
}

void TextSlot::Bind(void* textWidget) {
    widget_ = textWidget;
    known_ = false;
    color_ = 0;
}

void TextSlot::Set(const std::string& utf8, uint32_t argb) {
    const bool recolor = argb != 0 && argb != color_;
    if (recolor) SetTextColor(widget_, argb);
    if (recolor) color_ = argb;
    if (known_ && shown_ == utf8 && !recolor) return;
    SetLines(widget_, utf8);
    shown_ = utf8;
    known_ = true;
}

void Button::Bind(void* button, ClickHandler handler) {
    button_ = button;
    caption_.Bind(ItemLabel(button));
    visibility_.Bind(button);
    enabled_ = -1;
    SetClickHandler(button, handler);
}

void Button::SetCaption(const std::string& utf8) {
    caption_.Set(utf8);
}

void Button::SetEnabled(bool enabled) {
    if (enabled_ == static_cast<int>(enabled)) return;
    gui::SetEnabled(button_, enabled);
    enabled_ = enabled;
}

void Button::SetVisible(bool visible) {
    visibility_.Set(visible);
}

}

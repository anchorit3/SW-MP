#pragma once

#include <cstdint>
#include <string>

namespace swmp::gui {

using ClickHandler = void(__cdecl*)(void* ownerScreen);

void* LoadWindow(void* screen, const char* scrPath, const char* windowName);
void* FindWidget(void* window, const char* name);

void SetText(void* textWidget, const std::string& utf8);
std::string GetText(void* textWidget);
void SetVisible(void* widget, bool visible);
void SetEnabled(void* widget, bool enabled);
void SetKeyboardFocus(void* edit, bool focused);
void SetPanelColor(void* panel, uint32_t argb);
bool IsMouseInside(void* widget, const uint32_t* mouseMessage);

int   ItemCount(void* menu);
void* ItemAt(void* menu, int index);
void* ItemLabel(void* item);
void  SetClickHandler(void* item, ClickHandler handler);

void OpenScreen(int32_t screenId);
void CloseTopScreen();
std::string Localize(const std::string& key);

class TextSlot {
public:
    void Bind(void* textWidget);
    void Set(const std::string& utf8);

private:
    void*       widget_ = nullptr;
    std::string shown_;
    bool        known_ = false;
};

class MenuItem {
public:
    void Bind(void* menu, int index, ClickHandler handler);
    void SetCaption(const std::string& utf8);
    void SetEnabled(bool enabled);
    void SetVisible(bool visible);

private:
    void*    item_ = nullptr;
    TextSlot caption_;
    int      enabled_ = -1;
    int      visible_ = -1;
};

}

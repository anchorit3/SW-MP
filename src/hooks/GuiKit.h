#pragma once

#include <cstdint>
#include <string>

namespace swmp::gui {

struct Point {
    int x = 0;
    int y = 0;
};

using ClickHandler = void(__cdecl*)(void* ownerScreen);

bool LoadTextures(const char* path);
void* LoadWindow(void* screen, const char* scrPath, const char* windowName);
void* FindWidget(void* window, const char* name);

void SetText(void* textWidget, const std::string& utf8);
void SetLines(void* textWidget, const std::string& utf8);
std::string GetText(void* textWidget);
void SetVisible(void* widget, bool visible);
void SetEnabled(void* widget, bool enabled);
void SetKeyboardFocus(void* edit, bool focused);
void SetPanelColor(void* panel, uint32_t argb);
void SetTextColor(void* textWidget, uint32_t argb);
void SetFrame(void* panel, const char* textureName);
void SetPosition(void* widget, int left, int top);
Point CursorOf(const uint32_t* mouseMessage);
bool Contains(void* widget, Point point);
Point PositionWithin(void* widget, void* ancestor);

int   ItemCount(void* menu);
void* ItemAt(void* menu, int index);
void* ItemLabel(void* item);
void  SetClickHandler(void* item, ClickHandler handler);

void OpenScreen(int32_t screenId);
void CloseTopScreen();
int32_t TopScreenId();
std::string Localize(const std::string& key);

enum class Art { Module, Ship, Pilot, Mission, Schematic };

class Picture {
public:
    void Bind(void* panel);
    void Show(Art art, const std::string& name, int index = 0);
    void Clear();

private:
    void*       panel_ = nullptr;
    std::string shown_;
    bool        known_ = false;
};

class Visibility {
public:
    void Bind(void* widget);
    void Set(bool visible);

private:
    void* widget_ = nullptr;
    int   visible_ = -1;
};

class TextSlot {
public:
    void Bind(void* textWidget);
    void Set(const std::string& utf8, uint32_t argb = 0);

private:
    void*       widget_ = nullptr;
    std::string shown_;
    bool        known_ = false;
    uint32_t    color_ = 0;
};

class Button {
public:
    void Bind(void* button, ClickHandler handler);
    void SetCaption(const std::string& utf8);
    void SetEnabled(bool enabled);
    void SetVisible(bool visible);

private:
    void*      button_ = nullptr;
    TextSlot   caption_;
    Visibility visibility_;
    int        enabled_ = -1;
};

}

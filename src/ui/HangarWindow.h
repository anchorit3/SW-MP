#pragma once

namespace swmp {

class HangarWindow {
public:
    static void ShowOrFocus();
    static void Hide();
    static void Destroy();
    static bool IsVisible();
};

} // namespace swmp

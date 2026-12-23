#pragma once

#include "GuiKit.h"

namespace swmp::lobby {

class DragTracker {
public:
    enum class Step { Idle, Pressed, Started, Moving, Dropped };

    void       MoveCursor(gui::Point cursor);
    Step       Poll();
    void       Forget();
    bool       BlocksClicks() const;
    gui::Point Cursor() const;
    gui::Point Offset() const;

private:
    gui::Point cursor_;
    gui::Point pressedAt_;
    bool       isDown_ = false;
    bool       isDragging_ = false;
    uint32_t   droppedAt_ = 0;
};

}

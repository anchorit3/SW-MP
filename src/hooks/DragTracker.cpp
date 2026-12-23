#include "DragTracker.h"

#include <Windows.h>

#include <cstdlib>

namespace swmp::lobby {

namespace {

constexpr int      kDragThreshold = 6;
constexpr uint32_t kClickAfterDropMs = 100;

bool IsLeftButtonDown() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId() && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
}

}

void DragTracker::MoveCursor(gui::Point cursor) {
    cursor_ = cursor;
}

DragTracker::Step DragTracker::Poll() {
    const bool wasDown = isDown_;
    isDown_ = IsLeftButtonDown();
    if (isDown_ && !wasDown) {
        pressedAt_ = cursor_;
        return Step::Pressed;
    }
    if (isDragging_ && !isDown_) {
        isDragging_ = false;
        droppedAt_ = GetTickCount();
        return Step::Dropped;
    }
    if (isDragging_) return Step::Moving;
    const gui::Point offset = Offset();
    if (!isDown_ || std::abs(offset.x) + std::abs(offset.y) < kDragThreshold) return Step::Idle;
    isDragging_ = true;
    return Step::Started;
}

void DragTracker::Forget() {
    isDragging_ = false;
    pressedAt_ = cursor_;
}

bool DragTracker::BlocksClicks() const {
    return isDragging_ || GetTickCount() - droppedAt_ < kClickAfterDropMs;
}

gui::Point DragTracker::Cursor() const {
    return cursor_;
}

gui::Point DragTracker::Offset() const {
    return {cursor_.x - pressedAt_.x, cursor_.y - pressedAt_.y};
}

}

#pragma once

#include <Windows.h>
#include <string>

namespace swmp::starter {

class ProgressWindow {
public:
    ProgressWindow();
    ~ProgressWindow();
    ProgressWindow(const ProgressWindow&) = delete;
    ProgressWindow& operator=(const ProgressWindow&) = delete;

    void ShowMessage(const std::string& message);
    void SetPercent(int percent);

private:
    HWND m_window = nullptr;
    HWND m_label = nullptr;
    HWND m_bar = nullptr;
};

}

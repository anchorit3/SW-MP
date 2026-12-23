#include "ProgressWindow.h"

#include <commctrl.h>

namespace swmp::starter {

namespace {

constexpr const char* kWindowClass = "SwMpUpdateProgress";
constexpr int kWidth = 420;
constexpr int kHeight = 120;
constexpr int kMargin = 16;

LRESULT CALLBACK OnMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_CLOSE) return 0;
    return DefWindowProcA(window, message, wParam, lParam);
}

void PumpMessages() {
    MSG message;
    while (PeekMessageA(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageA(&message);
    }
}

}

ProgressWindow::ProgressWindow() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);

    const HINSTANCE instance = GetModuleHandleA(nullptr);
    WNDCLASSA windowClass{};
    windowClass.lpfnWndProc = &OnMessage;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(32514));
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    windowClass.lpszClassName = kWindowClass;
    RegisterClassA(&windowClass);

    const int x = (GetSystemMetrics(SM_CXSCREEN) - kWidth) / 2;
    const int y = (GetSystemMetrics(SM_CYSCREEN) - kHeight) / 2;
    m_window = CreateWindowExA(0, kWindowClass, "Star Wolves Multiplayer", WS_CAPTION | WS_VISIBLE, x, y, kWidth, kHeight,
                               nullptr, nullptr, instance, nullptr);
    RECT client{};
    GetClientRect(m_window, &client);
    const int width = client.right - 2 * kMargin;
    m_label = CreateWindowExA(0, "STATIC", nullptr, WS_CHILD | WS_VISIBLE, kMargin, 12, width, 20,
                              m_window, nullptr, instance, nullptr);
    SendMessageA(m_label, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
    m_bar = CreateWindowExA(0, PROGRESS_CLASSA, nullptr, WS_CHILD | WS_VISIBLE, kMargin, 40, width, 20, m_window, nullptr,
                            instance, nullptr);
    PumpMessages();
}

ProgressWindow::~ProgressWindow() {
    if (m_window) DestroyWindow(m_window);
    PumpMessages();
}

void ProgressWindow::ShowMessage(const std::string& message) {
    SetWindowTextA(m_label, message.c_str());
    SetPercent(0);
}

void ProgressWindow::SetPercent(int percent) {
    SendMessageA(m_bar, PBM_SETPOS, static_cast<WPARAM>(percent), 0);
    PumpMessages();
}

}

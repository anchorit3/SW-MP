#define DIRECTINPUT_VERSION 0x0800
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <dinput.h>
#include <stdio.h>
#include <string.h>

#define GLOBAL_ROOT 0x006DA200u
#define ROOT_INPUT_OFFSET 0x10
#define INPUT_CURSOR_OFFSET 0x824
#define INPUT_ACCUMULATED_OFFSET 0x84C
#define MOUSE_BUFFER_CAPACITY 0x40
#define SLOT_GET_DEVICE_DATA 10

typedef HRESULT(WINAPI* GetDataFn)(void*, DWORD, DIDEVICEOBJECTDATA*, DWORD*, DWORD);

static GetDataFn g_originalData;
static WNDPROC g_originalWindow;
static volatile LONG g_x = 800, g_y = 450, g_button;
static volatile BYTE g_keys[256];
static char g_commandPath[MAX_PATH];
static char g_donePath[MAX_PATH];

static void PlaceCursor(void) {
    BYTE* root = *(BYTE**)GLOBAL_ROOT;
    BYTE* input = root ? *(BYTE**)(root + ROOT_INPUT_OFFSET) : NULL;
    if (!input) return;
    float* shown = (float*)(input + INPUT_CURSOR_OFFSET);
    float* accumulated = (float*)(input + INPUT_ACCUMULATED_OFFSET);
    shown[0] = accumulated[0] = (float)g_x;
    shown[1] = accumulated[1] = (float)g_y;
}

static void PushEvent(DIDEVICEOBJECTDATA* data, DWORD* used, DWORD offset, DWORD value) {
    memset(&data[*used], 0, sizeof(*data));
    data[*used].dwOfs = offset;
    data[*used].dwData = value;
    ++*used;
}

static HRESULT WINAPI FakeData(void* device, DWORD size, DIDEVICEOBJECTDATA* data, DWORD* count, DWORD flags) {
    static BYTE sentKeys[256];
    static LONG sentButton;
    const DWORD capacity = *count;
    DWORD used = 0;
    g_originalData(device, size, data, count, flags);
    if (capacity == MOUSE_BUFFER_CAPACITY) {
        PlaceCursor();
        const LONG button = g_button;
        if (button != sentButton) PushEvent(data, &used, DIMOFS_BUTTON0, button ? 0x80 : 0);
        sentButton = button;
    } else {
        for (int scan = 0; scan < 256 && used < capacity; ++scan) {
            const BYTE state = g_keys[scan];
            if (state == sentKeys[scan]) continue;
            PushEvent(data, &used, scan, state);
            sentKeys[scan] = state;
        }
    }
    *count = used;
    return DI_OK;
}

static SHORT WINAPI FakeAsyncKey(int key) {
    if (key == VK_LBUTTON) return g_button ? (SHORT)0x8000 : 0;
    UINT scan = MapVirtualKeyA(key, MAPVK_VK_TO_VSC);
    return scan && scan < 256 && g_keys[scan] ? (SHORT)0x8000 : 0;
}

static BOOL WINAPI FakeKeyboardState(BYTE* state) {
    memset(state, 0, 256);
    if (g_keys[DIK_LSHIFT]) state[VK_SHIFT] = 0x80;
    return TRUE;
}

static BOOL WINAPI FakeScreenToClient(HWND window, POINT* point) {
    (void)window;
    point->x = point->y = 0;
    return TRUE;
}

static int WINAPI FakeSystemMetrics(int index) {
    RECT area = {0};
    if (index != SM_CXSCREEN && index != SM_CYSCREEN) return GetSystemMetrics(index);
    GetClientRect(FindWindowA(NULL, "Star Wolves"), &area);
    return index == SM_CXSCREEN ? area.right : area.bottom;
}

static void PatchPointer(void** slot, void* value) {
    DWORD previous;
    VirtualProtect(slot, sizeof(*slot), PAGE_EXECUTE_READWRITE, &previous);
    *slot = value;
    VirtualProtect(slot, sizeof(*slot), previous, &previous);
}

static void PatchImport(HMODULE module, const char* name, void* value) {
    BYTE* base = (BYTE*)module;
    if (!base) return;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!rva) return;
    void* target = (void*)GetProcAddress(GetModuleHandleA("user32.dll"), name);
    for (IMAGE_IMPORT_DESCRIPTOR* entry = (void*)(base + rva); entry->Name; ++entry) {
        for (void** slot = (void**)(base + entry->FirstThunk); *slot; ++slot) {
            if (*slot == target) PatchPointer(slot, value);
        }
    }
}

static BOOL HookDevices(void) {
    IDirectInput8A* input = NULL;
    IDirectInputDevice8A* device = NULL;
    if (FAILED(DirectInput8Create(GetModuleHandleA(NULL), DIRECTINPUT_VERSION, &IID_IDirectInput8A, (void**)&input, NULL)))
        return FALSE;
    if (FAILED(IDirectInput8_CreateDevice(input, &GUID_SysMouse, &device, NULL))) return FALSE;
    void** table = *(void***)device;
    g_originalData = (GetDataFn)table[SLOT_GET_DEVICE_DATA];
    PatchPointer(&table[SLOT_GET_DEVICE_DATA], FakeData);
    return TRUE;
}

static void TapKey(int scan) {
    g_keys[scan] = 0x80;
    Sleep(70);
    g_keys[scan] = 0;
    Sleep(70);
}

static void TypeText(const char* text) {
    for (; *text; ++text) {
        SHORT vk = VkKeyScanA(*text);
        if (vk == -1) continue;
        if (vk & 0x100) g_keys[DIK_LSHIFT] = 0x80;
        TapKey(MapVirtualKeyA(vk & 0xFF, MAPVK_VK_TO_VSC));
        g_keys[DIK_LSHIFT] = 0;
    }
}

static void RunCommand(char* line) {
    int a = 0, b = 0;
    line[strcspn(line, "\r\n")] = 0;
    if (sscanf(line, "down %d %d", &a, &b) == 2) {
        g_x = a;
        g_y = b;
        Sleep(120);
        g_button = 1;
        Sleep(120);
        return;
    }
    if (sscanf(line, "double %d %d", &a, &b) == 2) {
        g_x = a;
        g_y = b;
        Sleep(120);
        for (int press = 0; press < 2; ++press) {
            g_button = 1;
            Sleep(60);
            g_button = 0;
            Sleep(60);
        }
        return;
    }
    if (!strcmp(line, "up")) {
        g_button = 0;
        Sleep(120);
        return;
    }
    if (sscanf(line, "move %d %d", &a, &b) == 2 || sscanf(line, "click %d %d", &a, &b) == 2) {
        g_x = a;
        g_y = b;
        Sleep(120);
        if (line[0] == 'c') {
            g_button = 1;
            Sleep(120);
            g_button = 0;
            Sleep(120);
        }
    } else if (sscanf(line, "key %i", &a) == 1) {
        TapKey(a & 0xFF);
    } else if (sscanf(line, "sleep %d", &a) == 1) {
        Sleep(a);
    } else if (!strncmp(line, "text ", 5)) {
        TypeText(line + 5);
    }
}

static HWND WINAPI FakeForeground(void) {
    return FindWindowA(NULL, "Star Wolves");
}

static LRESULT CALLBACK KeepActive(HWND window, UINT message, WPARAM wide, LPARAM lparam) {
    const BOOL deactivates = ((message == WM_ACTIVATE || message == WM_ACTIVATEAPP || message == WM_NCACTIVATE) && !LOWORD(wide)) ||
                             message == WM_KILLFOCUS;
    return deactivates ? 0 : CallWindowProcA(g_originalWindow, window, message, wide, lparam);
}

static void IgnoreFocusLoss(void) {
    HWND window;
    while (!(window = FindWindowA(NULL, "Star Wolves"))) Sleep(50);
    g_originalWindow = (WNDPROC)SetWindowLongA(window, GWL_WNDPROC, (LONG)KeepActive);
}

static DWORD WINAPI CommandLoop(LPVOID unused) {
    char line[256];
    if (!HookDevices()) return 1;
    PatchImport(GetModuleHandleA(NULL), "GetKeyboardState", FakeKeyboardState);
    PatchImport(GetModuleHandleA(NULL), "ScreenToClient", FakeScreenToClient);
    PatchImport(GetModuleHandleA(NULL), "GetSystemMetrics", FakeSystemMetrics);
    PatchImport(GetModuleHandleA("sw_mp.dll"), "GetAsyncKeyState", FakeAsyncKey);
    PatchImport(GetModuleHandleA("sw_mp.dll"), "GetForegroundWindow", FakeForeground);
    IgnoreFocusLoss();
    for (;; Sleep(30)) {
        FILE* file = fopen(g_commandPath, "r");
        if (!file) continue;
        while (fgets(line, sizeof(line), file)) RunCommand(line);
        fclose(file);
        DeleteFileA(g_commandPath);
        file = fopen(g_donePath, "w");
        if (file) fclose(file);
    }
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        GetModuleFileNameA(module, g_commandPath, MAX_PATH);
        strcpy(strrchr(g_commandPath, '\\') + 1, "probe_cmd.txt");
        strcpy(g_donePath, g_commandPath);
        strcpy(strrchr(g_donePath, '\\') + 1, "probe_done.txt");
        CloseHandle(CreateThread(NULL, 0, CommandLoop, NULL, 0, NULL));
    }
    return TRUE;
}

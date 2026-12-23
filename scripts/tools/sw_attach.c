#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <string.h>

static DWORD FindGame(void) {
    PROCESSENTRY32 entry = {.dwSize = sizeof(entry)};
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    DWORD pid = 0;
    for (BOOL more = Process32First(snapshot, &entry); more && !pid; more = Process32Next(snapshot, &entry)) {
        if (!_stricmp(entry.szExeFile, "StarWolves.exe")) pid = entry.th32ProcessID;
    }
    CloseHandle(snapshot);
    return pid;
}

int main(int argc, char** argv) {
    char path[MAX_PATH];
    GetFullPathNameA(argc > 1 ? argv[1] : "sw_probe.dll", MAX_PATH, path, NULL);
    DWORD pid = FindGame();
    HANDLE process = pid ? OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid) : NULL;
    if (!process) return 2;
    void* remote = VirtualAllocEx(process, NULL, MAX_PATH, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    WriteProcessMemory(process, remote, path, strlen(path) + 1, NULL);
    HANDLE thread = CreateRemoteThread(process, NULL, 0,
        (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleA("kernel32.dll"), "LoadLibraryA"), remote, 0, NULL);
    DWORD module = 0;
    WaitForSingleObject(thread, 15000);
    GetExitCodeThread(thread, &module);
    printf("sw_attach pid=%lu module=0x%08lX\n", pid, module);
    WaitForSingleObject(process, INFINITE);
    return module ? 0 : 3;
}

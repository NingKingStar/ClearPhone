#include <windows.h>
#include <cstdio>
#include <cstring>

// Replay only. No device discovery, shell execution or port forwarding.
int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--host")) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const auto window = CreateWindowExA(WS_EX_TOPMOST, "STATIC", argv[2],
            WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 40, 40, 360, 800,
            nullptr, nullptr, nullptr, nullptr);
        MSG msg;
        while (IsWindow(window) && GetMessageW(&msg, nullptr, 0, 0) > 0)
            DispatchMessageW(&msg);
        return 0;
    }
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "devices"))
            puts("List of devices attached\nSYNTHETIC\tdevice product:demo model:demo device:demo transport_id:1");
        if (!strcmp(argv[i], "shell")) {
            wchar_t name[256]{};
            if (!GetEnvironmentVariableW(L"CP_REPLAY_STOP", name, 256))
                return 1;
            const auto stop = OpenEventW(SYNCHRONIZE, FALSE, name);
            if (!stop)
                return 1;
            WaitForSingleObject(stop, 30000);
            CloseHandle(stop);
        }
    }
    return 0;
}

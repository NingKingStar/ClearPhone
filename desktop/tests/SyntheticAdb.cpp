#include <windows.h>
#include <cstdio>
#include <cstring>

// Replay only. No device discovery, shell execution or port forwarding.
int main(int argc, char **argv)
{
    // Controller recovery tests use the real native helper, but never
    // authorize a push or connect to an actual ADB transport.
    char state[32]{};
    if (GetEnvironmentVariableA("CP_TEST_RESUME", state, sizeof(state))) {
        if (argc == 2 && !strcmp(argv[1], "--wait")) {
            Sleep(30000);
            return 0;
        }
        if (argc >= 2 && !strcmp(argv[1], "devices")) {
            puts("List of devices attached");
            if (strcmp(state, "offline")) {
                puts("SYNTHETIC\tdevice model:demo transport_id:1");
                puts("192.0.2.1:4567\tdevice model:demo transport_id:2");
                if (!strcmp(state, "duplicate")) {
                    puts("adb-demo._adb-tls-connect._tcp\tdevice model:demo transport_id:3");
                    puts("192.0.2.2:1234\tunauthorized transport_id:4");
                }
            }
            return 0;
        }
        if (argc < 4 || strcmp(argv[1], "-s"))
            return 1;
        if (!strcmp(argv[3], "--mouse=sdk")) {
            if (!strcmp(state, "drop")) {
                puts("ERROR: Device disconnected");
                fflush(stdout);
                return 2;
            }
            if (!strcmp(state, "exit"))
                return 1;
            if (strcmp(state, "timeout")) {
                puts("INFO: Texture: 1080x2400");
                fflush(stdout);
            }
            Sleep(30000);
            return 0;
        }
        if (argc < 6 || strcmp(argv[3], "shell"))
            return 1;
        if (argc == 12 && !strcmp(argv[4], "content") && !strncmp(state, "bridge-", 7)) {
            if (!strcmp(argv[7], "content://net.clearphone.mirror.direct")) {
                if (!strcmp(state, "bridge-preview"))
                    fputs("Could not find provider: net.clearphone.mirror.direct", stderr);
                else
                    puts("Result: Bundle[{cp=busy}]");
            } else if (!strcmp(argv[7], "content://net.clearphone.mirror.preview.direct")) {
                puts("Result: Bundle[{cp=live}]");
            }
            return 0;
        }
        // Let a queued UI action run inside the controller's ADB wait.
        if ((!strcmp(state, "duplicate") && !strcmp(argv[5], "ro.serialno"))
            || (argc > 7 && !strcmp(argv[7], "release")))
            Sleep(60);
        if (!strcmp(argv[4], "-T") && !strcmp(argv[5], "cat")) {
            while (getchar() == '.') {
                Sleep(160);
                putchar('.');
                fflush(stdout);
            }
            return 0;
        }
        if (!strcmp(argv[4], "dumpsys") && !strcmp(state, "locked"))
            return 1;
        if (!strcmp(argv[4], "dumpsys"))
            puts("KeyguardServiceDelegate\n  showing=false\n  inputRestricted=false");
        else if (!strcmp(argv[5], "ro.build.version.sdk"))
            puts("35");
        else if (!strcmp(argv[5], "ro.serialno"))
            puts(!strcmp(state, "other") ? "OTHER" : "DEMO123");
        return 0;
    }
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

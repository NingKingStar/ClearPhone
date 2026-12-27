#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>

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
            if (!strcmp(state, "bridge-stale")) {
                Sleep(600);
                return 1;
            }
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
        if (argc == 7 && !strcmp(argv[4], "dumpsys") && !strcmp(argv[5], "package")) {
            if (!strcmp(state, "bridge-unknown"))
                return 0;
            if (!strcmp(state, "bridge-installed"))
                printf("Package [%s] (abcdef):\n  versionCode=18 minSdk=29\n", argv[6]);
            else if (!strcmp(state, "bridge-old") && !strcmp(argv[6], "net.clearphone.mirror.preview"))
                printf("Package [%s] (abcdef):\n  versionCode=17 minSdk=29\n", argv[6]);
            else
                printf("Unable to find package: %s\n", argv[6]);
            return 0;
        }
        if (argc == 12 && !strcmp(argv[4], "content")) {
            const bool preview = !strcmp(argv[7], "content://net.clearphone.mirror.preview.direct");
            if (strncmp(state, "bridge-", 7) || !strcmp(state, "bridge-old")
                || !strcmp(state, "bridge-absent") || !strcmp(state, "bridge-installed")
                || !strcmp(state, "bridge-unknown") || (!preview && !strcmp(state, "bridge-preview"))) {
                fprintf(stderr, "java.lang.IllegalStateException: Could not find provider: %s\n", argv[7] + 10);
            } else if (!strcmp(state, "bridge-consent")) {
                // The test runs in a private scrcpy directory. Record the
                // exact decision and stop before a viewer could be started.
                FILE *file = nullptr;
                if (fopen_s(&file, "decisions.txt", "ab"))
                    return 1;
                fprintf(file, "%s\n", argv[9]);
                fclose(file);
                puts("Result: Bundle[{cp=busy}]");
            } else if (preview || !strcmp(state, "bridge-live")) {
                puts("Result: Bundle[{cp=live}]");
            } else if (!strcmp(state, "bridge-slow") || !strcmp(state, "bridge-slow-error")) {
                // Android can print its reply long before the shell process exits.
                puts("Result: Bundle[{cp=live}]");
                fflush(stdout);
                Sleep(2300);
                return !strcmp(state, "bridge-slow-error") ? 1 : 0;
            } else if (!strcmp(state, "bridge-stop")) {
                puts("Result: Bundle[{cp=stop}]");
            } else if (!strcmp(state, "bridge-warning")) {
                puts("Result: Bundle[{cp=live}]");
                fputs("error after status\n", stderr);
            } else if (!strcmp(state, "bridge-timeout")) {
                Sleep(4500);
            } else if (!strcmp(state, "bridge-empty")) {
                return 0;
            } else if (!strcmp(state, "bridge-error")) {
                puts("Result: Bundle[{cp=live}]");
                return 1;
            } else if (!strcmp(state, "bridge-exception")) {
                fputs("java.lang.SecurityException: permission denied\n", stderr);
            } else if (!strcmp(state, "bridge-malformed")) {
                puts("invalid {cp=live}");
            } else if (!strcmp(state, "bridge-ask")) {
                puts("Result: Bundle[{cp=ask}]");
            } else if (!strcmp(state, "bridge-unexpected")) {
                puts("Result: Bundle[{cp=ready}]");
            } else {
                puts("Result: Bundle[{cp=busy}]");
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
    wchar_t portFile[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"CP_TEST_AUDIO_PORT", portFile, MAX_PATH)) {
        for (int i = 1; i < argc; ++i) {
            if (!strcmp(argv[i], "reverse") && i + 2 < argc && !strncmp(argv[i + 2], "tcp:", 4)) {
                FILE *output = nullptr;
                // reverse can be repeated while scrcpy searches for a free port.
                // Publish only the final value once it launches the device server.
                if (_wfopen_s(&output, (std::wstring(portFile) + L".pending").c_str(), L"w"))
                    return 1;
                fputs(argv[i + 2] + 4, output);
                fclose(output);
                return 0;
            }
        }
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
            if (portFile[0] && !MoveFileExW((std::wstring(portFile) + L".pending").c_str(), portFile,
                                           MOVEFILE_REPLACE_EXISTING)) {
                CloseHandle(stop);
                return 1;
            }
            // The full FPS replay includes split headers and split payloads.
            // Keep its simulated server alive through the final idle sample.
            WaitForSingleObject(stop, portFile[0] ? 30000 : 60000);
            CloseHandle(stop);
        }
    }
    return 0;
}

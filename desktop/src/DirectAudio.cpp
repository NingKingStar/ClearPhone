#include "DirectAudio.h"

#include <QRegularExpression>
#include <QScopeGuard>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <wrl/client.h>
#endif

namespace clearphone::DirectAudio {

QStringList arguments(const QString &destination)
{
    // scrcpy "output" redirects device playback. Never duplicate it or accept
    // a video-only fallback when the requested destination is the PC.
    if (destination == "pc")
        return {"--audio-source=output", "--require-audio"};
    return {"--no-audio"};
}

bool isFailure(const QString &line)
{
    if (!line.contains("audio", Qt::CaseInsensitive) || line.contains("retrying", Qt::CaseInsensitive))
        return false;
    static const QRegularExpression failure(
        QStringLiteral(R"(\b(error|failed|disabled|unsupported|cannot|denied|could not|not supported)\b)"),
        QRegularExpression::CaseInsensitiveOption);
    return failure.match(line).hasMatch();
}

bool hasPlayback(quint64 processId)
{
#ifdef Q_OS_WIN
    // SDL can use a non-default endpoint. Match an active render session
    // owned by this player, never another scrcpy process or the LAN sink.
    if (!processId)
        return false;
    using Microsoft::WRL::ComPtr;
    const auto hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE)
        return false;
    const auto cleanup = qScopeGuard([hr] { if (SUCCEEDED(hr)) CoUninitialize(); });
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDeviceCollection> devices;
    UINT count = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator)))
        || FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices))
        || FAILED(devices->GetCount(&count)))
        return false;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        int size = 0;
        if (FAILED(devices->Item(i, &device))
            || FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                       reinterpret_cast<void **>(manager.GetAddressOf())))
            || FAILED(manager->GetSessionEnumerator(&sessions))
            || FAILED(sessions->GetCount(&size)))
            continue;
        for (int j = 0; j < size; ++j) {
            ComPtr<IAudioSessionControl> session;
            ComPtr<IAudioSessionControl2> info;
            DWORD pid = 0;
            AudioSessionState state{};
            if (SUCCEEDED(sessions->GetSession(j, &session)) && SUCCEEDED(session.As(&info))
                && info->GetProcessId(&pid) == S_OK && pid == processId
                && SUCCEEDED(session->GetState(&state)) && state == AudioSessionStateActive)
                return true;
        }
    }
#else
    Q_UNUSED(processId);
#endif
    return false;
}

} // namespace clearphone::DirectAudio

"""Windows-only replay against the actual players. Never uses the system adb."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
import os
from pathlib import Path
import re
import socket
import statistics
import struct
import subprocess
import time
import uuid

root = Path(__file__).resolve().parents[2]
build = root / 'desktop/build'
user = c.windll.user32
kernel = c.windll.kernel32
user.SetProcessDpiAwarenessContext(c.c_void_p(-4))
kernel.CreateEventW.restype = w.HANDLE
user.FindWindowW.restype = w.HWND
user.WindowFromPoint.restype = w.HWND
user.WindowFromPoint.argtypes = [w.POINT]
user.SetWindowPos.argtypes = [w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT]
clock = time.perf_counter


def exact(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise EOFError()
        data.extend(chunk)
    return bytes(data)


def accept(listener, expected=None):
    sock, _ = listener.accept()
    sock.settimeout(3)
    for transport in (True, False):
        message = exact(sock, int(exact(sock, 4), 16))
        if transport:
            assert message == b'host:transport:SYNTHETIC'
        else:
            assert re.fullmatch(rb'localabstract:scrcpy_[0-7][0-9a-f]{7}', message)
            assert not expected or message == expected
        sock.sendall(b'OKAY')
    return sock, message


def connect(port):
    deadline = clock() + 5
    while True:
        try:
            return socket.create_connection(('127.0.0.1', port), timeout=.15)
        except OSError:
            if clock() > deadline:
                raise


def packet(frame, index, key):
    return struct.pack('>QI', index*1000000//120 | (key << 61), len(frame)) + frame


def capture(host, hwnd, name):
    from PIL import ImageGrab, ImageStat
    origin = w.POINT()
    rect = w.RECT()
    assert user.GetClientRect(hwnd, c.byref(rect))
    assert (rect.right, rect.bottom) == (360, 800)
    # A preceding Qt startup smoke window can briefly remain in the DWM
    # transition. Wait for ownership before reading any desktop pixels.
    # A topmost toolbar can span every horizontal position. Try both
    # edges of the work area without changing the test viewport or focus.
    width, height = user.GetSystemMetrics(0), user.GetSystemMetrics(1)
    origins = [(x, y) for y in (40, max(0, height-880))
               for x in (40, 500, 900, max(0, width-400))
               if x+360 <= width and y+800 <= height]
    for left, top in origins * 3:
        user.SetWindowPos(host, -1, left, top, 360, 800, 0x50)
        time.sleep(.25)
        assert user.ClientToScreen(hwnd, c.byref(origin))
        if all(user.WindowFromPoint(w.POINT(origin.x+x, origin.y+y)) == hwnd
               for x in (10, 180, 350) for y in (10, 400, 790)):
            break
    else:
        raise RuntimeError('test window obscured')
    image = ImageGrab.grab((origin.x, origin.y, origin.x+360, origin.y+800))
    assert sum(ImageStat.Stat(image).stddev) > 10, 'blank output'
    r, g, b = image.getpixel((300, 20))
    assert r < 60 and min(g, b) > 175, 'first frame missing or obscured'
    image.save(name)
    return origin


class Sample(c.Structure):
    _fields_ = [('name', c.c_wchar_p), ('status', w.DWORD), ('value', c.c_double)]


class Counters:
    def __init__(self, player):
        self.player = player
        self.pdh = c.windll.pdh
        self.query = w.HANDLE()
        self.handles = []
        assert not self.pdh.PdhOpenQueryW(None, 0, c.byref(self.query))
        for path in (r'\GPU Engine(*)\Utilization Percentage',
                     r'\GPU Process Memory(*)\Dedicated Usage'):
            handle = w.HANDLE()
            assert not self.pdh.PdhAddEnglishCounterW(self.query, path, 0, c.byref(handle))
            self.handles.append(handle)

    def cpu(self):
        values = [c.c_int64() for _ in range(4)]
        assert kernel.GetProcessTimes(w.HANDLE(int(self.player._handle)), *map(c.byref, values))
        return (values[2].value + values[3].value) / 1e7

    def start(self):
        self.pdh.PdhCollectQueryData(self.query)
        self.start_cpu = self.cpu()
        self.start_time = clock()

    def finish(self):
        elapsed = clock() - self.start_time
        data = {'cpu': (self.cpu()-self.start_cpu)*100/elapsed}
        self.pdh.PdhCollectQueryData(self.query)
        for i, handle in enumerate(self.handles):
            size, count = w.DWORD(), w.DWORD()
            args = (handle, 0x200, c.byref(size), c.byref(count))
            self.pdh.PdhGetFormattedCounterArrayW(*args, None)
            buf = c.create_string_buffer(size.value)
            assert not self.pdh.PdhGetFormattedCounterArrayW(*args, buf)
            for sample in (Sample * count.value).from_buffer(buf):
                if sample.status > 1 or not sample.name.startswith(f'pid_{self.player.pid}_'):
                    continue
                key = 'MiB' if i else sample.name.split('engtype_')[-1]
                data[key] = data.get(key, 0) + sample.value / (2**20 if i else 1)
        return {k: round(v, 4) for k, v in data.items() if v or k == 'cpu'}


def run(native, mode, frames, args, number):
    name = f'{"native" if native else "stable"}-{mode}-{number}'
    if args.jitter:
        name += '-jitter'
    if args.hevc:
        name += '-hevc'
    if not args.bench:
        name += '-smoke'
    print(name, flush=True)
    event = 'Local\\CP-' + str(uuid.uuid4())
    stop = w.HANDLE(kernel.CreateEventW(None, True, False, event))
    assert stop
    listener = socket.socket()
    listener.bind(('127.0.0.1', 0))
    port = listener.getsockname()[1]
    if native:
        listener.listen()
        listener.settimeout(6)
    else:
        listener.close()
    title = 'Replay-' + str(uuid.uuid4())
    release = args.package or build / 'Release'
    scrcpy = (args.package or root) / 'scrcpy'
    env = dict(os.environ, ADB=str(build / 'Release/SyntheticAdb.exe'),
               CP_REPLAY_STOP=event, ADB_SERVER_SOCKET=f'tcp:127.0.0.1:{port}',
               SCRCPY_SERVER_PATH=str(scrcpy / 'scrcpy-server'))
    if args.package:
        system = os.environ['SystemRoot']
        env['PATH'] = system + r'\System32;' + system
        for key in ('QT_PLUGIN_PATH','QML_IMPORT_PATH','QML2_IMPORT_PATH','QT_QPA_PLATFORM_PLUGIN_PATH'):
            env.pop(key, None)
    program = release / 'ClearPhoneNative.exe' if native else scrcpy / 'scrcpy.exe'
    cmd = [program, '-s', 'SYNTHETIC', '--no-audio', '--no-mouse-hover',
           '--window-title='+title, '--max-fps=120', '--hwdec='+mode,
           '--render-fit=letterbox', '--window-height=800', '--window-borderless',
           '--keyboard=disabled', '--no-clipboard-autosync', '--no-downsize-on-error',
           '--no-power-on', f'--port={port}']
    if args.hevc:
        cmd.append('--video-codec=h265')
    if args.audio:
        cmd[3] = '--require-audio'
    if args.fps:
        cmd.extend(['--print-fps', '--video-bit-rate=24000000'])
    trace = None
    host_process = None
    data = {}
    log = build / (name+'.log')
    with log.open('wb') as out:
        player = subprocess.Popen(cmd, env=env, stdout=out, stderr=out,
                                  creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            if native:
                if not args.bench:
                    # app_process may still be starting. Exercise the retry
                    # without involving a real ADB service or leaving a port.
                    early, _ = listener.accept()
                    early.settimeout(3)
                    with early:
                        assert exact(early, int(exact(early, 4), 16)) == b'host:transport:SYNTHETIC'
                        early.sendall(b'OKAY')
                        assert exact(early, int(exact(early, 4), 16)).startswith(b'localabstract:scrcpy_')
                        early.sendall(b'FAIL0004wait')
                video, target = accept(listener)
                video.sendall(b'\0')
                if args.audio:
                    audio, _ = accept(listener, target)
                control, _ = accept(listener, target)
                if args.audio:
                    head = b'OpusHead' + struct.pack('<BBHIHB', 1, 2, 0, 48000, 0, 0)
                    audio.sendall(b'opus' + struct.pack('>QI', 2**62, len(head)) + head)
                    for i in range(20):
                        audio.sendall(struct.pack('>QI', i*20000, 3) + b'\xf8\xff\xfe')
                        time.sleep(.02)
            else:
                video, control = connect(port), connect(port)
                video.sendall(b'Synthetic'.ljust(64, b'\0'))
            video.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            video.settimeout(3)
            control.settimeout(2)
            config = frames[0][6:59]
            if args.hevc:
                config = b''
            prefix = (b'h265' if args.hevc else b'h264') + struct.pack('>III', 2**31, 1080, 2400)
            if config:
                prefix += struct.pack('>QI', 2**62, len(config))
            for byte in prefix:
                video.sendall(bytes([byte]))
            video.sendall(config + packet(frames[0], 0, True))
            deadline = clock() + 4
            while True:
                hwnd = user.FindWindowW(None, title)
                if hwnd and user.IsWindowVisible(hwnd) and (not native or b'Texture:' in log.read_bytes()):
                    break
                if clock() > deadline or player.poll() is not None:
                    raise RuntimeError('no first frame')
                time.sleep(.02)
            host_process = subprocess.Popen([env['ADB'], '--host', title+'-host'],
                                            creationflags=subprocess.CREATE_NO_WINDOW)
            for _ in range(100):
                host = user.FindWindowW(None, title+'-host')
                if host:
                    break
                time.sleep(.02)
            assert host
            user.SetWindowLongW(hwnd, -16, 0x56000000)
            user.SetParent(hwnd, host)
            assert user.GetParent(hwnd) == host
            assert user.SetWindowPos(hwnd, 0, 0, 0, 360, 800, 0x70)
            time.sleep(.4)
            origin = capture(host, hwnd, build/(name+'.png'))
            # Measure only the local window-to-control loop. No physical input.
            latency = []
            for _ in range(12):
                start = clock()
                user.PostMessageW(hwnd, 0x201, 1, (400 << 16) + 180)
                msg = exact(control, 32)
                latency.append((clock()-start)*1000)
                assert msg[:2] == b'\x02\0' and struct.unpack('>HH', msg[18:22]) == (1080,2400), msg.hex()
                if native:
                    assert struct.unpack('>II', msg[10:18]) == (540,1200)
                user.PostMessageW(hwnd, 0x202, 0, (400 << 16) + 180)
                assert exact(control, 32)[:2] == b'\x02\x01'
            data['local_ms'] = round(statistics.median(latency), 4)
            if native:
                # Drag through the edge, then lose capture. No duplicate UP.
                for msg, x, action in [(0x201, 20, 0), (0x200, 160, 2), (0x200, 420, 2),
                                       (0x202, 425, 1), (0x201, 30, 0), (0x215, 0, 1)]:
                    user.PostMessageW(hwnd, msg, 1, (400 << 16) + x)
                    touch = exact(control, 32)
                    assert touch[:2] == bytes((2, action)), touch.hex()
                    if msg != 0x215:
                        assert struct.unpack('>I', touch[10:14])[0] == min(1079, x*3)
                for on in (False, True):
                    keys = [17] + ([16] if on else []) + [79]
                    for key in keys:
                        user.PostMessageW(hwnd, 0x100, key, 0)
                    for key in reversed(keys):
                        user.PostMessageW(hwnd, 0x101, key, 0)
                    assert exact(control, 2) == bytes((10, on))
                user.PostMessageW(hwnd, 0x20A, 120 << 16, ((origin.y+400) << 16) + origin.x+180)
                scroll = exact(control, 21)
                assert scroll[0] == 3 and struct.unpack('>IIHHhh', scroll[1:17]) == (540,1200,1080,2400,0,2048)
            if args.bench:
                path = build / (name+'.csv')
                path.unlink(missing_ok=True)
                (build / (name+'.json')).unlink(missing_ok=True)
                trace = subprocess.Popen([build/'PresentMon.exe', '--session_name', 'CP-'+str(player.pid),
                    '--process_id', str(player.pid), '--v1_metrics', '--qpc_time_ms', '--timed', '12',
                    '--no_console_stats', '--terminate_after_timed', '--track_gpu_video',
                    '--output_file', path], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                counters = Counters(player)

            def play(count, rate=120):
                start = clock()
                for idx in range(count):
                    # A delayed packet followed by a short interval, with
                    # the original PTS and overall 120 Hz cadence unchanged.
                    delay = .005 if args.jitter and idx % 3 == 1 else 0
                    time.sleep(max(0, start+idx/rate+delay-clock()))
                    n = idx % len(frames)
                    video.sendall(packet(frames[n], idx * 120 // rate, int(n == 0)))
                time.sleep(max(0, start+count/rate-clock()))

            if args.fps:
                def samples():
                    return [int(x) for x in re.findall(
                        rb'(?m)^INFO:\s+(\d+) fps(?: \(\+\d+ frames skipped\))?\s*$',
                        log.read_bytes())]

                # Keep the configured cap at 120 while varying the delivered rate.
                for rate in (120, 30, 60):
                    offset = len(samples())
                    play(round(rate * 2.4), rate)
                    moving = samples()[offset:]
                    assert any(abs(fps-rate) <= max(2, rate//10) for fps in moving), (rate, moving)
                    print('input', rate, 'render FPS', moving, flush=True)
                if native:
                    # TCP may append part of the following header or payload
                    # to a pair. Carry those bytes across writes, exactly once.
                    for rate, fragmented in ((60, False), (120, False), (60, True), (120, True)):
                        offset = len(samples())
                        start = clock()
                        carried = 0
                        for idx in range(0, rate * 4, 2):
                            time.sleep(max(0, start + (idx + 1) / rate - clock()))
                            pair = bytearray()
                            for j in (idx, idx + 1):
                                n = j % len(frames)
                                pair.extend(packet(frames[n], j * 120 // rate, int(n == 0)))
                            del pair[:carried]
                            if fragmented and idx + 2 < rate * 4:
                                n = (idx + 2) % len(frames)
                                following = packet(frames[n], (idx + 2) * 120 // rate, int(n == 0))
                                carried = min((1, 11, 12, 37)[idx // 2 % 4], len(following) - 1)
                                pair.extend(following[:carried])
                            video.sendall(pair)
                        paired = samples()[offset + 1:]
                        kind = 'fragmented pairs' if fragmented else 'paired input'
                        assert paired and statistics.median(paired) >= rate * .9, (kind, rate, paired)
                        print(kind, rate, 'render FPS', paired, flush=True)
                offset = len(samples())
                time.sleep(2.2)
                idle = samples()[offset:]
                assert idle and idle[-1] == 0, ('missing idle FPS', idle)
                print('idle FPS', idle, flush=True)
            play(120 if args.bench else 12)
            for phase, count in [('dynamic',360), ('static',0), ('scaled',240),
                                 ('hidden',120), ('restored',240)]:
                if phase == 'scaled':
                    user.SetWindowPos(host, -1, origin.x, origin.y, 270, 600, 0x10)
                    user.SetWindowPos(hwnd, 0, 0, 0, 270, 600, 0x10)
                if phase == 'hidden':
                    user.ShowWindow(hwnd, 0)
                    time.sleep(.05)
                if phase == 'restored':
                    user.ShowWindow(hwnd, 4)
                    time.sleep(.15)
                    assert user.IsWindowVisible(hwnd)
                    if native and not args.hevc:
                        assert exact(control, 1) == bytes([17]), 'missing video reset'
                        video.sendall(packet(frames[0], 0, True))
                if args.bench:
                    counters.start()
                    begin = clock()*1000
                    play(count) if count else time.sleep(1)
                    end = clock()*1000
                    data[phase] = dict(begin=begin, end=end, **counters.finish())
                else:
                    play(12)
            assert player.poll() is None
            if args.bench:
                assert trace.wait(15) == 0
                assert path.is_file() and path.stat().st_size > 0, 'missing PresentMon trace'
                self_check = 'd3d11va' if mode == 'auto' else 'software'
                assert 'Video decoding: '+self_check in log.read_text(errors='replace')
                (build / (name+'.json')).write_text(json.dumps(data, indent=2))
                print(data['dynamic'], flush=True)
                counters.pdh.PdhCloseQuery(counters.query)
            if native and not args.bench:
                if not args.hevc:
                    user.ShowWindow(host, 6)
                    time.sleep(.2)
                    assert user.IsIconic(host)
                    play(12)
                    user.ShowWindow(host, 9)
                    user.SetWindowPos(host, -1, origin.x, origin.y, 270, 600, 0x50)
                    user.PostMessageW(hwnd, 0x8000 + 71, 0, 0)
                    assert exact(control, 1) == bytes([17]), 'no reset after minimizing'
                    video.sendall(packet(frames[0], 0, True))
                    time.sleep(.25)
                if args.hevc:
                    encoder = ['-c:v', 'libkvazaar', '-kvazaar-params', 'gop=0', '-f', 'hevc']
                else:
                    encoder = ['-c:v', 'libopenh264', '-f', 'h264']
                landscape = subprocess.check_output([
                    root/'desktop/third_party/ffmpeg/bin/ffmpeg.exe', '-loglevel', 'error',
                    '-f', 'lavfi', '-i', 'color=red:s=640x360:r=1', '-vframes', '1',
                    *encoder, '-'], stderr=subprocess.DEVNULL)
                user.ShowWindow(hwnd, 0)
                video.sendall(struct.pack('>III', 2**31, 640, 360) + packet(landscape, 0, True))
                time.sleep(.25)
                user.ShowWindow(hwnd, 4)
                time.sleep(.25)
                from PIL import ImageGrab
                for _ in range(20):
                    center = w.POINT(135, 300)
                    assert user.ClientToScreen(hwnd, c.byref(center))
                    if user.WindowFromPoint(center) == hwnd:
                        break
                    time.sleep(.05)
                else:
                    raise RuntimeError('restored test window obscured')
                x, y = center.x, center.y
                red, green, blue = ImageGrab.grab((x,y,x+1,y+1)).getpixel((0,0))
                assert red > 200 and max(green,blue) < 70, 'hidden rotation not restored'
                assert 'Texture: 640x360' in log.read_text(errors='replace')
            if args.audio:
                audio.close()
                if mode == 'auto':
                    assert player.wait(3) == 4
                else:
                    # A USB disconnect may surface as audio EOF first.
                    time.sleep(.02)
                    control.close()
                    video.close()
                    assert player.wait(3) == 2
            elif native and not args.bench and mode == 'disabled':
                control.close()
                assert player.wait(3) == 2
            elif native:
                video.sendall(struct.pack('>QI', 0, 0xffffffff))
                assert player.wait(3) == 3
            else:
                user.PostMessageW(hwnd, 16, 0, 0)
                player.wait(4)
            video.close()
            control.close()
        finally:
            kernel.SetEvent(stop)
            kernel.CloseHandle(stop)
            listener.close()
            if player.poll() is None:
                player.kill()
                player.wait()
            if host_process:
                host_process.kill()
                host_process.wait()
            if trace and trace.poll() is None:
                trace.wait(15)
            print(log.read_text(errors='replace')[-650:], flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--package', type=Path)
    parser.add_argument('--hevc', action='store_true', help='native HEVC intra and hidden rotation smoke')
    parser.add_argument('--jitter', action='store_true', help='delay every third packet by 5 ms')
    parser.add_argument('--bench', action='store_true')
    parser.add_argument('--fps', action='store_true', help='check live and static player FPS reports')
    parser.add_argument('--audio', action='store_true', help='test native Opus silence and route loss')
    parser.add_argument('--only', choices=['native','stable'])
    parser.add_argument('--mode', choices=['auto','disabled'])
    args = parser.parse_args()
    if args.fps and args.bench:
        parser.error('--fps changes the replay timing and cannot be used with --bench')
    if args.hevc:
        assert not args.bench and not args.fps
        args.only = 'native'
    if args.audio:
        assert not args.bench
        args.only = 'native'
    if args.package:
        args.package = args.package.resolve()
    source = (Path(__file__).parent/'test.h264').read_bytes()
    print('H.264 SHA-256', hashlib.sha256(source).hexdigest())
    frames = re.split(rb'(?=\x00\x00\x00\x01\x09)', source)[1:]
    assert len(frames) == 120
    if args.hevc:
        frames = [subprocess.check_output([
            root/'desktop/third_party/ffmpeg/bin/ffmpeg.exe', '-loglevel', 'error',
            '-i', Path(__file__).parent/'test.h264', '-frames:v', '1', '-c:v', 'libkvazaar',
            '-kvazaar-params', 'gop=0', '-f', 'hevc', '-'], stderr=subprocess.DEVNULL)]
    for mode in ([args.mode] if args.mode else ['auto','disabled']):
        for number in range(2 if args.bench else 1):
            for native in ([True,False] if number else [False,True]):
                if args.only is None or native == (args.only == 'native'):
                    run(native, mode, frames, args, number)

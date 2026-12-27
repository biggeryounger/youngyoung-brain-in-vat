"""Local macOS companion and Codex hook receiver."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from quota import BINARY, Quota, exhausted
import storage

HOOKS = {
    'SessionStart': 'idle',
    'UserPromptSubmit': 'thinking',
    'PreModelRequest': 'thinking',
    'PostModelRequest': None,
    'PreToolUse': 'running',
    'PostToolUse': 'thinking',
    'PermissionRequest': 'approval',
    'Stop': 'idle',
    'Interrupt': 'idle',
    'SessionEnd': 'idle',
}
DATA = Path.home() / 'Library' / 'Application Support' / 'Brain in Glass'
EVENT = DATA / 'session.json'
PAGE = Path(__file__).with_name('index.html')
CORE = PAGE.resolve().parents[1] / 'core'
WIDTH, HEIGHT = 160, 128
APP_QUERY = (
    'ObjC.import("AppKit"); '
    '$.NSRunningApplication.runningApplicationsWithBundleIdentifier("com.openai.codex").count'
)


def desktop_origin():
    parent = os.getppid()
    while parent > 1:
        entry = subprocess.check_output(
            ['/bin/ps', '-p', str(parent), '-o', 'ppid=', '-o', 'comm='],
            stderr=subprocess.DEVNULL, text=True, timeout=0.25,
        ).strip().split(maxsplit=1)
        if len(entry) != 2:
            return False
        parent, executable = entry
        if any(bundle in executable for bundle in ('/ChatGPT.app/Contents/', '/Codex.app/Contents/')):
            return True
        parent = int(parent)
    return False


def receive_hook():
    payload = json.load(sys.stdin)
    event_name = payload.get('hook_event_name')
    state = HOOKS.get(event_name)
    if event_name == 'PreToolUse' and payload.get('tool_name') == 'request_user_input':
        state = 'waiting'
    if event_name == 'PostModelRequest' and payload.get('status') == 'failed':
        state = 'error'
    session = payload.get('session_id')
    if state is None or not isinstance(session, str) or not session:
        return
    if not desktop_origin():
        return
    DATA.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=DATA, mode='w', delete=False) as stream:
        temporary = Path(stream.name)
        try:
            json.dump({
                'sessionId': hashlib.sha256(session.encode()).hexdigest(),
                'sequence': time.time_ns(),
                'state': state,
                'event': event_name,
            }, stream)
            stream.close()
            os.replace(temporary, EVENT)
        finally:
            temporary.unlink(missing_ok=True)


def hook_config():
    command = shlex.join([sys.executable, str(Path(__file__).resolve()), 'hook'])
    return {'hooks': {
        event: [{'hooks': [{'type': 'command', 'command': command}]}]
        for event in HOOKS
    }}


class Brain(ctypes.Structure):
    _fields_ = [('state', ctypes.c_int), ('changed_ms', ctypes.c_uint32),
                ('vitality', ctypes.c_int8), ('mood', ctypes.c_int8),
                ('fed_ms', ctypes.c_uint32), ('feed_count', ctypes.c_uint32), ('hour', ctypes.c_uint8),
                ('reduced_motion', ctypes.c_uint8), ('connection_from', ctypes.c_uint16),
                ('connection_target', ctypes.c_uint16), ('connection_ms', ctypes.c_uint32),
                ('wave_phase', ctypes.c_uint32), ('activity_ms', ctypes.c_uint32),
                ('activity_from', ctypes.c_uint16), ('activity_target', ctypes.c_uint16),
                ('sleeping', ctypes.c_uint8), ('quota_opacity', ctypes.c_uint8)]


class Button(ctypes.Structure):
    _fields_ = [('pressed_ms', ctypes.c_uint32), ('released_ms', ctypes.c_uint32),
                ('pressed', ctypes.c_uint8), ('pending', ctypes.c_uint8)]


class Core:
    def __init__(self, build_dir):
        library = Path(build_dir) / 'brain.dylib'
        subprocess.run(['cc', '-std=c99', '-O2', '-dynamiclib', str(CORE / 'brain.c'),
                        '-o', str(library)], check=True)
        self.lib = ctypes.CDLL(str(library))
        self.lib.brain_state_name.argtypes = [ctypes.c_int]
        self.lib.brain_state_name.restype = ctypes.c_char_p
        self.lib.brain_set_state.argtypes = [ctypes.POINTER(Brain), ctypes.c_int, ctypes.c_uint32]
        self.lib.brain_tick.argtypes = [ctypes.POINTER(Brain), ctypes.c_uint32]
        self.lib.brain_scanline.argtypes = [
            ctypes.POINTER(Brain), ctypes.c_uint32, ctypes.c_uint, ctypes.POINTER(ctypes.c_uint16)
        ]
        self.lib.brain_set_state.restype = None
        self.lib.brain_tick.restype = None
        self.lib.brain_button.argtypes = [ctypes.POINTER(Button), ctypes.c_int, ctypes.c_uint32]
        self.lib.brain_button.restype = ctypes.c_int
        self.lib.brain_feed.argtypes = [ctypes.POINTER(Brain), ctypes.c_uint32]
        self.lib.brain_feed.restype = None
        self.lib.brain_day_phase.argtypes = [ctypes.c_uint]
        self.lib.brain_day_phase.restype = ctypes.c_uint
        self.lib.brain_scanline.restype = None
        self.lib.brain_square_scanline.argtypes = self.lib.brain_scanline.argtypes
        self.lib.brain_square_scanline.restype = None
        self.names = []
        while name := self.lib.brain_state_name(len(self.names)):
            self.names.append(name.decode())

    def frame(self, brain, now, *, square=False):
        width, height = (120, 120) if square else (WIDTH, HEIGHT)
        scanline = self.lib.brain_square_scanline if square else self.lib.brain_scanline
        line = (ctypes.c_uint16 * width)()
        frame = bytearray()
        for y in range(height):
            scanline(brain, now, y, line)
            frame.extend(bytes(line))
        return frame


def milliseconds():
    return time.monotonic_ns() // 1_000_000 & 0xffffffff


class Bridge:
    def __init__(self, core, save):
        self.core = core
        self.brain = Brain(core.names.index('disconnected'), milliseconds(), -1, -1)
        self.save = save
        count = storage.read(save).get('feedCount')
        if type(count) is int and 0 <= count <= 0xffffffff:
            self.brain.feed_count = count
            self.brain.fed_ms = (milliseconds() - 1000) & 0xffffffff
        self.save_failed = False
        self.link_enabled = True
        self.clock = None
        self.lock = threading.Lock()
        self.started = time.time_ns()
        self.snapshot = {'version': 1, 'state': 'disconnected', 'sessionId': None, 'sequence': 0}
        self.last_event = 0
        self.app_running = False
        self.hook_event = None
        self.button = Button()
        self.open_result = None

    def button_event(self, event):
        with self.lock:
            now = milliseconds()
            action = self.core.lib.brain_button(self.button, event, now)
            if action == 1:
                self.core.lib.brain_feed(self.brain, now)
                try:
                    storage.write(self.save, {'feedCount': self.brain.feed_count})
                    self.save_failed = False
                except OSError:
                    self.save_failed = True
        if action == 2:
            try:
                subprocess.run(['/usr/bin/open', '-b', 'com.openai.codex'], check=True,
                               timeout=5, stderr=subprocess.DEVNULL)
                result = 'opened'
            except (OSError, subprocess.SubprocessError):
                result = 'failed'
            with self.lock:
                self.open_result = result

    def current_hour(self):
        return time.localtime().tm_hour if self.clock is None else self.clock

    def set_link(self, enabled):
        with self.lock:
            if self.link_enabled == enabled:
                return
            self.link_enabled = enabled
            self.started = time.time_ns()
            self.hook_event = None
            if not enabled:
                self.app_running = False
                self.set_state('disconnected', None)

    def update(self, running, event, quota):
        with self.lock:
            running = running and self.link_enabled
            quota.set_online(running)
            if not running:
                self.started = time.time_ns()
                self.set_state('disconnected', None)
                self.hook_event = None
            elif not self.app_running:
                self.set_state('idle', None)
            self.app_running = running
            if running and event and event['sequence'] > max(self.started, self.last_event):
                self.last_event = event['sequence']
                self.hook_event = event['event']
                state = 'idle' if event['event'] == 'Stop' else event['state']
                self.set_state(state, event['sessionId'])
            self.core.lib.brain_tick(self.brain, milliseconds())
            self.publish(self.snapshot['sessionId'])

    def set_state(self, state, session):
        self.core.lib.brain_set_state(self.brain, self.core.names.index(state), milliseconds())
        self.publish(session)

    def publish(self, session):
        state = self.core.names[self.brain.state]
        if (state, session) != (self.snapshot['state'], self.snapshot['sessionId']):
            self.snapshot = {
                'version': 1,
                'state': state,
                'sessionId': session,
                'sequence': self.snapshot['sequence'] + 1,
            }

    def watch(self, stopped, quota):
        running = False
        next_probe = 0
        while not stopped.is_set():
            if time.monotonic() >= next_probe:
                try:
                    count = subprocess.check_output(
                        ['osascript', '-l', 'JavaScript', '-e', APP_QUERY],
                        timeout=3, stderr=subprocess.DEVNULL, text=True,
                    )
                    running = int(count.strip()) > 0
                except (OSError, ValueError, subprocess.SubprocessError):
                    running = False
                next_probe = time.monotonic() + 0.75
            event = None
            if running:
                try:
                    candidate = json.loads(self.save.with_name(EVENT.name).read_text())
                    if (candidate['state'] in self.core.names and type(candidate['sequence']) is int
                            and isinstance(candidate['sessionId'], str)
                            and candidate['event'] in HOOKS):
                        event = candidate
                except (OSError, ValueError, TypeError, KeyError):
                    pass
            self.update(running, event, quota)
            self.button_event(0)
            stopped.wait(0.04)


def serve(port, core, quota, save):
    bridge = Bridge(core, save)
    stopped = threading.Event()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.headers.get('Host') != f'127.0.0.1:{self.server.server_port}':
                self.send_error(403)
                return
            if self.path == '/':
                body = PAGE.read_bytes()
                content_type = 'text/html; charset=utf-8'
            elif self.path == '/status':
                with bridge.lock:
                    now = int(time.time())
                    allowances = quota.snapshot(now)
                    body = json.dumps({**bridge.snapshot, 'event': bridge.hook_event,
                                       'quota': allowances, 'sleeping': exhausted(allowances, now),
                                       'feedCount': bridge.brain.feed_count,
                                       'openResult': bridge.open_result,
                                       'saveFailed': bridge.save_failed,
                                       'linkEnabled': bridge.link_enabled,
                                       'clockOverride': bridge.clock,
                                       'dayPhase': core.lib.brain_day_phase(bridge.current_hour())}).encode()
                content_type = 'application/json'
            elif self.path in ('/frame', '/frame?motion=off'):
                now = int(time.time())
                allowances = quota.snapshot(now)
                with bridge.lock:
                    brain = Brain.from_buffer_copy(bridge.brain)
                    brain.vitality = allowances['vitality'].get('remaining', -1)
                    brain.mood = allowances['mood'].get('remaining', -1)
                    brain.hour = bridge.current_hour()
                    brain.sleeping = exhausted(allowances, now)
                brain.reduced_motion = self.path.endswith('motion=off')
                body = core.frame(brain, milliseconds())
                content_type = 'application/octet-stream'
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header('Content-Type', content_type)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(body)

        def do_POST(self):
            authority = f'127.0.0.1:{self.server.server_port}'
            if self.headers.get('Host') != authority or self.headers.get('Origin') != 'http://' + authority:
                self.send_error(403)
                return
            commands = {'/button/down': 1, '/button/up': 2, '/button/cancel': 3}
            if self.path in commands:
                bridge.button_event(commands[self.path])
            elif self.path in ('/link/off', '/link/on'):
                bridge.set_link(self.path == '/link/on')
            elif self.path == '/clock/local':
                with bridge.lock:
                    bridge.clock = None
            elif self.path.startswith('/clock/') and self.path[7:] in {str(hour) for hour in range(24)}:
                with bridge.lock:
                    bridge.clock = int(self.path[7:])
            else:
                self.send_error(404)
                return
            self.send_response(204)
            self.end_headers()

        def log_message(self, *_args):
            pass

    with ThreadingHTTPServer(('127.0.0.1', port), Handler) as server:
        worker = threading.Thread(target=bridge.watch, args=(stopped, quota), daemon=True)
        worker.start()
        quota_worker = threading.Thread(target=quota.watch, args=(stopped,), daemon=True)
        quota_worker.start()
        print(f'http://127.0.0.1:{server.server_port}', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            stopped.set()
            quota.wake.set()
            worker.join()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=('serve', 'hooks', 'hook'))
    parser.add_argument('--port', type=int, default=8765)
    parser.add_argument('--data-dir', type=Path, default=DATA, help='local desktop save directory')
    parser.add_argument('--codex', default=BINARY, help='Codex executable for account allowance')
    args = parser.parse_args()
    if args.mode == 'serve':
        with tempfile.TemporaryDirectory(prefix='brain-in-glass-') as build_dir:
            serve(args.port, Core(build_dir), Quota(args.codex, args.data_dir / 'quota.json'),
                  args.data_dir / 'play.json')
    elif args.mode == 'hooks':
        print(json.dumps(hook_config(), indent=2))
    else:
        try:
            receive_hook()
        except (OSError, ValueError, subprocess.SubprocessError):
            # An unavailable companion must never interrupt the Codex turn.
            pass
        print('{}')

"""Local macOS companion and Codex hook receiver."""
import argparse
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

STATES = ('idle', 'thinking', 'running', 'waiting', 'approval', 'success', 'error', 'disconnected')
HOOKS = {
    'SessionStart': 'idle',
    'UserPromptSubmit': 'thinking',
    'PreToolUse': 'running',
    'PostToolUse': 'thinking',
    'PermissionRequest': 'approval',
    'Stop': 'success',
    'Interrupt': 'idle',
    'SessionEnd': 'idle',
}
DATA = Path.home() / 'Library' / 'Application Support' / 'Brain in Glass'
EVENT = DATA / 'session.json'
PAGE = Path(__file__).with_name('index.html')
APP_QUERY = (
    'ObjC.import("AppKit"); '
    '$.NSRunningApplication.runningApplicationsWithBundleIdentifier("com.openai.codex").count'
)


def receive_hook():
    payload = json.load(sys.stdin)
    state = HOOKS.get(payload.get('hook_event_name'))
    session = payload.get('session_id')
    if state is None or not isinstance(session, str) or not session:
        return
    DATA.mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=DATA, mode='w', delete=False) as stream:
        temporary = Path(stream.name)
        try:
            json.dump({
                'sessionId': hashlib.sha256(session.encode()).hexdigest(),
                'sequence': time.time_ns(),
                'state': state,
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


class Bridge:
    def __init__(self):
        self.lock = threading.Lock()
        self.started = time.time_ns()
        self.snapshot = {'version': 1, 'state': 'disconnected', 'sessionId': None, 'sequence': 0}
        self.last_event = 0
        self.app_running = False
        self.terminal_until = 0

    def update(self, running, event):
        with self.lock:
            if not running:
                self.started = time.time_ns()
                self.set_state('disconnected', None)
            elif not self.app_running:
                self.set_state('idle', None)
            self.app_running = running
            if running and event and event['sequence'] > max(self.started, self.last_event):
                self.last_event = event['sequence']
                self.set_state(event['state'], event['sessionId'])
                self.terminal_until = time.monotonic() + 2
            elif self.snapshot['state'] in ('success', 'error') and time.monotonic() >= self.terminal_until:
                self.set_state('idle', self.snapshot['sessionId'])

    def set_state(self, state, session):
        if (state, session) != (self.snapshot['state'], self.snapshot['sessionId']):
            self.snapshot = {
                'version': 1,
                'state': state,
                'sessionId': session,
                'sequence': self.snapshot['sequence'] + 1,
            }

    def watch(self, stopped):
        while not stopped.is_set():
            try:
                count = subprocess.check_output(
                    ['osascript', '-l', 'JavaScript', '-e', APP_QUERY],
                    timeout=3, stderr=subprocess.DEVNULL, text=True,
                )
                running = int(count.strip()) > 0
            except (OSError, ValueError, subprocess.SubprocessError):
                running = False
            event = None
            if running:
                try:
                    candidate = json.loads(EVENT.read_text())
                    if (candidate['state'] in STATES and type(candidate['sequence']) is int
                            and isinstance(candidate['sessionId'], str)):
                        event = candidate
                except (OSError, ValueError, TypeError, KeyError):
                    pass
            self.update(running, event)
            stopped.wait(0.75)


def serve(port):
    bridge = Bridge()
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
                    body = json.dumps(bridge.snapshot).encode()
                content_type = 'application/json'
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header('Content-Type', content_type)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_args):
            pass

    with ThreadingHTTPServer(('127.0.0.1', port), Handler) as server:
        worker = threading.Thread(target=bridge.watch, args=(stopped,), daemon=True)
        worker.start()
        print(f'http://127.0.0.1:{server.server_port}', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            stopped.set()
            worker.join()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=('serve', 'hooks', 'hook'))
    parser.add_argument('--port', type=int, default=8765)
    args = parser.parse_args()
    if args.mode == 'serve':
        serve(args.port)
    elif args.mode == 'hooks':
        print(json.dumps(hook_config(), indent=2))
    else:
        receive_hook()

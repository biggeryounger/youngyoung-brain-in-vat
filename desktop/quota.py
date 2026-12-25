"""Read the desktop account's Codex allowance through App Server."""
import json
import math
from pathlib import Path
import subprocess
import threading
import time

BINARY = '/Applications/ChatGPT.app/Contents/Resources/codex-cli/CodexCLI.app/Contents/MacOS/codex'
WINDOWS = {'vitality': 300, 'mood': 10080}
REFRESH_SECONDS = 60
FRESH_SECONDS = 180


def read_account_limits(binary):
    messages = [
        {'id': 1, 'method': 'initialize',
         'params': {'clientInfo': {'name': 'brain-in-glass', 'version': '1'}}},
        {'method': 'initialized'},
        {'id': 2, 'method': 'account/rateLimits/read', 'params': {}},
    ]
    with subprocess.Popen([str(binary), 'app-server', '--listen', 'stdio://'],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.DEVNULL, text=True) as process:
        timeout = threading.Timer(12, process.kill)
        timeout.start()
        try:
            for message in messages:
                process.stdin.write(json.dumps(message) + '\n')
            process.stdin.flush()
            for line in process.stdout:
                message = json.loads(line)
                if message.get('id') == 2:
                    if 'result' in message:
                        return message['result']
                    break
            raise RuntimeError('Codex allowance unavailable')
        finally:
            timeout.cancel()
            process.kill()


def map_windows(result, now):
    by_id = result.get('rateLimitsByLimitId') or {}
    snapshot = by_id.get('codex') or result.get('rateLimits') or {}
    if snapshot.get('limitId') not in (None, 'codex'):
        return {}
    mapped = {}
    for key in ('primary', 'secondary'):
        window = snapshot.get(key) or {}
        duration = window.get('windowDurationMins')
        used = window.get('usedPercent')
        reset = window.get('resetsAt')
        if (type(used) not in (int, float) or not math.isfinite(used) or not 0 <= used <= 100
                or (reset is not None and (type(reset) is not int or reset <= now))):
            continue
        for name, minutes in WINDOWS.items():
            if duration == minutes:
                mapped[name] = {
                    'remaining': 100 - round(used), 'updatedAt': now, 'resetsAt': reset,
                }
    return mapped


class Quota:
    def __init__(self, binary):
        self.binary = Path(binary)
        self.values = {}
        self.available = set()
        self.lock = threading.Lock()

    def refresh(self):
        try:
            update = map_windows(read_account_limits(self.binary), int(time.time()))
        except (OSError, ValueError, TypeError, AttributeError, RuntimeError):
            update = {}
        with self.lock:
            self.values.update(update)
            self.available = set(update)

    def watch(self, stopped):
        while not stopped.is_set():
            self.refresh()
            stopped.wait(REFRESH_SECONDS)

    def snapshot(self, now):
        with self.lock:
            result = {}
            for name, duration in WINDOWS.items():
                value = self.values.get(name)
                if value is None:
                    result[name] = {'windowMinutes': duration, 'status': 'unavailable'}
                    continue
                cached = (name not in self.available or now - value['updatedAt'] >= FRESH_SECONDS
                          or (value['resetsAt'] is not None and value['resetsAt'] <= now))
                result[name] = {'windowMinutes': duration, 'status': 'cached' if cached else 'live',
                                **value}
            return result

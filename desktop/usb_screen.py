"""Display RGB565 frames from the ESP32 USB test firmware."""
import argparse
from functools import lru_cache
from threading import Lock
import tempfile
import json
import time
from http.client import HTTPConnection, HTTPException
from urllib.parse import urlsplit, parse_qs
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import serial
from serial.tools import list_ports

from companion import Brain, Button, Core, milliseconds


PAGE = Path(__file__).with_suffix('.html')
FRAME_SIZE = 120 * 120 * 2
ESP32_USB_JTAG = (0x303A, 0x1001)


class Device:
    source = 'esp32'

    def __init__(self, port):
        self.port = port
        self.connection = None

    def frame(self, request, readings, opacity, view, feed):
        try:
            if self.connection is None:
                self.connection = serial.Serial(self.port, 115200, timeout=1, write_timeout=1)
            self.connection.reset_input_buffer()
            self.connection.write(request + bytes([readings[0]+1 + (128 if feed else 0), readings[1]+1, opacity]))
            header = b'VAT4' + request
            # USB connect may leave boot output or a partial earlier reply in the stream.
            seen = bytearray()
            for _ in range(FRAME_SIZE + len(header)):
                byte = self.connection.read(1)
                if not byte:
                    break
                seen.extend(byte)
                if seen.endswith(header):
                    frame = self.connection.read(FRAME_SIZE)
                    if len(frame) == FRAME_SIZE:
                        return frame
                    break
            raise OSError('Incomplete ESP32 frame')
        except OSError:
            self.close()
            raise

    def close(self):
        if self.connection is not None:
            self.connection.close()
            self.connection = None


class AutoDevice:
    source = Device.source

    def __init__(self):
        self.device = None
        self.next_probe = 0

    def frame(self, request, readings, opacity, view, feed):
        if self.device is not None:
            try:
                return self.device.frame(request, readings, opacity, view, feed)
            except OSError:
                self.close()
                self.next_probe = 0
                raise

        now = time.monotonic()
        if now >= self.next_probe:
            self.next_probe = now + 1
            for port in sorted(list_ports.comports(), key=lambda port: port.device):
                if (port.vid, port.pid) != ESP32_USB_JTAG:
                    continue
                candidate = Device(port.device)
                try:
                    # A complete VAT4 frame confirms that the port runs our firmware.
                    frame = candidate.frame(request, readings, opacity, view, False)
                except OSError:
                    continue
                self.device = candidate
                return candidate.frame(request, readings, opacity, view, feed) if feed else frame
        raise OSError('ESP32 native USB device unavailable')

    def close(self):
        if self.device is not None:
            self.device.close()
            self.device = None


class Preview:
    source = 'desktop'

    def __init__(self, core):
        self.core = core

    @staticmethod
    @lru_cache(maxsize=32)
    def brain_for_view(view):
        brain = Brain(7, 0, -1, -1)
        brain.hour = 13
        return brain

    def frame(self, request, readings, opacity, view, feed):
        brain = self.brain_for_view(view)
        brain.vitality, brain.mood = readings
        brain.quota_opacity = opacity
        brain.sleeping = 0 in readings
        state = int(request)
        now = milliseconds()
        if feed:
            self.core.lib.brain_feed(brain, now)
        if state != brain.state:
            self.core.lib.brain_set_state(brain, state, now)
        return self.core.frame(brain, now, square=True)

    def close(self):
        pass


class Readings:
    def __init__(self, state_names, *, live):
        self.state_names = state_names
        self.poll_interval = 0.15 if live else 2
        self.state = 'disconnected'
        self.values = (-1, -1)
        self.next_poll = 0
        self.source = 'unavailable'

    def update(self):
        now = time.monotonic()
        if now < self.next_poll:
            return
        self.next_poll = now + self.poll_interval
        bridge = HTTPConnection('127.0.0.1', 8765, timeout=0.25)
        try:
            bridge.request('GET', '/status')
            response = bridge.getresponse()
            if response.status != 200:
                raise OSError('Codex bridge unavailable')
            status = json.loads(response.read())
            state = status.get('state')
            self.state = state if status.get('version') == 1 and state in self.state_names else 'disconnected'
            quota = status['quota']
            windows = [quota[key] for key in ('vitality', 'mood')]
            values = tuple(window.get('remaining', -1) for window in windows)
            if all(type(v) is int and -1 <= v <= 100 for v in values):
                self.values = values
                self.source = 'live' if all(w['status'] == 'live' for w in windows) else 'cached'
        except (OSError, HTTPException, ValueError, KeyError, TypeError, AttributeError):
            self.state = 'disconnected'
            self.source = 'unavailable' if self.values == (-1, -1) else 'cached'
        finally:
            bridge.close()


def serve(port, device, core, *, live=False):
    @lru_cache(maxsize=32)
    def button_for_view(view):
        return Button()

    readings = Readings(core.names, live=live)
    frame_lock = Lock()
    offline_preview = Preview(core) if live else None

    class Handler(BaseHTTPRequestHandler):
        timeout = 3

        def do_GET(self):
            if self.headers.get('Host') != f'127.0.0.1:{self.server.server_port}':
                self.send_error(403)
                return
            url = urlsplit(self.path)
            if url.path == '/':
                body, kind = PAGE.read_bytes(), 'text/html; charset=utf-8'
            elif url.path == '/mode':
                body, kind = json.dumps({'live': live}).encode(), 'application/json'
            elif self.path.startswith('/frame/') and (url.path[7:] == 'live' if live else url.path[7:] in tuple('01234567')):
                try:
                    query = parse_qs(url.query)
                    view = query.get('view', ['default'])[0][:40]
                    opacity = int(query.get('alpha', ['0'])[0])
                    if not 0 <= opacity <= 255:
                        raise ValueError
                    event = int(query.get('button', ['0'])[0])
                    if event not in range(4):
                        raise ValueError
                    with frame_lock:
                        readings.update()
                        action = core.lib.brain_button(button_for_view(view), event, milliseconds())
                        state = readings.state if live else core.names[int(url.path[7:])]
                        request = str(core.names.index(state)).encode('ascii')
                        source = device.source
                        try:
                            body = device.frame(request, readings.values, opacity, view, action == 1)
                        except OSError:
                            if offline_preview is None:
                                raise
                            state = 'disconnected'
                            request = str(core.names.index(state)).encode('ascii')
                            body = offline_preview.frame(request, readings.values, opacity, view, action == 1)
                            source = offline_preview.source
                        quota = ','.join(map(str, readings.values))
                        quota_source = readings.source
                except ValueError:
                    self.send_error(400)
                    return
                except OSError:
                    self.send_error(503, 'ESP32 unavailable')
                    return
                kind = 'application/octet-stream'
            else:
                self.send_error(404)
                return
            self.send_response(200)
            if url.path.startswith('/frame/'):
                self.send_header('X-Codex-State', state)
                self.send_header('X-Button-Action', ('none', 'feed', 'quota')[action])
                self.send_header('X-Frame-Source', source)
                self.send_header('X-Quota', quota)
                self.send_header('X-Quota-Source', quota_source)
            self.send_header('Content-Type', kind)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_args):
            pass

    with ThreadingHTTPServer(('127.0.0.1', port), Handler) as server:
        print(f'http://127.0.0.1:{server.server_port}', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            with frame_lock:
                device.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('serial_port', nargs='?', help='ESP32 native USB device, e.g. /dev/cu.usbmodem3101')
    parser.add_argument('--live', action='store_true', help='Follow Codex and automatically discover the ESP32')
    parser.add_argument('--port', type=int, default=8766)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='brain-usb-preview-') as directory:
        core = Core(directory)
        if args.serial_port:
            device = Device(args.serial_port)
        elif args.live:
            device = AutoDevice()
        else:
            device = Preview(core)
        serve(args.port, device, core, live=args.live)

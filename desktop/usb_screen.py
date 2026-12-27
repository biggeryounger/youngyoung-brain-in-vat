"""Display RGB565 frames from the ESP32 USB test firmware."""
import argparse
from functools import lru_cache
import tempfile
import json
import time
from http.client import HTTPConnection, HTTPException
from urllib.parse import urlsplit, parse_qs
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

import serial

from companion import Brain, Button, Core, milliseconds


PAGE = Path(__file__).with_suffix('.html')
FRAME_SIZE = 120 * 120 * 2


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
    def __init__(self):
        self.values = (-1, -1)
        self.next_poll = 0
        self.source = 'unavailable'

    def update(self):
        now = time.monotonic()
        if now < self.next_poll:
            return
        self.next_poll = now + 2
        bridge = HTTPConnection('127.0.0.1', 8765, timeout=0.25)
        try:
            bridge.request('GET', '/status')
            quota = json.loads(bridge.getresponse().read())['quota']
            windows = [quota[key] for key in ('vitality', 'mood')]
            values = tuple(window.get('remaining', -1) for window in windows)
            if all(type(v) is int and -1 <= v <= 100 for v in values):
                self.values = values
                self.source = 'live' if all(w['status'] == 'live' for w in windows) else 'cached'
        except (OSError, HTTPException, ValueError, KeyError, TypeError, AttributeError):
            self.source = 'unavailable' if self.values == (-1, -1) else 'cached'
        finally:
            bridge.close()


def serve(port, device, core):
    @lru_cache(maxsize=32)
    def button_for_view(view):
        return Button()

    readings = Readings()
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.headers.get('Host') != f'127.0.0.1:{self.server.server_port}':
                self.send_error(403)
                return
            url = urlsplit(self.path)
            if self.path == '/':
                body, kind = PAGE.read_bytes(), 'text/html; charset=utf-8'
            elif self.path.startswith('/frame/') and url.path[7:] in tuple('01234567'):
                try:
                    readings.update()
                    query = parse_qs(url.query)
                    view = query.get('view', ['default'])[0][:40]
                    opacity = int(query.get('alpha', ['0'])[0])
                    if not 0 <= opacity <= 255:
                        raise ValueError
                    event = int(query.get('button', ['0'])[0])
                    if event not in range(4):
                        raise ValueError
                    action = core.lib.brain_button(button_for_view(view), event, milliseconds())
                    body = device.frame(url.path[7:].encode('ascii'), readings.values,
                                        opacity, view, action == 1)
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
                self.send_header('X-Button-Action', ('none', 'feed', 'quota')[action])
            self.send_header('Content-Type', kind)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.send_header('X-Frame-Source', device.source)
            self.send_header('X-Quota', ','.join(map(str, readings.values)))
            self.send_header('X-Quota-Source', readings.source)
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *_args):
            pass

    with HTTPServer(('127.0.0.1', port), Handler) as server:
        print(f'http://127.0.0.1:{server.server_port}', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            device.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('serial_port', nargs='?', help='ESP32 native USB device, e.g. /dev/cu.usbmodem3101')
    parser.add_argument('--port', type=int, default=8766)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='brain-usb-preview-') as directory:
        core = Core(directory)
        device = Device(args.serial_port) if args.serial_port else Preview(core)
        serve(args.port, device, core)

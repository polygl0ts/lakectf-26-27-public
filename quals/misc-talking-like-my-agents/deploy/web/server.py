"""Monkey CPU HTTP interface; uploaded bytes are interpreted only as RV32I."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import sys
import threading
import time

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from vm.machine import Fault, MAX_CODE, broadcaster_bytes, run_program

ROOT = Path(__file__).resolve().parent
SAMPLE_FLAG = 'EPFL{sample_monkey_cpu}'


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, flag, run_function=run_program):
        self.flag = flag.encode('utf-8') if isinstance(flag, str) else flag
        if not 1 <= len(self.flag) <= 64:
            raise ValueError('FLAG must contain 1 to 64 UTF-8 bytes')
        self.broadcaster = broadcaster_bytes()
        self.page = (ROOT / 'index.html').read_bytes()
        self.run_function = run_function
        # One simulation keeps the wall-clock limit predictable under the GIL.
        self.run_slot = threading.BoundedSemaphore(1)
        self.request_slots = threading.BoundedSemaphore(8)
        super().__init__(address, Handler)

    def process_request(self, request, client_address):
        if not self.request_slots.acquire(blocking=False):
            try:
                request.settimeout(1)
                request.sendall(b'HTTP/1.0 503 Service Unavailable\r\nContent-Length: 0\r\n\r\n')
            except OSError:
                pass
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except Exception:
            self.request_slots.release()
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.request_slots.release()


class Handler(BaseHTTPRequestHandler):
    server_version = 'MonkeyCPU'

    def setup(self):
        super().setup()
        self.connection.settimeout(5)

    def log_message(self, fmt, *args):
        # Do not log request bodies or secrets; the default access log is enough.
        super().log_message(fmt, *args)

    def respond(self, status, body, content_type='application/json; charset=utf-8'):
        if not isinstance(body, bytes):
            body = json.dumps(body).encode('utf-8')
        try:
            self.connection.settimeout(2)
            self.send_response(status)
            self.send_header('Content-Type', content_type)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-store')
            self.send_header('X-Content-Type-Options', 'nosniff')
            self.send_header('Connection', 'close')
            self.end_headers()
            self.wfile.write(body)
        except OSError:
            pass
        self.close_connection = True

    def do_GET(self):
        if self.path == '/':
            self.respond(200, self.server.page, 'text/html; charset=utf-8')
        elif self.path == '/favicon.ico':
            self.respond(204, b'')
        else:
            self.respond(404, {'error': 'Not found'})

    def do_POST(self):
        if self.path != '/api/run':
            self.respond(404, {'error': 'Not found'})
            return
        lengths = self.headers.get_all('Content-Length', [])
        if len(lengths) != 1 or not lengths[0].isdigit() or self.headers.get('Transfer-Encoding'):
            self.respond(411, {'error': 'A single Content-Length is required'})
            return
        if len(lengths[0]) > 5:
            self.respond(413, {'error': 'Upload must contain 1 to 16384 bytes'})
            return
        length = int(lengths[0])
        if not 1 <= length <= MAX_CODE:
            self.respond(413, {'error': 'Upload must contain 1 to 16384 bytes'})
            return
        if self.headers.get_content_type() != 'application/octet-stream':
            self.respond(415, {'error': 'Upload raw machine code as application/octet-stream'})
            return
        if length % 4:
            self.respond(400, {'error': 'RV32I binaries must contain whole 4-byte instructions'})
            return
        deadline = time.monotonic() + 5
        data = bytearray()
        try:
            while len(data) < length:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError()
                self.connection.settimeout(remaining)
                block = self.rfile.read1(length - len(data))
                if not block:
                    self.respond(400, {'error': 'Incomplete upload'})
                    return
                data.extend(block)
        except (OSError, TimeoutError):
            self.respond(408, {'error': 'Upload deadline reached'})
            return
        if not self.server.run_slot.acquire(blocking=False):
            self.respond(429, {'error': 'Monkey CPU is busy; try again'})
            return
        try:
            result = self.server.run_function(bytes(data), self.server.flag, self.server.broadcaster)
        except Fault as exc:
            self.respond(400, {'error': str(exc)})
        except Exception:
            self.respond(500, {'error': 'Simulation failed'})
        else:
            self.respond(200, result)
        finally:
            self.server.run_slot.release()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=8080)
    args = parser.parse_args()
    try:
        server = Server((args.host, args.port), os.environ.get('FLAG', SAMPLE_FLAG))
    except ValueError as exc:
        parser.error(str(exc))
    with server:
        print('Monkey CPU listening on http://%s:%d' % server.server_address, flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == '__main__':
    main()

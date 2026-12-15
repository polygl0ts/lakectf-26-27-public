from concurrent.futures import ThreadPoolExecutor
import http.client
import json
from pathlib import Path
import socket
import struct
import sys
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parent.parent
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'deploy'))
from gnu import assemble
from programs import OUTPUT_EXAMPLE, RECEIVER
from web.server import SAMPLE_FLAG, Server


class QuietServer(Server):
    def handle_error(self, request, client_address):
        raise


class HTTPTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = QuietServer(('127.0.0.1', 0), SAMPLE_FLAG)
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()
        cls.thread.join()

    def request(self, method='POST', path='/api/run', body=None, headers=None):
        conn = http.client.HTTPConnection(*self.server.server_address, timeout=15)
        conn.request(method, path, body=body, headers=headers or {'Content-Type': 'application/octet-stream'})
        response = conn.getresponse()
        status, data = response.status, response.read()
        conn.close()
        return status, data

    def test_page_and_successful_upload(self):
        status, page = self.request('GET', '/')
        self.assertEqual(status, 200)
        self.assertIn(b'Monkey CPU', page)
        self.assertNotIn(SAMPLE_FLAG.encode(), page)
        code = assemble(OUTPUT_EXAMPLE)
        status, data = self.request(body=code)
        result = json.loads(data)
        self.assertEqual(status, 200)
        self.assertEqual(result['output'][:2], [0x12345678, 0x00434241])
        self.assertEqual(set(result), {'status', 'cycles', 'output'})

    def test_reference_solver_over_http(self):
        status, data = self.request(body=assemble(RECEIVER))
        result = json.loads(data)
        self.assertEqual(status, 200)
        self.assertEqual(struct.pack('<16I', *result['output']).rstrip(b'\0').decode(), SAMPLE_FLAG)
        self.assertNotIn(b'flag', data)

    def test_bad_uploads_faults_and_limit(self):
        for code, expected in ((b'', 413), (b'\0', 400), (b'\0' * 16388, 413),
                               (bytes.fromhex('ffffffff'), 400)):
            with self.subTest(code=code[:8]):
                self.assertEqual(self.request(body=code)[0], expected)
        self.assertEqual(self.request(body=b'abcd', headers={'Content-Type': 'text/plain'})[0], 415)
        self.assertEqual(self.request('GET', '/flag.txt')[0], 404)
        self.assertEqual(self.request('POST', '/wrong', b'abcd')[0], 404)
        for code, expected in (('li a7, 2\necall', 'fault'), ('loop: j loop', 'limit')):
            status, data = self.request(body=assemble(code))
            self.assertEqual(status, 200)
            self.assertEqual(json.loads(data)['status'], expected)

    def test_concurrency_is_bounded_and_state_is_fresh(self):
        code = assemble('li a7, 1\necall')
        self.server.run_slot.acquire()
        try:
            self.assertEqual(self.request(body=code)[0], 429)
        finally:
            self.server.run_slot.release()
        for _ in range(3):
            self.assertEqual(json.loads(self.request(body=code)[1])['output'], [0] * 16)
        with ThreadPoolExecutor(max_workers=4) as pool:
            results = list(pool.map(lambda _: self.request(body=code), range(8)))
        self.assertTrue(all(status in (200, 429) for status, _ in results))
        for status, body in results:
            if status == 200:
                self.assertEqual(json.loads(body)['output'], [0] * 16)

    def raw_upload(self, headers, data=b'', half_close=False):
        with socket.create_connection(self.server.server_address, timeout=10) as sock:
            sock.sendall(b'POST /api/run HTTP/1.0\r\n' + headers + b'\r\n' + data)
            if half_close:
                sock.shutdown(socket.SHUT_WR)
            with sock.makefile('rb') as stream:
                line = stream.readline()
                stream.read()
                return int(line.split()[1])

    def test_truncated_timeout_and_bad_framing(self):
        headers = b'Content-Type: application/octet-stream\r\nContent-Length: 4\r\n'
        self.assertEqual(self.raw_upload(headers, b'xx', True), 400)
        start = time.monotonic()
        self.assertEqual(self.raw_upload(headers, b'xx'), 408)
        self.assertLess(time.monotonic() - start, 8)
        self.assertEqual(self.raw_upload(b'Content-Type: application/octet-stream\r\n'), 411)
        self.assertEqual(self.raw_upload(b'Content-Length: 4\r\nContent-Length: 4\r\n'), 411)
        self.assertEqual(self.raw_upload(b'Content-Length: 99999999999999999999999999\r\n'), 413)

    def test_flag_configuration_validation(self):
        for flag in ('', 'a' * 65, '\u732b' * 22):
            with self.assertRaises(ValueError):
                Server(('127.0.0.1', 0), flag)


if __name__ == '__main__':
    unittest.main()

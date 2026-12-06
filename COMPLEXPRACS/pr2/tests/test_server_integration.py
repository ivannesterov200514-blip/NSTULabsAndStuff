import concurrent.futures
import os
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path


HELLO = 0x0001
AUTH = 0x0002
PING = 0x0003
QUIT = 0x0004
CREATE = 0x0101
GET = 0x0102
LIST = 0x0103
START_NEXT = 0x0104
COMPLETE = 0x0105
FAIL = 0x0106
CANCEL = 0x0107
STATS = 0x0108


def short_string(value):
    value = value.encode("utf-8")
    return struct.pack("!H", len(value)) + value


def long_string(value):
    value = value.encode("utf-8")
    return struct.pack("!I", len(value)) + value


def frame(command, request_id, payload=b""):
    return struct.pack("!4sBBHQI", b"TSK1", 1, 1, command, request_id, len(payload)) + payload


def recv_all(connection, count):
    result = bytearray()
    while len(result) < count:
        part = connection.recv(count - len(result))
        if not part:
            raise ConnectionError("Connection closed before frame was received")
        result.extend(part)
    return bytes(result)


def receive(connection):
    header = recv_all(connection, 20)
    magic, version, kind, command, request_id, length = struct.unpack("!4sBBHQI", header)
    assert magic == b"TSK1" and version == 1
    return kind, command, request_id, recv_all(connection, length)


def request(connection, command, request_id, payload=b""):
    connection.sendall(frame(command, request_id, payload))
    response = receive(connection)
    assert response[1] == command and response[2] == request_id
    return response


def new_connection(port):
    connection = socket.create_connection(("127.0.0.1", port), timeout=3)
    connection.settimeout(4)
    hello = request(connection, HELLO, 1, b"\x01")
    assert hello[0] == 2 and hello[3] == b"\x01"
    return connection


def create_task(connection, request_id, label):
    payload = short_string("email") + b"\x46" + long_string(label)
    response = request(connection, CREATE, request_id, payload)
    if response[0] != 2:
        return response[0], None
    length = struct.unpack("!H", response[3][:2])[0]
    return response[0], response[3][2:2 + length].decode()


class ServerIntegrationTest(unittest.TestCase):
    binary = None

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.state_file = str(Path(self.folder.name) / "tasks.dat")
        self.process = None
        self.port = None

    def start_server(self, *options):
        if self.process is not None:
            self.stop_server()

        port_socket = socket.socket()
        port_socket.bind(("127.0.0.1", 0))
        self.port = port_socket.getsockname()[1]
        port_socket.close()

        command = [self.binary, "--host", "127.0.0.1", "--port", str(self.port), "--state-file", self.state_file,
                   "--log-level", "error", "--client-timeout", "2", "--shutdown-timeout", "1"] + list(options)
        self.process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        self.addCleanup(self.stop_server)

        for _ in range(100):
            if self.process.poll() is not None:
                raise AssertionError("Server exited during startup: " + self.process.stderr.read().decode(errors="replace"))
            try:
                connection = socket.create_connection(("127.0.0.1", self.port), timeout=0.1)
                connection.close()
                return
            except OSError:
                time.sleep(0.03)
        self.fail("Server did not start listening")

    def stop_server(self):
        if self.process is None:
            return
        process = self.process
        self.process = None
        if process.poll() is None:
            process.send_signal(signal.SIGINT)
            try:
                process.wait(timeout=6)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=3)
                self.fail("Server did not stop after SIGINT")
        if process.stderr:
            process.stderr.close()

    def test_open_commands_and_restart(self):
        self.start_server("--open")
        with new_connection(self.port) as connection:
            self.assertEqual(request(connection, PING, 2)[0], 2)
            kind, task_id = create_task(connection, 3, "send report")
            self.assertEqual(kind, 2)
            self.assertEqual(task_id, "1")
            result = request(connection, LIST, 4, b"\x00")
            self.assertEqual(result[0], 2)
            self.assertEqual(struct.unpack("!I", result[3][:4])[0], 1)
            self.assertEqual(request(connection, STATS, 5)[0], 2)
            self.assertEqual(request(connection, QUIT, 6)[0], 2)

        self.stop_server()
        self.assertTrue(Path(self.state_file).exists())
        self.start_server("--open")
        with new_connection(self.port) as connection:
            result = request(connection, GET, 2, short_string("1"))
            self.assertEqual(result[0], 2)
            self.assertEqual(result[3][2:3], b"1")
            self.assertEqual(create_task(connection, 3, "second task"), (2, "2"))

    def test_protected_authorization(self):
        token_path = Path(self.folder.name) / "tokens.txt"
        token_path.write_text("# comment\n\nsecret-token\n", encoding="utf-8")
        self.start_server("--protected", str(token_path))

        with new_connection(self.port) as connection:
            self.assertEqual(request(connection, PING, 2)[0], 2)
            self.assertEqual(create_task(connection, 3, "denied")[0], 3)
            self.assertEqual(request(connection, AUTH, 4, short_string("wrong"))[0], 3)
            self.assertEqual(request(connection, AUTH, 5, short_string("secret-token"))[0], 2)
            self.assertEqual(create_task(connection, 6, "allowed"), (2, "1"))
            self.assertEqual(request(connection, AUTH, 7, short_string("secret-token"))[0], 3)

        with new_connection(self.port) as connection:
            for i in range(2, 5):
                result = request(connection, AUTH, i, short_string("wrong"))
                self.assertEqual(result[0], 3)
                self.assertEqual(struct.unpack("!H", result[3][:2])[0], 5)
            self.assertEqual(connection.recv(1), b"")

    def test_state_transitions_and_restart(self):
        self.start_server("--open")
        with new_connection(self.port) as connection:
            for i in range(1, 4):
                self.assertEqual(create_task(connection, i + 1, "job " + str(i)), (2, str(i)))

            running = request(connection, START_NEXT, 5)
            self.assertEqual(running[0], 2)
            self.assertEqual(request(connection, COMPLETE, 6, short_string("1"))[0], 2)
            self.assertEqual(request(connection, START_NEXT, 7)[0], 2)
            self.assertEqual(request(connection, FAIL, 8, short_string("2") + short_string("error"))[0], 2)
            self.assertEqual(request(connection, CANCEL, 9, short_string("3"))[0], 2)
            rejected = request(connection, CANCEL, 10, short_string("1"))
            self.assertEqual(rejected[0], 3)
            self.assertEqual(struct.unpack("!H", rejected[3][:2])[0], 7)

        self.stop_server()
        self.start_server("--open")
        with new_connection(self.port) as connection:
            for i in range(1, 4):
                self.assertEqual(request(connection, GET, i + 1, short_string(str(i)))[0], 2)
            stats = request(connection, STATS, 6)
            self.assertEqual(struct.unpack("!Q", stats[3][:8])[0], 3)
            self.assertEqual(request(connection, START_NEXT, 7)[0], 3)

    def test_restart_after_forced_stop(self):
        self.start_server("--open")
        with new_connection(self.port) as connection:
            self.assertEqual(create_task(connection, 2, "persist before shutdown"), (2, "1"))

        self.process.kill()
        self.process.wait(timeout=3)
        self.stop_server()
        self.start_server("--open")
        with new_connection(self.port) as connection:
            self.assertEqual(request(connection, GET, 2, short_string("1"))[0], 2)

    def test_fragmented_and_pipelined_frames(self):
        self.start_server("--open")
        with socket.create_connection(("127.0.0.1", self.port), timeout=4) as connection:
            connection.settimeout(4)
            hello = frame(HELLO, 1, b"\x01")
            for part in hello:
                connection.sendall(bytes([part]))
            self.assertEqual(receive(connection)[0], 2)
            connection.sendall(frame(PING, 2) + frame(STATS, 3))
            self.assertEqual(receive(connection)[1], PING)
            self.assertEqual(receive(connection)[1], STATS)

    def test_concurrent_start_next(self):
        self.start_server("--open")
        with new_connection(self.port) as connection:
            self.assertEqual(create_task(connection, 2, "one task"), (2, "1"))

        def start():
            with new_connection(self.port) as connection:
                result = request(connection, START_NEXT, 2)
                if result[0] == 2:
                    length = struct.unpack("!H", result[3][:2])[0]
                    return result[0], result[3][2:2 + length]
                return result[0], None

        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            results = list(pool.map(lambda _: start(), range(8)))

        self.assertEqual(sum(kind == 2 for kind, _ in results), 1)
        self.assertEqual({value for kind, value in results if kind == 2}, {b"1"})

    def test_payload_limit_and_shutdown(self):
        self.start_server("--open", "--max-payload", "64")
        with new_connection(self.port) as connection:
            connection.sendall(frame(CREATE, 2, b"x" * 65))
            response = receive(connection)
            self.assertEqual(response[0], 3)
            self.assertEqual(struct.unpack("!H", response[3][:2])[0], 9)

        idle = new_connection(self.port)
        self.stop_server()
        idle.close()
        self.assertTrue(Path(self.state_file).exists())

    def test_corrupted_state_is_rejected(self):
        Path(self.state_file).write_text("invalid state contents", encoding="utf-8")
        result = subprocess.run([self.binary, "--host", "127.0.0.1", "--state-file", self.state_file], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=5)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(Path(self.state_file).read_text(encoding="utf-8"), "invalid state contents")

    def test_invalid_configuration(self):
        for options in [("--port", "70000"), ("--state-file", str(Path(self.folder.name) / "wrong.bin")),
                        ("--log-level", "no"), ("--shutdown-timeout", "0")]:
            with self.subTest(options=options):
                result = subprocess.run([self.binary, *options], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=5)
                self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("Usage: python3 test_server_integration.py /path/to/server_app")
    ServerIntegrationTest.binary = os.path.abspath(sys.argv.pop(1))
    unittest.main()

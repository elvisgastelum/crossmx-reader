"""The wireless update script, run in process against a fake device."""
import contextlib
import errno
import hashlib
import hmac
import io
import json
import math
import os
from pathlib import Path
import re
import secrets
import shutil
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from unittest import mock
from urllib.parse import parse_qs, urlsplit

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import wireless_update

E = wireless_update.ExitCode
SCRIPT = ROOT / "scripts/wireless_update.py"
VECTORS = json.loads((ROOT / "test/wireless_update/vectors.json").read_text())
SECRET = bytes.fromhex(VECTORS["derive"][0]["secret"])
COMPUTER_ID = VECTORS["derive"][0]["computerId"]
COMPUTER_ID_2 = VECTORS["derive"][1]["computerId"]
DEVICE_ID = "a1" * 32
OTHER_ID = "b2" * 32
TAG = b"CROSSPOINT-BOARD-V1:%s;"

# code -> (HTTP status, exit code)
ERRORS = {
    "bad_request": (400, E.UPLOAD_FAILED),
    "upload_aborted": (400, E.UPLOAD_FAILED),
    "denied": (403, E.DENIED),
    "bad_token": (403, E.UPLOAD_FAILED),
    "busy": (409, E.BUSY),
    "timed_out": (410, E.TIMED_OUT),
    "too_large": (413, E.NO_ROOM),
    "wrong_board": (422, E.WRONG_BOARD),
    "bad_hash": (422, E.UPLOAD_FAILED),
    "rate_limited": (429, E.BUSY),
    "not_ready": (503, E.NOT_READY),
    "no_sd": (503, E.NO_ROOM),
    "not_enough_space": (507, E.NO_ROOM),
}
# Codes the contract allows at each route (bad_proof has its own tests).
ROUTE_CODES = {
    "request": ("bad_request", "busy", "rate_limited", "not_ready"),
    "poll": ("bad_request", "denied", "timed_out"),
    "nonce": ("bad_request", "busy", "rate_limited", "not_ready"),
    "upload": ("upload_aborted", "bad_request", "bad_token", "busy", "too_large",
               "wrong_board", "bad_hash", "not_ready", "no_sd", "not_enough_space"),
}
BY_STATUS = {
    400: E.UPLOAD_FAILED, 403: E.DENIED, 409: E.BUSY, 410: E.TIMED_OUT,
    413: E.NO_ROOM, 418: E.UPLOAD_FAILED, 429: E.BUSY, 500: E.UPLOAD_FAILED,
    503: E.NOT_READY, 507: E.NO_ROOM,
}
ROUTES = {
    ("GET", "/api/status"): "status",
    ("POST", "/api/update/request"): "request",
    ("GET", "/api/update/request"): "poll",
    ("POST", "/api/update/nonce"): "nonce",
    ("POST", "/api/update/upload"): "upload",
}


def derive(computer_id):
    return hmac.new(SECRET, computer_id.encode(), hashlib.sha256).digest()


def expected_proof(key, nonce_hex, sha_hex, size, board):
    message = (bytes.fromhex(nonce_hex) + bytes.fromhex(sha_hex)
               + struct.pack(">Q", size) + bytes([len(board)]) + board.encode())
    return hmac.new(key, message, hashlib.sha256).hexdigest()


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"

    def log_message(self, *args):
        pass

    def do_GET(self):
        self.serve("GET")

    def do_POST(self):
        self.serve("POST")

    def serve(self, method):
        try:
            self.serve_request(method)
        except OSError:
            pass

    def body(self):
        if self._body is None:
            self._body = self.rfile.read(int(self.headers.get("Content-Length") or 0))
        return self._body

    def reply(self, status, obj):
        data = json.dumps(obj).encode()
        self.send_raw(status, data, "application/json")

    def send_raw(self, status, data, ctype):
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def serve_request(self, method):
        dev = self.dev = self.server.dev
        self._body = None
        url = urlsplit(self.path)
        route = ROUTES.get((method, url.path))
        self.query = {k: v[0] for k, v in parse_qs(url.query).items()}
        data = None
        if route != "upload":
            try:
                data = json.loads(self.body() or b"null")
            except ValueError:
                pass
        with dev.lock:
            dev.requests.append({"route": route, "method": method, "path": url.path,
                                 "query": self.query, "json": data,
                                 "origin": self.headers.get("Origin")})
            queue = dev.script.get(route)
            step = queue.pop(0) if queue else None
        self.json = data
        if route is None:
            return self.reply(404, {"error": "not_found"})
        if self.headers.get("Origin") is not None:
            return self.reply(403, {"error": "denied"})
        if step:
            return self.scripted(step)
        getattr(self, "r_" + route)()

    def scripted(self, step):
        dev = self.dev
        kind = step[0]
        if kind == "json":
            if self.path.startswith("/api/update/upload"):
                self.body()
            self.reply(step[1], step[2])
        elif kind == "raw":
            self.send_raw(step[1], step[2], "text/html")
        elif kind == "hang":
            dev.release.wait(30)
        elif kind == "half":
            self.wfile.write(b'HTTP/1.0 200 OK\r\nContent-Length: 500\r\n\r\n{"state": ')
            dev.release.wait(30)
        elif kind == "drip":
            for byte in b"HTTP/1.0 200 OK\r\nX-Pad: " + b"a" * 5000:
                self.wfile.write(bytes([byte]))
                if dev.release.wait(0.1):
                    return
        elif kind == "cut":
            self.rfile.read(int(self.headers.get("Content-Length") or 0) // 2)
        elif kind == "readclose":
            self.body()
        elif kind == "early":
            self.reply(step[1], step[2])
            self.connection.shutdown(socket.SHUT_WR)
            self.connection.settimeout(0.5)
            end = time.monotonic() + 5
            try:
                while time.monotonic() < end and self.connection.recv(65536):
                    pass
            except OSError:
                pass

    def r_status(self):
        dev = self.dev
        body = {}
        if dev.device_id and self.query.get("plugin") == "wireless-update":
            body["deviceId"] = dev.device_id
        if dev.wu is not None:
            body["wirelessUpdate"] = dev.wu
        self.reply(200, body)

    def r_request(self):
        dev = self.dev
        dev.request_id = secrets.token_hex(16)
        dev.started = time.monotonic()
        dev.polls = 0
        dev.handed = False
        self.reply(200, {"state": "pending", "requestId": dev.request_id,
                         "code": "K7QX", "expiresIn": dev.expires_in})

    def r_poll(self):
        dev = self.dev
        if self.query.get("id") != dev.request_id:
            return self.reply(410, {"error": "timed_out"})
        dev.polls += 1
        left = max(0, math.ceil(dev.started + dev.expires_in - time.monotonic()))
        decision = dev.decision
        if decision == "pending" or dev.polls <= dev.pending_polls:
            return self.reply(200, {"state": "pending", "expiresIn": left})
        if decision == "denied":
            return self.reply(403, {"error": "denied"})
        if decision == "timed_out":
            return self.reply(410, {"error": "timed_out"})
        trust = "always" if decision == "always" else "once"
        if dev.handed or decision == "handed":
            return self.reply(200, {"state": "approved", "trust": trust})
        dev.handed = True
        if decision == "once":
            dev.token = secrets.token_hex(16)
            dev.tokens.add(dev.token)
            return self.reply(200, {"state": "approved", "trust": "once",
                                    "token": dev.token, "expiresIn": 60})
        dev.trusted.add(dev.grant_id)
        self.reply(200, {"state": "approved", "trust": "always",
                         "computerId": dev.grant_id, "key": derive(dev.grant_id).hex()})

    def r_nonce(self):
        dev = self.dev
        cid = self.json.get("computerId") if isinstance(self.json, dict) else None
        if cid is None:
            return self.reply(400, {"error": "bad_request"})
        if cid not in dev.trusted:
            return self.reply(403, {"error": "bad_proof"})
        nonce = secrets.token_hex(16)
        dev.nonces[nonce] = cid
        self.reply(200, {"nonce": nonce, "expiresIn": 60})

    def r_upload(self):
        dev = self.dev
        q = self.query
        data = self.body()
        proof = [k in q for k in ("computerId", "nonce", "proof")]
        if ("size" not in q or "board" not in q or ("token" in q) == any(proof)
                or (any(proof) and not (all(proof) and "sha256" in q))):
            return self.reply(400, {"error": "bad_request"})
        if "token" in q:
            if q["token"] not in dev.tokens:
                return self.reply(403, {"error": "bad_token"})
            dev.tokens.discard(q["token"])
        else:
            cid = dev.nonces.pop(q["nonce"], None)
            try:
                want = expected_proof(derive(cid), q["nonce"], q["sha256"],
                                      int(q["size"]), q["board"])
            except (TypeError, ValueError):
                want = None
            if (cid != q["computerId"] or cid not in dev.trusted or want is None
                    or not hmac.compare_digest(want, q["proof"])):
                return self.reply(403, {"error": "bad_proof"})
        if q["board"] != dev.wu["board"]:
            return self.reply(422, {"error": "wrong_board"})
        found = re.search(r'boundary="?([^";]+)', self.headers.get("Content-Type", ""))
        try:
            start = data.index(b"\r\n\r\n") + 4
            end = data.rindex(b"\r\n--" + found.group(1).encode())
        except (ValueError, AttributeError):
            return self.reply(400, {"error": "bad_request"})
        file = data[start:end]
        if str(len(file)) != q["size"]:
            return self.reply(400, {"error": "upload_aborted"})
        sha = hashlib.sha256(file).hexdigest()
        if "sha256" in q and q["sha256"] != sha:
            return self.reply(422, {"error": "bad_hash"})
        dev.uploads.append({"file": file, "query": q})
        self.reply(200, {"state": "staged", "size": len(file), "sha256": sha})


class Device:
    def __init__(self, device_id=DEVICE_ID, grant_id=COMPUTER_ID):
        self.device_id = device_id
        self.grant_id = grant_id
        self.wu = {"protocol": 1, "board": "x4", "slotSize": 6553600,
                   "sdPresent": True, "sdFree": 1 << 30}
        self.decision = "once"
        self.expires_in = 60
        self.pending_polls = 1
        self.requests = []
        self.script = {}
        self.trusted = set()
        self.nonces = {}
        self.tokens = set()
        self.uploads = []
        self.request_id = None
        self.token = None
        self.release = threading.Event()
        self.lock = threading.Lock()
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.dev = self
        self.host = "127.0.0.1:%d" % self.server.server_address[1]
        self.thread = threading.Thread(target=self.server.serve_forever,
                                       kwargs={"poll_interval": 0.05}, daemon=True)
        self.thread.start()

    def stop(self):
        self.release.set()
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(5)

    def of(self, route):
        return [r for r in self.requests if r["route"] == route]

    def api(self):
        return [r for r in self.requests if r["path"].startswith("/api/update")]


class WirelessUpdateScriptTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.tmp = Path(tmp.name)
        self.cfg = self.tmp / "config"
        self.keys = self.cfg / "keys"
        for patcher in (
            mock.patch.dict(os.environ, {"CROSSPOINT_CONFIG_DIR": str(self.cfg)}),
            mock.patch.object(wireless_update, "POLL_INTERVAL", 0.01),
            mock.patch.object(wireless_update, "EXPIRY_GRACE", 0.05),
        ):
            patcher.start()
            self.addCleanup(patcher.stop)
        self.fw = self.make_fw()
        self.fw_bytes = self.fw.read_bytes()
        self.start_device()

    def make_fw(self, board="x4", size=4096, name="fw.bin", tag=True):
        data = bytearray(b"\xe9" + (bytes(range(256)) * (size // 256 + 1))[:size - 1])
        if tag:
            text = TAG % board.encode()
            data[16:16 + len(text)] = text
        path = self.tmp / name
        path.write_bytes(bytes(data))
        return path

    def start_device(self, **kwargs):
        dev = Device(**kwargs)
        self.addCleanup(lambda: self.assertEqual(
            [r for r in dev.requests if r["origin"]], []))
        self.addCleanup(dev.stop)
        self.dev = dev
        return dev

    def reset_cfg(self):
        shutil.rmtree(self.cfg, ignore_errors=True)

    def store_key(self, device_id=DEVICE_ID, cid=COMPUTER_ID, trusted=True):
        self.keys.mkdir(parents=True, exist_ok=True)
        path = self.keys / (device_id + ".json")
        path.write_text(json.dumps({"computerId": cid, "key": derive(cid).hex()}))
        if os.name == "posix":
            self.keys.chmod(0o700)
            path.chmod(0o600)
        if trusted:
            self.dev.trusted.add(cid)
        return path

    def main(self, argv):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = wireless_update.main([str(a) for a in argv])
        return code, out.getvalue(), err.getvalue()

    def run_script(self, *extra, fw=None, config=None):
        argv = [fw or self.fw, "--host", self.dev.host,
                "--config-dir", config or self.cfg, *extra]
        return self.main(argv)

    def assert_no_api(self):
        self.assertEqual(self.dev.api(), [])

    def test_proof_vectors(self):
        for i, v in enumerate(VECTORS["proof"]):
            with self.subTest(vector=i):
                got = wireless_update.compute_proof(
                    bytes.fromhex(v["key"]), bytes.fromhex(v["nonce"]),
                    bytes.fromhex(v["fileSha256"]), v["size"], v["board"])
                self.assertEqual(got, v["proof"])
                self.assertEqual(expected_proof(
                    bytes.fromhex(v["key"]), v["nonce"], v["fileSha256"],
                    v["size"], v["board"]), v["proof"])
        self.assertEqual(derive(COMPUTER_ID).hex(), VECTORS["derive"][0]["key"])

    def test_trust_once(self):
        code, out, err = self.run_script("--name", "unit laptop")
        self.assertEqual(code, E.SENT, err)
        self.assertIn("K7QX", out)
        self.assertNotIn("installed", (out + err).lower())
        self.assertEqual(self.dev.uploads[0]["file"], self.fw_bytes)
        q = self.dev.uploads[0]["query"]
        self.assertEqual(q["token"], self.dev.token)
        self.assertEqual(q["size"], str(len(self.fw_bytes)))
        self.assertEqual(q["board"], "x4")
        for name in ("proof", "nonce", "computerId"):
            self.assertNotIn(name, q)
        request = self.dev.of("request")[0]
        self.assertEqual(request["json"], {"kind": "script", "name": "unit laptop"})
        self.assertEqual(self.dev.of("poll")[0]["query"]["id"], self.dev.request_id)
        self.assertEqual(list(self.cfg.rglob("*")), [])
        for secret in (self.dev.token, self.dev.request_id):
            self.assertNotIn(secret, out + err)

    def test_trust_always(self):
        self.dev.decision = "always"
        code, out, err = self.run_script()
        self.assertEqual(code, E.SENT, err)
        key_hex = derive(COMPUTER_ID).hex()
        path = self.keys / (DEVICE_ID + ".json")
        stored = json.loads(path.read_text())
        self.assertEqual((stored["computerId"], stored["key"]), (COMPUTER_ID, key_hex))
        self.assertEqual(os.listdir(self.keys), [path.name])
        if os.name == "posix":
            self.assertEqual(path.stat().st_mode & 0o777, 0o600)
            self.assertEqual(self.keys.stat().st_mode & 0o777, 0o700)
        q = self.dev.uploads[0]["query"]
        self.assertNotIn("token", q)
        self.assertEqual(q["computerId"], COMPUTER_ID)
        self.assertEqual(q["sha256"], hashlib.sha256(self.fw_bytes).hexdigest())
        for secret in (key_hex, self.dev.request_id):
            self.assertNotIn(secret, out + err)
        self.dev.requests.clear()
        code, out, err = self.run_script()
        self.assertEqual(code, E.SENT, err)
        self.assertEqual(len(self.dev.of("request")), 0)
        self.assertEqual(len(self.dev.of("poll")), 0)
        self.assertEqual(len(self.dev.of("nonce")), 1)
        self.assertEqual(len(self.dev.uploads), 2)
        self.assertNotIn(key_hex, out + err)

    def test_key_is_per_device(self):
        other = self.store_key(OTHER_ID)
        before = other.read_text()
        code, _, err = self.run_script()
        self.assertEqual(code, E.SENT, err)
        self.assertEqual(len(self.dev.of("request")), 1)
        self.assertEqual(len(self.dev.of("nonce")), 0)
        self.assertEqual(other.read_text(), before)

    def test_two_devices_two_key_files(self):
        self.reset_cfg()
        for device_id, cid in ((DEVICE_ID, COMPUTER_ID), (OTHER_ID, COMPUTER_ID_2)):
            dev = self.start_device(device_id=device_id, grant_id=cid)
            dev.decision = "always"
            code, _, err = self.run_script()
            self.assertEqual(code, E.SENT, err)
        self.assertEqual(sorted(os.listdir(self.keys)),
                         sorted([DEVICE_ID + ".json", OTHER_ID + ".json"]))
        for device_id, cid in ((DEVICE_ID, COMPUTER_ID), (OTHER_ID, COMPUTER_ID_2)):
            stored = json.loads((self.keys / (device_id + ".json")).read_text())
            self.assertEqual((stored["computerId"], stored["key"]), (cid, derive(cid).hex()))

    def test_revoked_computer_at_nonce(self):
        path = self.store_key(trusted=False)
        code, _, err = self.run_script()
        self.assertEqual(code, E.SENT, err)
        self.assertEqual(len(self.dev.of("nonce")), 1)
        self.assertEqual(len(self.dev.of("request")), 1)
        self.assertFalse(path.exists())

    def test_bad_proof_at_upload_once_retries(self):
        path = self.store_key()
        self.dev.script["upload"] = [("json", 403, {"error": "bad_proof"})]
        code, _, err = self.run_script()
        self.assertEqual(code, E.SENT, err)
        self.assertEqual(len(self.dev.of("nonce")), 2)
        self.assertEqual(len(self.dev.of("request")), 0)
        self.assertTrue(path.exists())

    def test_bad_proof_twice_with_stored_key_asks_again(self):
        path = self.store_key()
        self.dev.script["upload"] = [("json", 403, {"error": "bad_proof"})] * 2
        code, _, err = self.run_script()
        self.assertEqual(code, E.SENT, err)
        self.assertEqual(len(self.dev.of("nonce")), 2)
        self.assertEqual(len(self.dev.of("request")), 1)
        self.assertFalse(path.exists())

    def test_bad_proof_twice_with_new_key_fails(self):
        self.dev.decision = "always"
        self.dev.script["upload"] = [("json", 403, {"error": "bad_proof"})] * 2
        code, _, _ = self.run_script()
        self.assertEqual(code, E.UPLOAD_FAILED)
        self.assertEqual(len(self.dev.of("request")), 1)
        self.assertFalse((self.keys / (DEVICE_ID + ".json")).exists())

    def test_local_refusals_ask_nothing(self):
        size = len(self.fw_bytes)
        cases = [
            ("no capability", None, E.NO_CAPABILITY),
            ("protocol 2", {"protocol": 2}, E.NO_CAPABILITY),
            ("bigger than slot", {"slotSize": size - 1}, E.NO_ROOM),
            ("no sd", {"sdPresent": False}, E.NO_ROOM),
            ("sd too small", {"sdFree": size - 1}, E.NO_ROOM),
        ]
        for name, change, expected in cases:
            with self.subTest(name):
                dev = self.start_device()
                if change is None:
                    dev.wu = None
                else:
                    dev.wu.update(change)
                self.assertEqual(self.run_script()[0], expected)
                self.assertEqual(dev.api(), [])
        with self.subTest("wrong board tag"):
            dev = self.start_device()
            fw = self.make_fw(board="x4pro", name="pro.bin")
            self.assertEqual(self.run_script(fw=fw)[0], E.WRONG_BOARD)
            self.assertEqual(dev.api(), [])
        with self.subTest("size equals slot"):
            self.start_device().wu["slotSize"] = size
            code, _, err = self.run_script()
            self.assertEqual(code, E.SENT, err)

    def test_board_option(self):
        fw = self.make_fw(name="plain.bin", tag=False)
        code, _, err = self.run_script("--board", "x4", fw=fw)
        self.assertEqual(code, E.SENT, err)
        self.start_device()
        self.assertEqual(self.run_script("--board", "x4pro", fw=fw)[0], E.WRONG_BOARD)
        self.assert_no_api()

    def test_device_error_codes(self):
        for route, codes in ROUTE_CODES.items():
            for code in codes:
                with self.subTest(route=route, code=code):
                    self.reset_cfg()
                    dev = self.start_device()
                    if route == "nonce":
                        self.store_key()
                    status, expected = ERRORS[code]
                    dev.script[route] = [("json", status, {"error": code})]
                    self.assertEqual(self.run_script()[0], expected)

    def test_unknown_code_uses_http_status(self):
        for route in ("request", "upload"):
            for status, expected in BY_STATUS.items():
                with self.subTest(route=route, status=status):
                    dev = self.start_device()
                    dev.script[route] = [("json", status, {"error": "mystery"})]
                    self.assertEqual(self.run_script()[0], expected)

    def test_unreachable_device(self):
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        self.dev.host = "127.0.0.1:%d" % port
        code, _, err = self.run_script()
        self.assertEqual(code, E.NOT_READY)
        for text in ("File Transfer", "Join a Network", "Create Hotspot"):
            self.assertIn(text, err)

    def test_bad_status_answer(self):
        for step in (("raw", 404, b"not found"), ("raw", 200, b"<html>hi</html>"),
                     ("json", 404, {"error": "not_found"})):
            with self.subTest(step=step[:2]):
                dev = self.start_device()
                dev.script["status"] = [step]
                self.assertEqual(self.run_script()[0], E.NOT_READY)
                self.assertEqual(dev.api(), [])

    def test_owner_never_answers(self):
        self.dev.decision = "pending"
        self.dev.expires_in = 1
        start = time.monotonic()
        self.assertEqual(self.run_script()[0], E.TIMED_OUT)
        self.assertLess(time.monotonic() - start, 10)

    def test_upload_failures(self):
        fw = self.make_fw(size=1_000_000, name="big.bin")
        wrong = {"state": "staged", "size": 1_000_000, "sha256": "00" * 32}
        cases = [
            ("cut off", ("cut",), E.UPLOAD_FAILED),
            ("early busy", ("early", 409, {"error": "busy"}), E.BUSY),
            ("read then close", ("readclose",), E.UPLOAD_FAILED),
            ("other sha256", ("json", 200, wrong), E.UPLOAD_FAILED),
        ]
        for name, step, expected in cases:
            with self.subTest(name):
                dev = self.start_device()
                dev.script["upload"] = [step]
                self.assertEqual(self.run_script(fw=fw)[0], expected)

    def test_answer_is_read_after_a_failed_send(self):
        self.dev.script["upload"] = [("early", 409, {"error": "busy"})]
        send = socket.socket.sendall

        def failing_sendall(sock, data, *args):
            if bytes(data[:1]) == b"\xe9":
                time.sleep(0.2)
                raise OSError(errno.EPROTOTYPE, "Protocol wrong type for socket")
            return send(sock, data, *args)

        with mock.patch.object(socket.socket, "sendall", failing_sendall), \
                mock.patch.object(wireless_update.select, "select", return_value=([], [], [])):
            self.assertEqual(self.run_script()[0], E.BUSY)

    def test_unexpected_error_hides_its_message(self):
        with mock.patch.object(wireless_update, "send", side_effect=RuntimeError("private")):
            code, out, err = self.run_script()
        self.assertEqual(code, E.UNEXPECTED)
        self.assertNotIn("private", out + err)

    def test_whole_run_timeout(self):
        cases = [
            ("hanging status", "status", ("hang",)),
            ("dripping reply", "status", ("drip",)),
            ("half a reply", "status", ("half",)),
            ("no reply to the upload", "upload", ("hang",)),
            ("long pending request", None, None),
        ]
        for name, route, step in cases:
            with self.subTest(name):
                dev = self.start_device()
                if route:
                    dev.script[route] = [step]
                else:
                    dev.decision = "pending"
                    dev.expires_in = 3600
                start = time.monotonic()
                code = self.run_script("--timeout", "0.5", "--io-timeout", "30")[0]
                self.assertEqual(code, E.OVERALL_TIMEOUT)
                self.assertLess(time.monotonic() - start, 5)
        with self.subTest("io timeout"):
            dev = self.start_device()
            dev.script["status"] = [("hang",)]
            start = time.monotonic()
            code = self.run_script("--timeout", "30", "--io-timeout", "0.3")[0]
            self.assertEqual(code, E.NOT_READY)
            self.assertLess(time.monotonic() - start, 5)

    def test_usage_errors(self):
        empty = self.tmp / "empty.bin"
        empty.write_bytes(b"")
        no_magic = self.tmp / "nomagic.bin"
        no_magic.write_bytes(b"\x00" + TAG % b"x4" + b"\x00" * 100)
        no_tag = self.make_fw(name="notag.bin", tag=False)
        cases = [
            ("missing file", dict(fw=self.tmp / "nope.bin")),
            ("empty file", dict(fw=empty)),
            ("no 0xE9", dict(fw=no_magic)),
            ("no tag, no --board", dict(fw=no_tag)),
            ("unknown option", dict(extra=("--bogus",))),
            ("timeout 0", dict(extra=("--timeout", "0"))),
            ("timeout nan", dict(extra=("--timeout", "nan"))),
            ("config in repository", dict(config=ROOT / "unit-test-config")),
        ]
        for name, kw in cases:
            with self.subTest(name):
                dev = self.start_device()
                code = self.run_script(*kw.get("extra", ()), fw=kw.get("fw"),
                                       config=kw.get("config"))[0]
                self.assertEqual(code, E.USAGE)
                self.assertEqual(dev.requests, [])
        self.assertFalse((ROOT / "unit-test-config").exists())

    def test_help(self):
        code, out, _ = self.main(["--help"])
        self.assertEqual(code, 0)
        self.assertIn("crosspoint.local", out)
        for member in E:
            self.assertRegex(out, r"(?<!\d)%d(?!\d)" % member.value, member.name)

    @unittest.skipIf(sys.platform == "win32", "needs SIGINT")
    def test_ctrl_c(self):
        self.dev.decision = "pending"
        env = dict(os.environ, CROSSPOINT_CONFIG_DIR=str(self.cfg))
        proc = subprocess.Popen(
            [sys.executable, str(SCRIPT), str(self.fw), "--host", self.dev.host,
             "--config-dir", str(self.cfg)],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, env=env)
        self.addCleanup(lambda: proc.poll() is None and proc.kill())
        end = time.monotonic() + 10
        while not self.dev.of("poll") and time.monotonic() < end:
            time.sleep(0.05)
        self.assertTrue(self.dev.of("poll"), "script never polled")
        proc.send_signal(signal.SIGINT)
        _, err = proc.communicate(timeout=10)
        self.assertEqual(proc.returncode, E.INTERRUPTED)
        self.assertNotIn("Traceback", err)

    def test_damaged_key_files(self):
        bad = [
            "not json",
            "[1, 2]",
            json.dumps({"computerId": 1, "key": 2}),
            json.dumps({"computerId": COMPUTER_ID, "key": "zz" * 32}),
        ]
        for text in bad:
            with self.subTest(text=text[:30]):
                self.reset_cfg()
                dev = self.start_device()
                self.keys.mkdir(parents=True)
                (self.keys / (DEVICE_ID + ".json")).write_text(text)
                code, _, err = self.run_script()
                self.assertEqual(code, E.SENT, err)
                self.assertEqual(len(dev.of("request")), 1)
                self.assertEqual(len(dev.of("nonce")), 0)

    @unittest.skipUnless(os.name == "posix", "needs POSIX modes")
    def test_loose_key_mode_is_fixed(self):
        path = self.store_key()
        path.chmod(0o644)
        code, _, err = self.run_script()
        self.assertEqual(code, E.SENT, err)
        self.assertEqual(path.stat().st_mode & 0o777, 0o600)

    def test_unwritable_config_still_sends(self):
        self.cfg.mkdir()
        self.keys.write_text("not a directory")
        self.dev.decision = "always"
        code, _, err = self.run_script()
        self.assertEqual(code, E.SENT)
        self.assertTrue(err.strip())

    @unittest.skipUnless(os.name == "posix", "needs POSIX modes")
    def test_loose_key_directory_is_fixed(self):
        self.keys.mkdir(parents=True)
        self.keys.chmod(0o755)
        self.dev.decision = "always"
        self.assertEqual(self.run_script()[0], E.SENT)
        self.assertEqual(self.keys.stat().st_mode & 0o777, 0o700)

    def test_failed_key_write_leaves_nothing(self):
        self.dev.decision = "always"
        with mock.patch.object(wireless_update.os, "replace", side_effect=OSError(28, "disk full")):
            code, _, err = self.run_script()
        self.assertEqual(code, E.SENT)
        self.assertIn("disk full", err)
        self.assertEqual(list(self.keys.iterdir()), [])

    def test_device_without_id_stores_nothing(self):
        dev = self.start_device(device_id=None)
        dev.decision = "always"
        code, _, err = self.run_script()
        self.assertEqual(code, E.SENT)
        self.assertIn("Cannot store the key", err)
        self.assertEqual(list(self.cfg.rglob("*")), [])

    def test_lost_poll_answer_is_retried(self):
        self.dev.script["poll"] = [("readclose",), ("readclose",)]
        self.assertEqual(self.run_script()[0], E.SENT)
        self.assertEqual(len(self.dev.of("request")), 1)

    def test_approved_without_secret(self):
        self.dev.decision = "handed"
        self.assertEqual(self.run_script()[0], E.UPLOAD_FAILED)
        self.assertEqual(self.dev.uploads, [])
        self.assertEqual(len(self.dev.of("upload")), 0)


if __name__ == "__main__":
    unittest.main()

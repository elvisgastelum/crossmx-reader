#!/usr/bin/env python3
"""Send a firmware build to a CrossPoint reader over Wi-Fi.

Open File Transfer on the device first. The owner approves the update on the
device; after "Trust always" this computer keeps a key and is not asked again.
The protocol is in docs/wireless-update.md.

From another script, call main([...]) and use the returned ExitCode.
"""

import argparse
import enum
import hashlib
import hmac
import http.client
import json
import math
import os
from pathlib import Path
import re
import select
import socket
import sys
import tempfile
import threading
import time
from urllib.parse import urlencode

PROTOCOL_VERSION = 1
DEFAULT_HOST = "crosspoint.local"
DEFAULT_TIMEOUT = 300.0
DEFAULT_IO_TIMEOUT = 20.0
POLL_INTERVAL = 1.0
# How long to keep polling after the device said the request expires.
EXPIRY_GRACE = 5.0

# The device ID in /api/status is different for each plugin name.
STATUS_PATH = "/api/status?plugin=wireless-update"
REQUEST_PATH = "/api/update/request"
NONCE_PATH = "/api/update/nonce"
UPLOAD_PATH = "/api/update/upload"

IMAGE_MAGIC = 0xE9
# No supported board has more flash than this.
MAX_FILE_SIZE = 32 * 1024 * 1024
MAX_REPLY_SIZE = 64 * 1024
MAX_NAME_LENGTH = 32
CHUNK_SIZE = 16 * 1024
# Same rule as board_tag::Scanner in src/network/FirmwareBoardTag.cpp.
BOARD_TAG = re.compile(rb"CROSSPOINT-BOARD-V1:([!-:<-~]{0,23});")
BOARD_ID = re.compile(r"[!-:<-~]{1,23}")

OPEN_FILE_TRANSFER = "On the device, open File Transfer and choose Join a Network or Create Hotspot, then try again."


class ExitCode(enum.IntEnum):
    SENT = 0
    UNEXPECTED = 1
    USAGE = 2
    NOT_READY = 3
    NO_CAPABILITY = 4
    DENIED = 5
    TIMED_OUT = 6
    BUSY = 7
    WRONG_BOARD = 8
    NO_ROOM = 9
    UPLOAD_FAILED = 10
    OVERALL_TIMEOUT = 11
    INTERRUPTED = 130


EXIT_CODE_HELP = {
    ExitCode.SENT: "sent; the device checks it, installs it and restarts",
    ExitCode.UNEXPECTED: "unexpected error in this script",
    ExitCode.USAGE: "wrong options, or the file is not a firmware build",
    ExitCode.NOT_READY: "device not ready or not reachable",
    ExitCode.NO_CAPABILITY: "device does not support this wireless update",
    ExitCode.DENIED: "the owner refused",
    ExitCode.TIMED_OUT: "the owner did not answer in time",
    ExitCode.BUSY: "device busy, or too many requests",
    ExitCode.WRONG_BOARD: "the build is for another board",
    ExitCode.NO_ROOM: "build too large, no SD card, or not enough free space",
    ExitCode.UPLOAD_FAILED: "upload failed or refused",
    ExitCode.OVERALL_TIMEOUT: "the whole run took longer than --timeout",
    ExitCode.INTERRUPTED: "stopped with Ctrl-C",
}

ERRORS = {
    "bad_request": (ExitCode.UPLOAD_FAILED, "The device did not understand the request."),
    "upload_aborted": (ExitCode.UPLOAD_FAILED, "The upload stopped before the device had stored the whole build."),
    "denied": (ExitCode.DENIED, "The update was refused on the device."),
    "bad_proof": (ExitCode.UPLOAD_FAILED, "The device did not accept this computer's key."),
    "bad_token": (ExitCode.UPLOAD_FAILED, "The permission was already used or has expired."),
    "busy": (ExitCode.BUSY, "The device is busy with another request or upload."),
    "timed_out": (ExitCode.TIMED_OUT, "Nobody answered on the device in time."),
    "too_large": (ExitCode.NO_ROOM, "The build is too large for the device."),
    "wrong_board": (ExitCode.WRONG_BOARD, "The build is for another board."),
    "bad_hash": (ExitCode.UPLOAD_FAILED, "The build was damaged on the way to the device."),
    "rate_limited": (ExitCode.BUSY, "The device got too many requests from this computer. Wait a minute."),
    "not_ready": (ExitCode.NOT_READY, "The device cannot take an update now. " + OPEN_FILE_TRANSFER),
    "no_sd": (ExitCode.NO_ROOM, "The device has no SD card."),
    "not_enough_space": (ExitCode.NO_ROOM, "The SD card does not have enough free space."),
}

# For error codes that this version does not know.
STATUS_EXIT_CODES = {
    403: ExitCode.DENIED,
    409: ExitCode.BUSY,
    410: ExitCode.TIMED_OUT,
    413: ExitCode.NO_ROOM,
    429: ExitCode.BUSY,
    503: ExitCode.NOT_READY,
    507: ExitCode.NO_ROOM,
}


class UpdateError(Exception):
    def __init__(self, exit_code, message):
        super().__init__(message)
        self.exit_code = exit_code


class DeviceError(UpdateError):
    """The device answered with an error."""

    def __init__(self, status, code):
        if code in ERRORS:
            exit_code, message = ERRORS[code]
        else:
            exit_code = STATUS_EXIT_CODES.get(status, ExitCode.UPLOAD_FAILED)
            message = f"The device refused with HTTP {status}" + (f" ({code})." if code else ".")
        super().__init__(exit_code, message)
        self.code = code


class ConnectionFailed(UpdateError):
    """No usable HTTP answer."""


def say(message):
    print(message, flush=True)


def warn(message):
    print(message, file=sys.stderr, flush=True)


def is_hex(value, min_length, max_length=None):
    if not isinstance(value, str):
        return False
    return re.fullmatch(rf"[0-9a-f]{{{min_length},{max_length or min_length}}}", value) is not None


def compute_proof(key, nonce, file_sha256, size, board):
    name = board.encode("ascii")
    message = nonce + file_sha256 + size.to_bytes(8, "big") + bytes([len(name)]) + name
    return hmac.new(key, message, hashlib.sha256).hexdigest()


class Firmware:
    def __init__(self, data, board=None):
        self.data = data
        self.size = len(data)
        self.sha256 = hashlib.sha256(data)
        self.boards = {name.decode("ascii") for name in BOARD_TAG.findall(data)}
        if board:
            self.boards.add(board)

    @classmethod
    def load(cls, path, board=None):
        try:
            with open(path, "rb") as f:
                data = f.read(MAX_FILE_SIZE + 1)
        except OSError as e:
            raise UpdateError(ExitCode.USAGE, f"Cannot read {path}: {e.strerror}") from e
        if not data or data[0] != IMAGE_MAGIC or len(data) > MAX_FILE_SIZE:
            raise UpdateError(ExitCode.USAGE, f"{path} is not a firmware build.")
        firmware = cls(data, board)
        if not firmware.boards:
            raise UpdateError(ExitCode.USAGE, f"{path} does not name its board. Give it with --board.")
        return firmware


class Credential:
    """What "Trust always" gives this computer. The key must never be printed."""

    def __init__(self, computer_id, key):
        self.computer_id = computer_id
        self.key = key

    @classmethod
    def parse(cls, values):
        """Return None when the values are missing or malformed."""
        if not isinstance(values, dict):
            return None
        computer_id, key = values.get("computerId"), values.get("key")
        if not is_hex(computer_id, 16, 32) or not is_hex(key, 64):
            return None
        return cls(computer_id, bytes.fromhex(key))


def default_config_dir():
    override = os.environ.get("CROSSPOINT_CONFIG_DIR")
    if override:
        return Path(override)
    xdg = os.environ.get("XDG_CONFIG_HOME", "")
    if os.path.isabs(xdg):
        return Path(xdg) / "crosspoint"
    if sys.platform == "darwin":
        return Path.home() / "Library/Application Support/crosspoint"
    if os.name == "nt" and os.environ.get("APPDATA"):
        return Path(os.environ["APPDATA"]) / "crosspoint"
    return Path.home() / ".config/crosspoint"


class KeyStore:
    """One private file per device, so runs for different devices never share a file."""

    def __init__(self, config_dir):
        self.dir = Path(config_dir).expanduser().resolve() / "keys"
        checkout = Path(__file__).resolve().parent.parent
        if (checkout / "platformio.ini").exists() and checkout in self.dir.parents:
            raise UpdateError(ExitCode.USAGE, "The config directory is inside the repository. Keys must stay outside it.")

    def _path(self, device_id):
        return self.dir / f"{device_id}.json"

    def load(self, device_id):
        path = self._path(device_id)
        try:
            with open(path, encoding="utf-8") as f:
                if os.name == "posix" and os.fstat(f.fileno()).st_mode & 0o077:
                    warn(f"Other users could read {path}. Making it private.")
                    os.fchmod(f.fileno(), 0o600)
                credential = Credential.parse(json.load(f))
        except FileNotFoundError:
            return None
        except (OSError, ValueError, RecursionError):
            credential = None
        if credential is None:
            warn(f"Ignoring the key file {path}: it cannot be read.")
        return credential

    def save(self, device_id, credential):
        self.dir.mkdir(mode=0o700, parents=True, exist_ok=True)
        if os.name == "posix":
            self.dir.chmod(0o700)
        # mkstemp creates the file with mode 600.
        fd, temporary = tempfile.mkstemp(dir=self.dir, prefix=".new-")
        try:
            with os.fdopen(fd, "w", encoding="utf-8") as f:
                json.dump({"computerId": credential.computer_id, "key": credential.key.hex()}, f)
                f.flush()
                os.fsync(f.fileno())
            os.replace(temporary, self._path(device_id))
        except BaseException:
            os.unlink(temporary)
            raise

    def delete(self, device_id):
        try:
            self._path(device_id).unlink(missing_ok=True)
        except OSError as e:
            warn(f"Cannot delete the old key file {self._path(device_id)}: {e.strerror}")


class Device:
    """HTTP connection to one device. Each socket operation and the whole run are limited."""

    def __init__(self, host, port, timeout, io_timeout):
        self.host = host
        self.port = port
        self.deadline = time.monotonic() + timeout
        self.io_timeout = io_timeout
        self.stopped = threading.Event()
        self._address = None
        self._sock = None

    def stop(self):
        self.stopped.set()
        sock = self._sock
        if sock is not None:
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def remaining(self):
        """Seconds left for the whole run. Raises when there are none."""
        left = self.deadline - time.monotonic()
        if left <= 0 or self.stopped.is_set():
            raise UpdateError(ExitCode.OVERALL_TIMEOUT, "The update took too long. Look at the device before you try again.")
        return left

    def sleep(self, seconds):
        self.stopped.wait(min(seconds, self.remaining()))
        self.remaining()

    def _connect(self):
        # Resolve once: .local names are slow, and every request must reach the same device.
        if self._address is None:
            found = socket.getaddrinfo(self.host, self.port, socket.AF_INET, socket.SOCK_STREAM)
            self._address = found[0][4]
        sock = socket.create_connection(self._address, timeout=min(self.io_timeout, self.remaining()))
        self._sock = sock
        self.remaining()
        return sock

    def _exchange(self, method, path, headers, chunks):
        """Send one request; return (status, body). `chunks` is a sequence of bytes."""
        connection = http.client.HTTPConnection(self.host, self.port)
        sending = False
        try:
            connection.sock = self._connect()
            connection.putrequest(method, path, skip_accept_encoding=True)
            for name, value in {"Connection": "close", **headers}.items():
                connection.putheader(name, value)
            sending = True
            self._limit_next_operation()
            try:
                connection.endheaders()
                for chunk in chunks:
                    # The device can refuse before it has read the whole body.
                    if select.select([connection.sock], [], [], 0)[0]:
                        break
                    self._limit_next_operation()
                    connection.sock.sendall(chunk)
            except OSError:
                pass  # The answer may still be there to read.
            self._limit_next_operation()
            with connection.getresponse() as response:
                return response.status, response.read(MAX_REPLY_SIZE)
        except (OSError, http.client.HTTPException, UnicodeError) as e:
            self.remaining()
            if path.startswith(UPLOAD_PATH) and sending:
                raise ConnectionFailed(
                    ExitCode.UPLOAD_FAILED,
                    "The connection was lost during the upload, and the device did not confirm it. "
                    "Look at the device before you try again.",
                ) from e
            raise ConnectionFailed(
                ExitCode.NOT_READY, f"No answer from the device at {self.host}. {OPEN_FILE_TRANSFER}"
            ) from e
        finally:
            sock, self._sock = self._sock, None
            if sock is not None:
                sock.close()
            connection.close()

    def _limit_next_operation(self):
        self._sock.settimeout(min(self.io_timeout, self.remaining()))

    def call(self, method, path, headers=None, chunks=()):
        """Send one request and return the JSON object of a successful answer."""
        status, body = self._exchange(method, path, headers or {}, chunks)
        try:
            reply = json.loads(body)
        except (ValueError, RecursionError):
            reply = None
        if not isinstance(reply, dict):
            reply = None
        if reply is None:
            self.remaining()  # A stopped run can cut an answer short.
        if status != 200:
            code = reply.get("error") if reply else None
            if not isinstance(code, str) or not re.fullmatch(r"[a-z0-9_]{1,40}", code):
                code = None
            raise DeviceError(status, code)
        if reply is None:
            raise bad_reply()
        return reply

    def post_json(self, path, values):
        body = json.dumps(values).encode()
        headers = {"Content-Type": "application/json", "Content-Length": str(len(body))}
        return self.call("POST", path, headers, [body])


def bad_reply():
    return UpdateError(ExitCode.UPLOAD_FAILED, "The device sent an answer that this script does not understand.")


def seconds_left(reply):
    value = reply.get("expiresIn")
    if type(value) is not int or value < 0:
        raise bad_reply()
    return value


def read_status(device):
    """Return (wirelessUpdate object, device ID or None)."""
    try:
        status = device.call("GET", STATUS_PATH)
    except ConnectionFailed:
        raise
    except UpdateError as e:
        if e.exit_code == ExitCode.OVERALL_TIMEOUT:
            raise
        raise UpdateError(
            ExitCode.NOT_READY, f"{device.host} answers, but not like a reader with File Transfer open. {OPEN_FILE_TRANSFER}"
        ) from e
    capability = status.get("wirelessUpdate")
    if not isinstance(capability, dict):
        raise UpdateError(ExitCode.NO_CAPABILITY, "The firmware on this device does not support wireless update.")
    if capability.get("protocol") != PROTOCOL_VERSION:
        raise UpdateError(ExitCode.NO_CAPABILITY, "The device uses another version of wireless update than this script.")
    board = capability.get("board")
    if (
        not isinstance(board, str)
        or not BOARD_ID.fullmatch(board)
        or type(capability.get("slotSize")) is not int
        or type(capability.get("sdPresent")) is not bool
        or type(capability.get("sdFree")) is not int
    ):
        raise UpdateError(ExitCode.NO_CAPABILITY, "The device does not describe its wireless update correctly.")
    device_id = status.get("deviceId")
    return capability, device_id if is_hex(device_id, 64) else None


def check_fits(firmware, capability):
    board = capability["board"]
    others = sorted(firmware.boards - {board})
    if others:
        raise UpdateError(ExitCode.WRONG_BOARD, f"The build is for {', '.join(others)}, but the device is {board}.")
    if firmware.size > capability["slotSize"]:
        raise UpdateError(
            ExitCode.NO_ROOM, f"The build has {firmware.size} bytes. The device takes at most {capability['slotSize']}."
        )
    if not capability["sdPresent"]:
        raise UpdateError(*ERRORS["no_sd"])
    if firmware.size > capability["sdFree"]:
        raise UpdateError(
            ExitCode.NO_ROOM,
            f"The build has {firmware.size} bytes, but the SD card has only {capability['sdFree']} bytes free.",
        )


def ask_owner(device, name):
    """Return the device's approved answer."""
    reply = device.post_json(REQUEST_PATH, {"kind": "script", "name": name})
    request_id, code = reply.get("requestId"), reply.get("code")
    if not is_hex(request_id, 32) or not isinstance(code, str) or not re.fullmatch(r"[A-Za-z0-9]{4,6}", code):
        raise bad_reply()
    say(f"Approve the update on the device. It shows the code {code}.")
    expires = time.monotonic() + seconds_left(reply) + EXPIRY_GRACE
    while True:
        device.sleep(POLL_INTERVAL)
        try:
            reply = device.call("GET", f"{REQUEST_PATH}?id={request_id}")
        except ConnectionFailed:
            # A short Wi-Fi gap must not lose the owner's answer.
            if time.monotonic() >= expires:
                raise
            continue
        if reply.get("state") == "approved":
            return reply
        if reply.get("state") != "pending":
            raise bad_reply()
        if time.monotonic() >= expires:
            raise UpdateError(*ERRORS["timed_out"])
        left = seconds_left(reply)
        if left > 0:
            expires = time.monotonic() + left + EXPIRY_GRACE


def upload(device, firmware, board, permission):
    query = {"size": firmware.size, "board": board, "sha256": firmware.sha256.hexdigest(), **permission}
    boundary = os.urandom(16).hex()
    head = (
        f"--{boundary}\r\n"
        'Content-Disposition: form-data; name="file"; filename="firmware.bin"\r\n'
        "Content-Type: application/octet-stream\r\n\r\n"
    ).encode()
    tail = f"\r\n--{boundary}--\r\n".encode()
    headers = {
        "Content-Type": f"multipart/form-data; boundary={boundary}",
        "Content-Length": str(len(head) + firmware.size + len(tail)),
    }

    def chunks():
        yield head
        view = memoryview(firmware.data)
        for start in range(0, firmware.size, CHUNK_SIZE):
            yield view[start : start + CHUNK_SIZE]
        yield tail

    say(f"Sending {firmware.size} bytes to the device...")
    reply = device.call("POST", f"{UPLOAD_PATH}?{urlencode(query)}", headers, chunks())
    if reply.get("state") != "staged":
        raise bad_reply()
    if reply.get("size") != firmware.size or reply.get("sha256") != firmware.sha256.hexdigest():
        raise UpdateError(ExitCode.UPLOAD_FAILED, "The device stored different data. Cancel the update on the device.")


def upload_with_key(device, firmware, board, credential):
    """Return False when the device does not accept the key, for example after the owner removed this computer."""
    for attempt in range(2):
        try:
            nonce = device.post_json(NONCE_PATH, {"computerId": credential.computer_id}).get("nonce")
        except DeviceError as e:
            if e.code == "bad_proof":
                return False
            raise
        if not is_hex(nonce, 32):
            raise bad_reply()
        proof = compute_proof(
            credential.key, bytes.fromhex(nonce), firmware.sha256.digest(), firmware.size, board
        )
        try:
            upload(device, firmware, board, {"computerId": credential.computer_id, "nonce": nonce, "proof": proof})
            return True
        except DeviceError as e:
            if e.code != "bad_proof":
                raise
    return False


def send(device, firmware, store, name):
    """Run the whole update. Raises UpdateError when the build was not sent."""
    capability, device_id = read_status(device)
    check_fits(firmware, capability)
    board = capability["board"]

    credential = store.load(device_id) if device_id else None
    if credential:
        if upload_with_key(device, firmware, board, credential):
            return
        say("The device does not trust this computer any more.")
        store.delete(device_id)

    answer = ask_owner(device, name)
    if answer.get("trust") == "once" and is_hex(answer.get("token"), 32):
        upload(device, firmware, board, {"token": answer["token"]})
        return
    credential = Credential.parse(answer) if answer.get("trust") == "always" else None
    if credential is None:
        raise UpdateError(ExitCode.UPLOAD_FAILED, "The device's permission did not arrive. Run the script again.")
    if device_id is None:
        warn("Cannot store the key, because the device did not give its ID. It will ask again next time.")
    else:
        try:
            store.save(device_id, credential)
        except OSError as e:
            warn(f"Cannot store the key, so the device will ask again next time: {e.strerror}")
    if not upload_with_key(device, firmware, board, credential):
        if device_id:
            store.delete(device_id)
        raise UpdateError(*ERRORS["bad_proof"])


def run_limited(device, work):
    """Run work() in a thread, because name lookup and slow replies can outlast a socket timeout."""
    outcome = []

    def target():
        try:
            work()
            outcome.append(None)
        except BaseException as e:
            outcome.append(e)

    worker = threading.Thread(target=target, daemon=True)
    worker.start()
    try:
        while worker.is_alive() and time.monotonic() < device.deadline:
            worker.join(0.1)
    finally:
        device.stop()
        worker.join(1)
    if not outcome:
        device.remaining()  # Always raises: the run was stopped.
    if outcome[0] is not None:
        raise outcome[0]


def parse_host(value):
    match = re.fullmatch(r"(?:http://)?([A-Za-z0-9._-]+)(?::([0-9]{1,5}))?/?", value)
    port = int(match[2] or 80) if match else 0
    if not 0 < port < 65536:
        raise argparse.ArgumentTypeError("must be a name or IPv4 address, with an optional :port")
    return match[1], port


def parse_seconds(value):
    try:
        seconds = float(value)
    except ValueError:
        seconds = 0
    if not (math.isfinite(seconds) and 0 < seconds <= 86400):
        raise argparse.ArgumentTypeError("must be a number of seconds above 0 and at most 86400")
    return seconds


def parse_board(value):
    if not BOARD_ID.fullmatch(value):
        raise argparse.ArgumentTypeError("must have 1 to 23 characters, without spaces")
    return value


def computer_name():
    return socket.gethostname().split(".")[0] or "computer"


def build_parser():
    codes = "\n".join(f"  {int(code):<4} {text}" for code, text in EXIT_CODE_HELP.items())
    parser = argparse.ArgumentParser(
        prog="wireless_update.py",
        description="Send a firmware build to a CrossPoint reader over Wi-Fi.",
        epilog=f"{OPEN_FILE_TRANSFER}\n\nexit codes:\n{codes}",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("file", help="firmware .bin file")
    parser.add_argument(
        "--host",
        type=parse_host,
        default=DEFAULT_HOST,
        metavar="HOST[:PORT]",
        help=f"device name or IPv4 address (default: {DEFAULT_HOST})",
    )
    parser.add_argument("--board", type=parse_board, help="board ID, for a build that does not name its board")
    parser.add_argument("--name", default=None, help="name shown on the device (default: this computer's name)")
    parser.add_argument(
        "--config-dir",
        default=None,
        help="where keys of trusted devices are stored (default: $CROSSPOINT_CONFIG_DIR or the user's config directory)",
    )
    parser.add_argument(
        "--timeout",
        type=parse_seconds,
        default=DEFAULT_TIMEOUT,
        help="seconds for the whole run (default: %(default)g)",
    )
    parser.add_argument(
        "--io-timeout",
        type=parse_seconds,
        default=DEFAULT_IO_TIMEOUT,
        help="seconds to wait for each network operation (default: %(default)g)",
    )
    return parser


def main(argv=None):
    try:
        args = build_parser().parse_args(argv)
    except SystemExit as e:
        return ExitCode.USAGE if e.code else ExitCode.SENT
    try:
        firmware = Firmware.load(args.file, args.board)
        store = KeyStore(args.config_dir or default_config_dir())
        name = (args.name or computer_name())[:MAX_NAME_LENGTH]
        device = Device(*args.host, args.timeout, args.io_timeout)
        run_limited(device, lambda: send(device, firmware, store, name))
    except UpdateError as e:
        warn(f"error: {e}")
        return e.exit_code
    except KeyboardInterrupt:
        warn("Stopped. A question that is still open on the device closes by itself.")
        return ExitCode.INTERRUPTED
    except Exception as e:
        # Only the type: the message could hold values that must stay private.
        warn(f"error: unexpected {type(e).__name__}")
        return ExitCode.UNEXPECTED
    say("Sent. The device now checks the build, installs it and restarts. Follow it on its screen.")
    return ExitCode.SENT


if __name__ == "__main__":
    sys.exit(main())

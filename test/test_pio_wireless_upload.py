"""The PlatformIO upload hook: `pio run -t upload` sends the build over WiFi."""
import configparser
import contextlib
import io
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
SCRIPTS = ROOT / "scripts"
sys.path.insert(0, str(SCRIPTS))
import pio_wireless_upload as hook
import wireless_update
from wireless_update import ExitCode, EXIT_CODE_HELP

HOOK_PATH = SCRIPTS / "pio_wireless_upload.py"
WIRELESS_ENVS = ("env:gh_release", "env:x4pro-gh_release")
SCRIPT = str(SCRIPTS / "wireless_update.py")


def capture(function, *args, **kwargs):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        result = function(*args, **kwargs)
    return result, out.getvalue(), err.getvalue()


class UseSerialTest(unittest.TestCase):
    def test_modes(self):
        cases = (
            ({}, False),
            ({"CROSSMX_UPLOAD": ""}, False),
            ({"CROSSMX_UPLOAD": "serial"}, True),
            ({"CROSSMX_UPLOAD": "  SERIAL "}, True),
            ({"CROSSMX_UPLOAD": "wireless"}, False),
            ({"CROSSMX_UPLOAD": "usb"}, False),
        )
        for environ, expected in cases:
            with self.subTest(environ=environ):
                self.assertEqual(hook.use_serial(environ), expected)


class ChooseHostTest(unittest.TestCase):
    def test_env_wins(self):
        self.assertEqual(hook.choose_host({"CROSSMX_UPLOAD_HOST": " 10.0.0.5 "}, "crosspoint.local"), "10.0.0.5")

    def test_configured_when_env_missing_or_blank(self):
        self.assertEqual(hook.choose_host({}, " crosspoint.local "), "crosspoint.local")
        self.assertEqual(hook.choose_host({"CROSSMX_UPLOAD_HOST": "  "}, "crosspoint.local"), "crosspoint.local")

    def test_empty_when_nothing_set(self):
        self.assertEqual(hook.choose_host({}, ""), "")
        self.assertEqual(hook.choose_host({}, "  "), "")


class CheckOptionsTest(unittest.TestCase):
    def test_valid(self):
        for value in (None, "", "serial", "wireless", " Wireless "):
            environ = {} if value is None else {"CROSSMX_UPLOAD": value}
            with self.subTest(value=value):
                self.assertIsNone(hook.check_options(environ, "crosspoint.local", ""))

    def test_bad_mode_is_named(self):
        message = hook.check_options({"CROSSMX_UPLOAD": "usb"}, "crosspoint.local", "")
        self.assertIn("usb", message)
        self.assertIn("serial", message)
        self.assertIn("wireless", message)

    def test_missing_host(self):
        message = hook.check_options({}, "", "")
        self.assertIn("CROSSMX_UPLOAD_HOST", message)
        self.assertIn("custom_wireless_host", message)
        self.assertIn("crosspoint.local", message)
        self.assertIn("CROSSMX_UPLOAD=serial", message)

    def test_port_without_wireless_is_refused(self):
        for environ in ({}, {"CROSSMX_UPLOAD": ""}, {"CROSSMX_UPLOAD": "serial"}):
            with self.subTest(environ=environ):
                message = hook.check_options(environ, "crosspoint.local", "/dev/ttyACM0")
                self.assertIn("upload port /dev/ttyACM0 is set", message)
                self.assertIn("CROSSMX_UPLOAD=serial", message)
                self.assertIn("CROSSMX_UPLOAD=wireless", message)
                self.assertIn("CROSSMX_UPLOAD_HOST", message)

    def test_port_is_ignored_in_wireless_mode(self):
        for value in ("wireless", " Wireless "):
            with self.subTest(value=value):
                self.assertIsNone(hook.check_options({"CROSSMX_UPLOAD": value}, "crosspoint.local", "/dev/ttyACM0"))

    def test_bad_mode_is_reported_before_the_port(self):
        message = hook.check_options({"CROSSMX_UPLOAD": "usb"}, "crosspoint.local", "/dev/ttyACM0")
        self.assertIn("'usb'", message)
        self.assertNotIn("upload port", message)


class BuildCommandTest(unittest.TestCase):
    def test_with_timeout(self):
        self.assertEqual(hook.build_command("py", "s.py", "f.bin", "h.local", "300"),
                         ["py", "s.py", "--host=h.local", "--timeout=300", "f.bin"])

    def test_without_timeout(self):
        self.assertEqual(hook.build_command("py", "s.py", "f.bin", "h.local", ""),
                         ["py", "s.py", "--host=h.local", "f.bin"])

    def test_sender_accepts_the_arguments(self):
        for timeout in ("", "300"):
            command = hook.build_command("py", "s.py", "f.bin", "192.168.1.20", timeout)
            args = wireless_update.build_parser().parse_args(command[2:])
            self.assertEqual(args.file, "f.bin")
            self.assertEqual(args.host, wireless_update.parse_host("192.168.1.20"))


class ExitCodeTest(unittest.TestCase):
    def test_normalize(self):
        self.assertEqual(hook.normalize_code(-2), 130)
        self.assertEqual(hook.normalize_code(-15), 143)
        self.assertEqual(hook.normalize_code(0), 0)
        self.assertEqual(hook.normalize_code(7), 7)

    def test_explain(self):
        self.assertEqual(hook.explain(0, "h", str(SCRIPTS)), "")
        for code in ExitCode:
            if code == ExitCode.SENT:
                continue
            with self.subTest(code=code.name):
                message = hook.explain(int(code), "h", str(SCRIPTS))
                self.assertIn(str(int(code)), message)
                self.assertIn(EXIT_CODE_HELP[code], message)
        self.assertIn("unknown error", hook.explain(99, "h", str(SCRIPTS)))

    def test_explain_hints(self):
        not_ready = hook.explain(int(ExitCode.NOT_READY), "dev.local", str(SCRIPTS))
        self.assertIn("dev.local", not_ready)
        self.assertIn("File Transfer", not_ready)
        self.assertIn("CROSSMX_UPLOAD_HOST", not_ready)
        self.assertIn("CROSSMX_UPLOAD=serial", not_ready)
        self.assertNotIn("custom_wireless_timeout", not_ready)
        timeout = hook.explain(int(ExitCode.OVERALL_TIMEOUT), "h", str(SCRIPTS))
        self.assertIn("custom_wireless_timeout in platformio.local.ini", timeout)
        self.assertIn("CROSSMX_UPLOAD=serial", hook.explain(int(ExitCode.NO_CAPABILITY), "h", str(SCRIPTS)))
        self.assertNotIn("CROSSMX_UPLOAD=serial", hook.explain(int(ExitCode.DENIED), "h", str(SCRIPTS)))


class SendTest(unittest.TestCase):
    def send(self, code, environ=None, host_config="crosspoint.local", port=""):
        calls = []

        def run(command):
            calls.append(command)
            return code

        environ = {} if environ is None else environ
        result, out, err = capture(hook.send, "fw.bin", SCRIPT, host_config, "300", port, environ, run)
        return result, out, err, calls

    def test_every_code_is_returned_unchanged_and_explained(self):
        for code in ExitCode:
            with self.subTest(code=code.name):
                result, out, err, calls = self.send(int(code))
                self.assertEqual(result, int(code))
                self.assertEqual(len(calls), 1)
                self.assertIn("Sending fw.bin to crosspoint.local over WiFi", out)
                if code == ExitCode.SENT:
                    self.assertEqual(err, "")
                else:
                    self.assertIn(EXIT_CODE_HELP[code], err)

    def test_command_uses_this_python_and_the_script(self):
        _, _, _, calls = self.send(0, {"CROSSMX_UPLOAD_HOST": "10.0.0.5"})
        self.assertEqual(calls, [[sys.executable, SCRIPT, "--host=10.0.0.5", "--timeout=300", "fw.bin"]])

    def test_interrupt_codes(self):
        self.assertEqual(self.send(130)[0], 130)
        self.assertEqual(self.send(-2)[0], 130)

    def test_missing_host_runs_nothing(self):
        result, _, err, calls = self.send(0, host_config="")
        self.assertEqual(result, 2)
        self.assertEqual(calls, [])
        self.assertIn("CROSSMX_UPLOAD_HOST", err)
        self.assertIn("crosspoint.local", err)

    def test_bad_mode_runs_nothing(self):
        result, _, err, calls = self.send(0, {"CROSSMX_UPLOAD": "usb"})
        self.assertEqual(result, 2)
        self.assertEqual(calls, [])
        self.assertIn("usb", err)

    def test_port_without_wireless_runs_nothing(self):
        for environ in ({}, {"CROSSMX_UPLOAD": "serial"}, {"CROSSMX_UPLOAD_HOST": "10.0.0.5"}):
            with self.subTest(environ=environ):
                result, out, err, calls = self.send(0, environ, port="/dev/ttyACM0")
                self.assertEqual(result, 2)
                self.assertEqual(calls, [])
                self.assertEqual(out, "")
                self.assertIn("/dev/ttyACM0", err)

    def test_port_with_wireless_sends(self):
        result, _, err, calls = self.send(0, {"CROSSMX_UPLOAD": "wireless"}, port="/dev/ttyACM0")
        self.assertEqual(result, 0)
        self.assertEqual(len(calls), 1)
        self.assertEqual(err, "")

    def test_real_subprocess(self):
        with tempfile.TemporaryDirectory() as tmp:
            stub = Path(tmp) / "stub.py"
            # explain() reads the exit code table from the script's directory.
            shutil.copy(SCRIPT, Path(tmp) / "wireless_update.py")
            record = Path(tmp) / "argv.txt"
            stub.write_text("import sys\n"
                            f"open({str(record)!r}, 'w').write('\\n'.join(sys.argv[1:]))\n"
                            "sys.exit(7)\n")
            result, _, err = capture(lambda: hook.send(
                "fw.bin", str(stub), "h.local", "", "", {}, hook.subprocess.call))
            self.assertEqual(result, 7)
            self.assertEqual(record.read_text().split("\n"), ["--host=h.local", "fw.bin"])
            self.assertIn(EXIT_CODE_HELP[ExitCode.BUSY], err)


class FakeExecutor:
    def __init__(self):
        self.actions = None

    def set_action_list(self, actions):
        self.actions = actions


class FakeNode:
    def __init__(self, builder=True):
        self.builder = builder
        self.executor = FakeExecutor()

    def has_builder(self):
        return self.builder

    def get_executor(self):
        return self.executor


class FakeEnv:
    def __init__(self, upload=None, options=None, port=""):
        self.upload = upload if upload is not None else FakeNode()
        self.options = options or {}
        self.port = port
        self.substs = []
        self.aliases = []

    def subst(self, text):
        self.substs.append(text)
        return {"$PROJECT_DIR": str(ROOT), "$UPLOAD_PORT": self.port}[text]

    def GetProjectOption(self, name, default=None):
        return self.options.get(name, default)

    def Alias(self, name):
        self.aliases.append(name)
        return [self.upload]

    def Action(self, function, title):
        return ("action", function, title)


class RegisterTest(unittest.TestCase):
    def test_serial_touches_nothing(self):
        env = FakeEnv()
        with mock.patch.dict("os.environ", {"CROSSMX_UPLOAD": "serial"}):
            hook.register(env, [])
        self.assertEqual(env.aliases, [])
        self.assertIsNone(env.upload.executor.actions)

    def test_wireless_replaces_only_upload(self):
        env = FakeEnv(options={"custom_wireless_host": "crosspoint.local",
                               "custom_wireless_timeout": "300"})
        with mock.patch.dict("os.environ", {}, clear=True):
            hook.register(env, [])
        self.assertEqual(env.aliases, ["upload"])
        (kind, function, title), = env.upload.executor.actions
        self.assertEqual(kind, "action")
        self.assertEqual(title, "Uploading over WiFi")
        with mock.patch.object(hook, "send", return_value=3) as send:
            self.assertEqual(function(["t"], ["build/firmware.bin"], env), 3)
        send.assert_called_once_with("build/firmware.bin", str(ROOT / "scripts/wireless_update.py"),
                                     "crosspoint.local", "300", "")

    def test_action_reads_the_upload_port_when_it_runs(self):
        env = FakeEnv(options={"custom_wireless_host": "crosspoint.local"})
        with mock.patch.dict("os.environ", {}, clear=True):
            hook.register(env, [])
        self.assertNotIn("$UPLOAD_PORT", env.substs)
        (_, function, _), = env.upload.executor.actions
        env.port = "/dev/ttyACM0"
        with mock.patch.object(hook, "send", return_value=0) as send:
            function(["t"], ["build/firmware.bin"], env)
        self.assertEqual(send.call_args.args[4], "/dev/ttyACM0")
        self.assertIn("$UPLOAD_PORT", env.substs)

    def test_unregistered_upload_fails_closed(self):
        env = FakeEnv(upload=FakeNode(builder=False))
        with mock.patch.dict("os.environ", {}, clear=True):
            with self.assertRaises(RuntimeError):
                hook.register(env, [])
        self.assertIsNone(env.upload.executor.actions)


class EarlyCheckTest(unittest.TestCase):
    """A bad option stops an upload before the build, and only an upload."""

    def register(self, targets, environ):
        env = FakeEnv(options={"custom_wireless_host": "crosspoint.local"})
        env.port = "/dev/cu.X"
        env.Exit = mock.Mock(side_effect=SystemExit)
        with mock.patch.dict("os.environ", environ, clear=True):
            try:
                _, _, err = capture(hook.register, env, targets)
            except SystemExit:
                err = None
        return env, err

    def test_port_stops_an_upload(self):
        env, _ = self.register(["upload"], {})
        env.Exit.assert_called_once_with(2)

    def test_other_targets_are_not_stopped(self):
        for targets in ([], ["erase_upload"], ["uploadfs"]):
            with self.subTest(targets=targets):
                env, err = self.register(targets, {})
                env.Exit.assert_not_called()
                self.assertEqual(err, "")

    def test_wireless_and_serial_are_not_stopped(self):
        for mode in ("wireless", "serial"):
            with self.subTest(mode=mode):
                env, _ = self.register(["upload"], {"CROSSMX_UPLOAD": mode})
                env.Exit.assert_not_called()


class SconsRunTest(unittest.TestCase):
    """Run the script text the way SCons does: no __file__, Import and env given."""

    def run_script(self, environ, code=3):
        env = FakeEnv(options={"custom_wireless_host": "crosspoint.local"})
        namespace = {"__name__": "__main__", "Import": lambda name: None, "env": env,
                     "COMMAND_LINE_TARGETS": []}
        self.assertNotIn("__file__", namespace)
        with mock.patch.dict("os.environ", environ, clear=True), \
                mock.patch.object(subprocess, "call", return_value=code):
            exec(compile(HOOK_PATH.read_text(), str(HOOK_PATH), "exec"), namespace)
        return env

    def test_serial_registers_nothing(self):
        env = self.run_script({"CROSSMX_UPLOAD": "serial"})
        self.assertEqual(env.aliases, [])

    def test_wireless_action_explains_an_error(self):
        env = self.run_script({})
        (_, function, _), = env.upload.executor.actions
        with mock.patch.dict("os.environ", {}, clear=True):
            result, _, err = capture(function, ["t"], ["fw.bin"], env)
        self.assertEqual(result, int(ExitCode.NOT_READY))
        self.assertIn(EXIT_CODE_HELP[ExitCode.NOT_READY], err)


class ForkIniTest(unittest.TestCase):
    def test_only_two_envs_run_the_hook(self):
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read(ROOT / "platformio.fork.ini")
        hooked = set()
        for section in parser.sections():
            scripts = parser[section].get("extra_scripts", "")
            if "post:scripts/pio_wireless_upload.py" in scripts:
                hooked.add(section)
                lines = [line.strip() for line in scripts.splitlines() if line.strip()]
                self.assertEqual(lines[0], "${base.extra_scripts}", section)
                self.assertLess(lines.index("post:scripts/firmware_size_guard.py"),
                                lines.index("post:scripts/pio_wireless_upload.py"), section)
                self.assertEqual(parser[section].get("custom_wireless_host"), "crosspoint.local")
                self.assertEqual(parser[section].get("custom_wireless_timeout"), "300")
        self.assertEqual(hooked, set(WIRELESS_ENVS))


if __name__ == "__main__":
    unittest.main()

"""The firmware size cap: the build guard, the merge-check script and the release envs."""
import configparser
import contextlib
import io
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from firmware_size_guard import FIRMWARE_SIZE_CAP, check_size, guard_image

CAP = 6291456
SCRIPT = ROOT / "scripts/upstream_merge_check.sh"
STATS_SCRIPT = ROOT / ".github/scripts/firmware-stats.py"
RELEASE_ENVS = (
    "env:gh_release",
    "env:x4pro-gh_release",
    "env:gh_release_rc",
    "env:x4pro-gh_release_rc",
)

# Stand-in for `pio run -e <env>`. It is configured through STUB_* variables.
STUB = """#!{python}
import os, shutil, sys
env = sys.argv[sys.argv.index("-e") + 1]
parts = os.getcwd().split(os.sep)
who = "upstream" if any(p.startswith("base-") for p in parts) else "fork"
with open(os.environ["STUB_LOG"], "a") as log:
    log.write(who + " " + env + "\\n")
if who == "upstream":
    size = int(os.environ["STUB_UPSTREAM_SIZE"])
    fail = os.environ.get("STUB_UPSTREAM_FAIL") == "1"
elif env.endswith("-rs-off"):
    size = int(os.environ["STUB_OFF_SIZE"])
    fail = os.environ.get("STUB_FAIL_ENV") == env
else:
    size = int(os.environ["STUB_FORK_SIZE"])
    fail = os.environ.get("STUB_FAIL_ENV") == env
shutil.rmtree(".pio/build", ignore_errors=True)
if fail:
    print("compile error")
    sys.exit(1)
os.makedirs(".pio/build/" + env)
with open(".pio/build/" + env + "/firmware.bin", "wb") as f:
    f.truncate(size)
print("RAM:   [==        ]  20.0% (used 65536 bytes from 327680 bytes)")
print("Flash: [========  ]  80.0%% (used %d bytes from 6553600 bytes)" % size)
"""


def clean_env(**extra):
    """The process environment without git variables or the real step summary."""
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("GIT_") and k != "GITHUB_STEP_SUMMARY"}
    env.update(extra)
    return env


def make_file(path, size):
    with open(path, "wb") as f:
        f.truncate(size)


class CheckSizeTest(unittest.TestCase):
    def test_constant(self):
        self.assertEqual(FIRMWARE_SIZE_CAP, CAP)

    def test_over_cap_fails(self):
        ok, message = check_size(CAP + 1)
        self.assertFalse(ok)
        self.assertIn("6291457", message)
        self.assertIn("6291456", message)

    def test_at_cap_passes(self):
        ok, message = check_size(CAP)
        self.assertTrue(ok)
        self.assertIn("6291456", message)
        self.assertIn("headroom", message)

    def test_current_size_passes(self):
        ok, message = check_size(5561616)
        self.assertTrue(ok)
        self.assertIn("5561616", message)
        self.assertIn("headroom", message)


class GuardImageTest(unittest.TestCase):
    """The post action SCons runs: non-zero stops the build."""

    def run_guard(self, size):
        with tempfile.TemporaryDirectory() as tmp:
            image = Path(tmp) / "firmware.bin"
            make_file(image, size)
            out, err = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
                code = guard_image([image], [], None)
            return code, out.getvalue(), err.getvalue(), image.exists()

    def test_over_cap_stops_the_build(self):
        code, _, err, kept = self.run_guard(CAP + 1)
        self.assertEqual(code, 1)
        self.assertIn("6291457 B, over the 6291456 B cap", err)
        self.assertFalse(kept, "a later build could take the rejected image as up to date")

    def test_at_cap_prints_headroom(self):
        code, out, _, kept = self.run_guard(CAP)
        self.assertEqual(code, 0)
        self.assertIn("headroom 0 B", out)
        self.assertTrue(kept)


class CapInScriptTest(unittest.TestCase):
    def test_script_cap_matches_guard(self):
        text = SCRIPT.read_text()
        match = re.search(r"^FIRMWARE_SIZE_CAP=(\d+)\s*$", text, re.M)
        self.assertIsNotNone(match)
        self.assertEqual(int(match.group(1)), FIRMWARE_SIZE_CAP)
        self.assertEqual(int(match.group(1)), CAP)


class SizeCheckTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)

    def run_check(self, image, base):
        img = self.dir / "img.bin"
        base_bin = self.dir / "base.bin"
        if image is not None:
            make_file(img, image)
        if base is not None:
            make_file(base_bin, base)
        return subprocess.run(
            ["bash", str(SCRIPT), "size-check", str(base_bin), str(img)],
            capture_output=True, text=True, env=clean_env(), cwd=ROOT)

    def test_over_cap_fails(self):
        self.assertEqual(self.run_check(CAP + 1, 1000000).returncode, 1)

    def test_exactly_cap_passes(self):
        self.assertEqual(self.run_check(CAP, 1000000).returncode, 0)

    def test_growth_is_reported_and_not_limited(self):
        result = self.run_check(5561616, 1000000)
        self.assertEqual(result.returncode, 0)
        self.assertIn("growth 4561616 B", result.stdout)

    def test_base_over_cap_is_ignored(self):
        self.assertEqual(self.run_check(5000000, CAP + 1000).returncode, 0)

    def test_missing_base_is_unavailable(self):
        result = self.run_check(5000000, None)
        self.assertEqual(result.returncode, 0)
        self.assertIn("unavailable", result.stdout + result.stderr)

    def test_oversized_image_without_base_fails(self):
        self.assertEqual(self.run_check(CAP + 1, None).returncode, 1)

    def test_wrong_argument_count(self):
        result = subprocess.run(["bash", str(SCRIPT), "size-check", "only-one"],
                                capture_output=True, text=True, env=clean_env(), cwd=ROOT)
        self.assertEqual(result.returncode, 2)


class BoardTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        tmp = Path(self.tmp.name)
        self.repo = tmp / "repo"
        self.scratch_tmp = tmp / "tmpdir"
        self.scratch_tmp.mkdir()
        self.log = tmp / "builds.log"
        self.summary = tmp / "summary.md"
        (self.repo / "scripts").mkdir(parents=True)
        (self.repo / ".github/scripts").mkdir(parents=True)
        for rel in ("scripts/upstream_merge_check.sh", ".github/scripts/firmware-stats.py"):
            (self.repo / rel).write_bytes((ROOT / rel).read_bytes())
        (self.repo / "scripts/upstream_merge_check.sh").chmod(0o755)
        stub = tmp / "run"
        stub.write_text(STUB.format(python=sys.executable))
        stub.chmod(0o755)
        self.stub = stub
        git = ["git", "-c", "user.name=t", "-c", "user.email=t@invalid", "-c", "commit.gpgsign=false"]
        for args in (["init", "-q"], ["add", "-A"], ["commit", "-q", "-m", "init"]):
            subprocess.run(git + args, cwd=self.repo, env=clean_env(), check=True,
                           capture_output=True)
        self.sha = subprocess.run(["git", "rev-parse", "HEAD"], cwd=self.repo, env=clean_env(),
                                  check=True, capture_output=True, text=True).stdout.strip()

    def board(self, fork=5000000, off=5000000, upstream=1000000, upstream_fail=False,
              fail_env="", summary=False, sha=True):
        extra = {
            "PIO": str(self.stub),
            "TMPDIR": str(self.scratch_tmp),
            "STUB_LOG": str(self.log),
            "STUB_FORK_SIZE": str(fork),
            "STUB_OFF_SIZE": str(off),
            "STUB_UPSTREAM_SIZE": str(upstream),
            "STUB_UPSTREAM_FAIL": "1" if upstream_fail else "0",
            "STUB_FAIL_ENV": fail_env,
            # Never the network: without <sha> the upstream fetch fails.
            "UPSTREAM_URL": str(self.scratch_tmp / "no-upstream"),
        }
        if summary:
            extra["GITHUB_STEP_SUMMARY"] = str(self.summary)
        command = ["bash", str(self.repo / "scripts/upstream_merge_check.sh"), "board", "default"]
        return subprocess.run(
            command + ([self.sha] if sha else []),
            cwd=self.repo, capture_output=True, text=True, env=clean_env(**extra))

    def builds(self):
        return self.log.read_text().splitlines() if self.log.exists() else []

    def test_oversized_default_stops_after_first_build(self):
        result = self.board(fork=CAP + 1)
        self.assertEqual(result.returncode, 1)
        self.assertIn(f"default image is {CAP + 1} B, over the {CAP} B cap", result.stderr)
        self.assertEqual(self.builds(), ["fork default"])

    def test_oversized_rs_off_stops_before_upstream(self):
        result = self.board(fork=5000000, off=CAP + 1)
        self.assertEqual(result.returncode, 1)
        self.assertIn(f"default-rs-off image is {CAP + 1} B, over the {CAP} B cap", result.stderr)
        self.assertEqual(self.builds(), ["fork default", "fork default-rs-off"])

    def test_in_range_builds_pass_with_any_growth(self):
        result = self.board(fork=CAP, off=5000000, upstream=1000000)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("growth 4000000 B", result.stdout)
        self.assertEqual(self.builds(),
                         ["fork default", "fork default-rs-off", "upstream default"])

    def test_upstream_over_cap_is_not_capped(self):
        result = self.board(fork=5000000, off=5000000, upstream=CAP + 1000)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(len(self.builds()), 3)

    def test_upstream_build_failure_is_unavailable(self):
        result = self.board(upstream_fail=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("unavailable", result.stdout + result.stderr)

    def test_upstream_base_not_found_is_unavailable(self):
        result = self.board(sha=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("upstream comparison unavailable", result.stdout)
        self.assertEqual(self.builds(), ["fork default", "fork default-rs-off"])

    def test_fork_build_failure_fails(self):
        result = self.board(fail_env="default-rs-off")
        self.assertEqual(result.returncode, 1)
        self.assertEqual(self.builds(), ["fork default", "fork default-rs-off"])

    def test_growth_goes_to_step_summary(self):
        result = self.board(off=5000000, upstream=1000000, summary=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("growth 4000000 B", self.summary.read_text())


class ForkIniTest(unittest.TestCase):
    def test_release_envs_run_the_guard(self):
        parser = configparser.ConfigParser(interpolation=None, strict=False)
        parser.read(ROOT / "platformio.fork.ini")
        guarded = set()
        for section in parser.sections():
            scripts = parser[section].get("extra_scripts", "")
            if "post:scripts/firmware_size_guard.py" in scripts:
                guarded.add(section)
                self.assertIn("${base.extra_scripts}", scripts, section)
        self.assertEqual(guarded, set(RELEASE_ENVS))


if __name__ == "__main__":
    unittest.main()

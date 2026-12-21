"""
PlatformIO post-build script: fail the build when firmware.bin is over the cap.

The cap is 6 MiB. The app slot is 0x640000 = 6,553,600 B (partitions.csv), so
256 KiB of headroom stays. Same number as FIRMWARE_SIZE_CAP in
scripts/upstream_merge_check.sh; test/test_firmware_size_guard.py keeps them equal.
"""

import os
import sys

FIRMWARE_SIZE_CAP = 6291456


def check_size(size, cap=FIRMWARE_SIZE_CAP):
    """Return (ok, message) for an image of <size> bytes."""
    if size > cap:
        return False, f'firmware size guard FAILED: image is {size} B, over the {cap} B cap'
    return True, f'firmware size guard: image {size} B, cap {cap} B, headroom {cap - size} B'


# SCons hashes default values, not globals, so a changed cap reruns the check
# on an unchanged image.
def guard_image(target, source, env, cap=FIRMWARE_SIZE_CAP):  # pylint: disable=unused-argument
    image = str(target[0])
    ok, message = check_size(os.stat(image).st_size, cap)
    if ok:
        print(message)
        return 0
    print(message, file=sys.stderr)
    # SCons checks inputs, not this file: after a source revert it could take
    # the rejected image as up to date and skip the guard.
    os.remove(image)
    return 1


# PlatformIO/SCons entry point: Import and env are SCons builtins injected at runtime.
# Imported directly with Python (tests), there is no env and nothing is registered.
try:
    Import('env')  # noqa: F821  # type: ignore[name-defined]
except NameError:
    pass
else:
    env.AddPostAction('$BUILD_DIR/${PROGNAME}.bin', guard_image)  # noqa: F821  # type: ignore[name-defined]

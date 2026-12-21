"""
PlatformIO post script for gh_release and x4pro-gh_release: -t upload sends the build over WiFi.

    pio run -e gh_release -t upload

builds, runs the size guard, then sends firmware.bin with
scripts/wireless_update.py. Open File Transfer on the device first.

  CROSSMX_UPLOAD_HOST      device name or IP address; wins over custom_wireless_host
  custom_wireless_host     default host, set in platformio.fork.ini; change it in
                           platformio.local.ini
  custom_wireless_timeout  seconds for the whole run (default: the sender's)
  CROSSMX_UPLOAD=serial    normal USB upload, as without this script
  CROSSMX_UPLOAD=wireless  send over WiFi and ignore --upload-port / upload_port

An upload port (--upload-port or upload_port) is an error unless CROSSMX_UPLOAD is set:
serial uses the port, wireless ignores it.

WiFi replaces only the app. A first install or a partition change needs USB.

Only the upload target changes. Plain `pio run` and the other targets (erase_upload,
uploadfs) are untouched. pio itself exits 1 on any failure and shows the code of the
sender as `Error <code>`; the codes are listed in scripts/wireless_update.py --help.
"""

import importlib.util
import os
import subprocess
import sys

VALID_MODES = ('serial', 'wireless')


def use_serial(environ):
    return environ.get('CROSSMX_UPLOAD', '').strip().lower() == 'serial'


def build_command(python, script, firmware, host, timeout):
    command = [python, script, f'--host={host}']
    if timeout:
        command.append(f'--timeout={timeout}')
    command.append(firmware)
    return command


def choose_host(environ, configured):
    return environ.get('CROSSMX_UPLOAD_HOST', '').strip() or configured.strip()


def check_options(environ, host, port):
    """Return an error message, or None when the options are usable."""
    mode = environ.get('CROSSMX_UPLOAD', '').strip().lower()
    if mode and mode not in VALID_MODES:
        return f"CROSSMX_UPLOAD is '{mode}'; use 'serial' or 'wireless'"
    if port and mode != 'wireless':
        return (f'upload port {port} is set, but this env uploads over WiFi: use '
                'CROSSMX_UPLOAD=serial to upload over USB, or CROSSMX_UPLOAD=wireless to '
                'ignore the port. CROSSMX_UPLOAD_HOST sets the WiFi device')
    if not host:
        return ('no device to send to: set CROSSMX_UPLOAD_HOST or custom_wireless_host to '
                'crosspoint.local (mDNS name) or to the IP address the device shows in '
                'File Transfer, or use CROSSMX_UPLOAD=serial for USB')
    return None


def normalize_code(code):
    # A negative code means the child was killed by signal N.
    return 128 - code if code < 0 else code


def explain(code, host, scripts_dir):
    """One short message for a non-zero sender code."""
    if code == 0:
        return ''
    # Loaded by path: __file__ is not defined when SCons runs this script.
    spec = importlib.util.spec_from_file_location(
        'wireless_update', os.path.join(scripts_dir, 'wireless_update.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    try:
        text = module.EXIT_CODE_HELP[module.ExitCode(code)]
    except ValueError:
        text = 'unknown error'
    message = f'wireless upload failed (code {code}): {text}'
    if code == module.ExitCode.NOT_READY:
        message += (f'. Tried {host}. Open File Transfer on the device. If the name does not '
                    'work, set CROSSMX_UPLOAD_HOST to the IP address on the device screen')
    if code == module.ExitCode.OVERALL_TIMEOUT:
        message += '. Set a larger custom_wireless_timeout in platformio.local.ini'
    if code in (module.ExitCode.NOT_READY, module.ExitCode.NO_CAPABILITY):
        message += '. CROSSMX_UPLOAD=serial uploads over USB'
    return message


def send(firmware, script, host, timeout, port, environ=os.environ, run=subprocess.call):
    host = choose_host(environ, host)
    error = check_options(environ, host, port)
    if error:
        print(error, file=sys.stderr)
        return 2
    print(f'Sending {firmware} to {host} over WiFi (CROSSMX_UPLOAD=serial for USB)', flush=True)
    code = normalize_code(run(build_command(sys.executable, script, firmware, host, timeout)))
    message = explain(code, host, os.path.dirname(script))
    if message:
        print(message, file=sys.stderr)
    return code


def register(env, requested_targets):
    if use_serial(os.environ):
        return
    project_dir = env.subst('$PROJECT_DIR')
    script = os.path.join(project_dir, 'scripts', 'wireless_update.py')
    host = env.GetProjectOption('custom_wireless_host', '')
    timeout = env.GetProjectOption('custom_wireless_timeout', '')

    # Fail before the build. A library rebuild also starts a child pio run that does
    # not get --upload-port, so the check in send() could miss it.
    if 'upload' in requested_targets:
        error = check_options(os.environ, choose_host(os.environ, host), env.subst('$UPLOAD_PORT'))
        if error:
            print(error, file=sys.stderr)
            env.Exit(2)

    def action(target, source, env):  # pylint: disable=unused-argument,redefined-outer-name
        return send(str(source[0]), script, host, timeout, env.subst('$UPLOAD_PORT'))

    upload = env.Alias('upload')[0]
    if not upload.has_builder():
        raise RuntimeError('the platform did not register the upload target')
    # This drops the platform's serial port search and esptool call for this target
    # only; UPLOADCMD stays as is for erase_upload and uploadfs.
    upload.get_executor().set_action_list([env.Action(action, 'Uploading over WiFi')])


# PlatformIO/SCons entry point: Import, env and COMMAND_LINE_TARGETS come from SCons.
# Imported directly with Python (tests), there is no env and nothing is registered.
try:
    Import('env')  # noqa: F821  # type: ignore[name-defined]
except NameError:
    pass
else:
    register(env, COMMAND_LINE_TARGETS)  # noqa: F821  # type: ignore[name-defined]

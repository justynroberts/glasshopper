# PlatformIO pre-script: before uploading, put a running CYDSynth into its
# bootloader via USB MIDI (see enter_bootloader.py) and point esptool at the
# port that appears. Skipped when --upload-port is given explicitly.
import os
import subprocess

Import("env")  # noqa: F821  (provided by SCons)

PROJECT = env.subst("$PROJECT_DIR")  # noqa: F821
VENV = os.path.join(PROJECT, ".venv")
VENV_PY = os.path.join(VENV, "bin", "python")


def _ensure_venv():
    if os.path.exists(VENV_PY):
        return
    print("Creating .venv with python-rtmidi and pyserial for the upload helper")
    subprocess.check_call(["python3", "-m", "venv", VENV])
    subprocess.check_call([VENV_PY, "-m", "pip", "install", "-q", "python-rtmidi", "pyserial"])


def before_upload(source, target, env):
    if env.GetProjectOption("upload_port", None):
        return
    _ensure_venv()
    result = subprocess.run(
        [VENV_PY, os.path.join(PROJECT, "tools", "enter_bootloader.py")],
        capture_output=True, text=True,
    )
    if result.returncode != 0:
        print("upload_reset: " + result.stderr.strip())
        print("upload_reset: hold BOOT and tap RESET, or use Info > Update mode on the screen")
        return
    port = result.stdout.strip()
    print("upload_reset: bootloader on " + port)
    env.Replace(UPLOAD_PORT=port)


env.AddPreAction("upload", before_upload)  # noqa: F821

@rem Starts emu-test.ps1 (see docker/emu-test.sh for what the arguments do), whatever this PC's script policy is.
@powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0emu-test.ps1" %*

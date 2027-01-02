@rem Starts check.ps1 (see docker/check.sh for what the arguments do), whatever this PC's script policy is.
@powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0check.ps1" %*

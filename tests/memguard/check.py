"""Check specific subprocess outcomes rather than accepting arbitrary failures."""
import resource
import signal
import subprocess
import sys


def check(binary, case, code=0, message=None):
    process = subprocess.run([binary, case], capture_output=True, timeout=45, check=False)
    if process.returncode != code or (message and message not in process.stderr):
        raise SystemExit(f"{case}: expected {code}, got {process.returncode}\n{process.stderr!r}")


if __name__ == "__main__":
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    binary, mode = sys.argv[1:]
    check(binary, "native" if mode in ("off", "sampled") else "api")
    if mode != "off":
        check(binary, "threads")
    if mode in ("canary", "guard-page"):
        for case in ("double", "invalid", "underflow", "overflow"):
            check(binary, case, 134, b"Lorica memguard:")
    if mode == "guard-page":
        check(binary, "uaf", -signal.SIGSEGV)
        check(binary, "page-overflow", -signal.SIGSEGV)
        check(binary, "full")
    if mode == "sampled":
        check(binary, "sample")

# PlatformIO extra_script: native env uchun OpenSSL (libcrypto) yo'llarini topadi.
# Tartib: OPENSSL_DIR env -> Homebrew (openssl@3) -> tizim (/usr).
import os
import subprocess

Import("env")  # noqa: F821


def find_prefix():
    if os.environ.get("OPENSSL_DIR"):
        return os.environ["OPENSSL_DIR"]
    try:
        out = subprocess.run(["brew", "--prefix", "openssl@3"], capture_output=True, text=True, check=True)
        return out.stdout.strip()
    except Exception:
        return "/usr"


prefix = find_prefix()
env.Append(CPPPATH=[os.path.join(prefix, "include")], LIBPATH=[os.path.join(prefix, "lib")], LIBS=["crypto"])  # noqa: F821

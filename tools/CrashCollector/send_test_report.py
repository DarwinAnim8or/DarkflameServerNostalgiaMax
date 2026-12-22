"""Sends a test report the way the client does: same Windows HTTP library, user agent, flags and HTTP/1.0 request.

Use it to check the tunnel before patching anyone's client. Windows only.
Usage: python send_test_report.py https://dmp.lbbstudios.net [some.mdmp]
"""
import base64
import ctypes
import sys
import time
from ctypes import wintypes
from pathlib import Path
from urllib.parse import urlsplit

FLAGS = 0x84401000     # what FUN_0064a740 passes
FLAG_SECURE = 0x00800000


def build_body(text: bytes, dump_name: bytes, dump: bytes) -> bytes:
    raw = b"LUCF\0" + text + b"KkK170891tpbkKk__FV_KKKkkkjjwq" + bytes([len(dump_name)]) + dump_name + dump
    return b"crashlog=" + base64.b64encode(raw)


def post(url: str, body: bytes):
    u = urlsplit(url)
    secure = u.scheme == "https"
    net = ctypes.WinDLL("wininet", use_last_error=True)
    H, W, D = ctypes.c_void_p, wintypes.LPCWSTR, wintypes.DWORD
    net.InternetOpenW.restype = net.InternetConnectW.restype = net.HttpOpenRequestW.restype = H
    net.InternetOpenW.argtypes = [W, D, W, W, D]
    net.InternetConnectW.argtypes = [H, W, wintypes.WORD, W, W, D, D, ctypes.c_size_t]
    net.HttpOpenRequestW.argtypes = [H, W, W, W, W, H, D, ctypes.c_size_t]
    net.HttpSendRequestW.argtypes = [H, W, D, ctypes.c_char_p, D]
    net.HttpQueryInfoW.argtypes = [H, D, H, H, H]
    net.InternetReadFile.argtypes = [H, H, D, H]

    def check(result):
        if not result:
            sys.exit(f"Could not send it: Windows error {ctypes.get_last_error()}")
        return result

    session = check(net.InternetOpenW("NetDevil, LTD.", 0, None, None, 0))
    conn = check(net.InternetConnectW(session, u.hostname, u.port or (443 if secure else 80), "", "", 3, 0, 0))
    req = check(net.HttpOpenRequestW(conn, "POST", "/dyn/lucrash.php", "HTTP/1.0", "", None,
                                     FLAGS | (FLAG_SECURE if secure else 0), 0))
    headers = "Content-Type: application/x-www-form-urlencoded\r\n"
    check(net.HttpSendRequestW(req, headers, len(headers), body, len(body)))
    status, size = D(), D(4)
    check(net.HttpQueryInfoW(req, 19 | 0x20000000, ctypes.byref(status), ctypes.byref(size), None))
    buf, got = ctypes.create_string_buffer(300), D()
    net.InternetReadFile(req, buf, 300, ctypes.byref(got))
    return status.value, buf.raw[:got.value].decode("utf-8", "replace")


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    dump = Path(sys.argv[2]).read_bytes() if len(sys.argv) == 3 else b""
    text = f"Test report sent {time.strftime('%Y-%m-%d %H:%M:%S')}\n".encode()
    status, answer = post(sys.argv[1], build_body(text, b"test_Minidump", dump))
    print(status, answer)
    sys.exit(0 if status == 200 and answer == "ok" else 1)

"""Runs pmon_testsource and checks the server the way a phone uses it.
Usage: stream_test.py <path to pmon_testsource>     Exit code 0 = all passed."""
import base64, os, re, socket, struct, subprocess, sys, tempfile, time

failures = 0


def check(ok, what):
    global failures
    print(f"[{' ok ' if ok else 'FAIL'}] {what}", flush=True)
    failures += not ok


def free_port():
    with socket.socket() as s:
        s.bind(("", 0))
        return s.getsockname()[1]


def start(port):
    p = subprocess.Popen([sys.argv[1], str(port)], stdout=subprocess.PIPE, text=True)
    while True:
        line = p.stdout.readline()
        if not line:
            sys.exit("test source did not start")
        m = re.search(r"http://localhost:(\d+)/\?k=(\w+)", line)
        if m:
            return p, int(m[1]), m[2]
        if line.startswith("frame "):  # no address was printed
            p.kill()
            sys.exit("no network connection: connect to a network to run this test")


def get(port, path, host=None, extra=""):
    s = socket.create_connection(("127.0.0.1", port), timeout=5)
    s.sendall(f"GET {path} HTTP/1.1\r\nHost: {host or f'127.0.0.1:{port}'}\r\n{extra}\r\n".encode())
    return s


def fetch(*args, **kw):
    with get(*args, **kw) as s:
        data = b""
        while chunk := s.recv(65536):
            data += chunk
    head, _, body = data.partition(b"\r\n\r\n")
    return int(head.split()[1]), body


def upgrade(port, key, origin=None):
    ws_key = base64.b64encode(os.urandom(16)).decode()
    return get(port, f"/ws?k={key}", extra=f"Upgrade: websocket\r\nSec-WebSocket-Version: 13\r\n"
               f"Sec-WebSocket-Key: {ws_key}\r\nOrigin: {origin or f'http://127.0.0.1:{port}'}\r\n")


def read_exact(f, n):
    data = f.read(n)
    if len(data) != n:
        raise EOFError
    return data


def read_frame(f):
    b0, b1 = read_exact(f, 2)
    n = b1 & 127
    if n == 126: n = struct.unpack(">H", read_exact(f, 2))[0]
    elif n == 127: n = struct.unpack(">Q", read_exact(f, 8))[0]
    return b0 & 15, read_exact(f, n)


def jpeg_size(j):
    i = 2
    while i < len(j):
        marker, n = j[i + 1], struct.unpack(">H", j[i + 2:i + 4])[0]
        if marker in (0xC0, 0xC2):
            h, w = struct.unpack(">HH", j[i + 5:i + 9])
            return w, h
        i += 2 + n


def pixel(jpg, x, y):
    """(r, g, b) of one pixel, decoded by macOS."""
    with tempfile.TemporaryDirectory() as d:
        with open(f"{d}/a.jpg", "wb") as out: out.write(jpg)
        subprocess.run(["sips", "-s", "format", "bmp", f"{d}/a.jpg", "--out", f"{d}/a.bmp"],
                       check=True, stdout=subprocess.DEVNULL)
        with open(f"{d}/a.bmp", "rb") as src: b = src.read()
    offset, w, h, bpp = (*struct.unpack("<I", b[10:14]), *struct.unpack("<ii", b[18:26]), b[28] // 8)
    row = y if h < 0 else h - 1 - y
    i = offset + row * ((w * bpp + 3) & ~3) + x * bpp
    return b[i + 2], b[i + 1], b[i]


def near(a, b): return all(abs(p - q) < 12 for p, q in zip(a, b))


proc, port, key = start(free_port())
try:
    code, page = fetch(port, f"/?k={key}")
    check(code == 200 and b"<title>PocketMonitor</title>" in page and page.rstrip().endswith(b"</html>"), "viewer page")
    code, jpg = fetch(port, f"/snapshot.jpg?k={key}")
    check(code == 200 and jpg[:2] == b"\xff\xd8" and jpeg_size(jpg) == (1920, 1080), "snapshot is a 1920x1080 JPEG")
    check(near(pixel(jpg, 960, 20), (255, 0, 0)) and near(pixel(jpg, 400, 200), (192, 192, 0)),
          "picture is the right way up with the right colours")
    check(fetch(port, f"/?k={key}", host="evil.example")[0] == 403, "foreign Host refused")
    with upgrade(port, key, origin="http://evil.example") as s:
        check(b" 403 " in s.recv(100), "foreign WebSocket Origin refused")

    s = upgrade(port, key)
    f = s.makefile("rb")
    status = f.readline()
    while f.readline() != b"\r\n": pass
    check(b" 101 " in status, "WebSocket upgrade")
    t0, frames = time.time(), 0
    while time.time() - t0 < 4:
        op, data = read_frame(f)
        frames += op == 2 and data[:2] == b"\xff\xd8" and data[-2:] == b"\xff\xd9"
    fps = frames / 4
    check(fps > 20, f"live video at {fps:.0f} fps (source is 30)")

    # Phones vanish without saying goodbye: reset the connection mid-stream.
    for _ in range(5):
        x = upgrade(port, key)
        x.recv(1000)
        x.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        x.close()
    # ... or stop reading (screen locked) while others keep watching.
    stuck = upgrade(port, key)
    t0, frames = time.time(), 0
    while time.time() - t0 < 4:
        frames += read_frame(f)[0] == 2
    check(proc.poll() is None and frames / 4 > 20, "other phones dropping or stalling don't disturb the stream")
    stuck.close()

    # Bad Wi-Fi: a phone that reads nothing for 2 seconds is slow, not gone.
    time.sleep(2)
    try: slow_ok = all(read_frame(f)[0] in (2, 9) for _ in range(60))
    except (EOFError, OSError): slow_ok = False
    check(slow_ok, "a slow phone stays connected")

    for _ in range(10): code = fetch(port, "/?k=wrongkey")[0]
    check(code == 403 and fetch(port, f"/?k={key}")[0] == 429, "locked out after 10 wrong passwords")
    s.close()
finally:
    proc.kill()
    proc.wait()

# A restart must get the same port, or bookmarked addresses would break.
proc, again, _ = start(port)
check(again == port, "same port after a restart")
# A port another program uses is skipped, not shared.
other, next_port, _ = start(port)
check(next_port != port, "busy port is skipped")
for p in (proc, other):
    p.kill()
    p.wait()
print("FAILED" if failures else "ALL PASSED")
sys.exit(1 if failures else 0)

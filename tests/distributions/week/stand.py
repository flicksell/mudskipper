"""Stand-ins on this machine: a proxy that passes on, a TLS-replacing proxy, and a server that answers badly.
usage: stand.py proxy <port> <log> | mitm <port> <log> <cert> <key> <roots> | bad <port> <log> <status>[:retry-after] | drop <port> <log> <bytes>"""
import select, socket, ssl, sys, threading
kind, port, log = sys.argv[1], int(sys.argv[2]), open(sys.argv[3], "a", buffering=1)
def pipe(a, b, limit=None):
    n = 0
    try:
        while data := a.recv(65536):
            if limit is not None and n + len(data) > limit:
                b.sendall(data[: limit - n]); break
            b.sendall(data); n += len(data)
    except OSError: pass
    for s in (a, b):
        try: s.shutdown(socket.SHUT_RDWR)
        except OSError: pass
def both(a, b):
    """Passes on what either side of two TLS connections sends, until one ends."""
    try:
        while True:
            ready = [s for s in (a, b) if s.pending()] or select.select([a, b], [], [], 120)[0]
            if not ready: break
            for s in ready:
                data = s.recv(65536)
                if not data: return
                (b if s is a else a).sendall(data)
    except OSError: pass
    finally: a.close(); b.close()
def head(c):
    data = b""
    while b"\r\n\r\n" not in data:
        got = c.recv(4096)
        if not got: break
        data += got
    return data
def serve(c):
    try:
        data = head(c)
        line = data.split(b"\r\n", 1)[0].decode("latin1"); log.write(line + "\n")
        if kind in ("proxy", "mitm", "drop"):
            method, target = line.split()[:2]
            if method != "CONNECT": c.close(); return
            host, p = target.rsplit(":", 1)
            c.sendall(b"HTTP/1.1 200 ok\r\n\r\n")
            up = socket.create_connection((host, int(p)), 20)
            if kind == "mitm":
                ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(sys.argv[4], sys.argv[5])
                ctx.set_alpn_protocols(["http/1.1"])
                c = ctx.wrap_socket(c, server_side=True)
                cc = ssl.create_default_context(cafile=sys.argv[6]); cc.set_alpn_protocols(["http/1.1"])
                up = cc.wrap_socket(up, server_hostname=host)
            up.settimeout(None)
            if kind == "mitm": both(c, up); return
            threading.Thread(target=pipe, args=(c, up), daemon=True).start()
            pipe(up, c, int(sys.argv[4]) if kind == "drop" else None)
        else:
            status, _, after = sys.argv[4].partition(":")
            body = b"<html>no</html>"
            c.sendall(f"HTTP/1.1 {status} No\r\nContent-Length: {len(body)}\r\n".encode() + (f"Retry-After: {after}\r\n".encode() if after else b"") + b"Connection: close\r\n\r\n" + body); c.close()
    except Exception as e: log.write(f"! {e!r}\n")
s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(("127.0.0.1", port)); s.listen(50)
while True:
    c, _ = s.accept(); threading.Thread(target=serve, args=(c,), daemon=True).start()

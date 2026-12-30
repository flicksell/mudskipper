"""The networks a user can sit in, on one machine: proxies that pass a connection on, ask for a password,
replace certificates, answer in place of the server or break off, and a machine that finds no server."""

import base64
import contextlib
import select
import socket
import ssl
import struct
import subprocess
import threading
import urllib.request
from pathlib import Path

# What mud and the install script ask for. Named one by one: the machine of the CI talks to other
# servers of GitHub while the sessions are played.
SERVERS = ("github.com", "www.github.com", "codeload.github.com", "raw.githubusercontent.com",
           "objects.githubusercontent.com", "release-assets.githubusercontent.com", "zlib.net", "www.zlib.net",
           "sqlite.org", "www.sqlite.org")


class Authority:
    """A company's own authority for certificates, and those it makes for the servers people visit."""

    def __init__(self, folder, openssl):
        self.folder = Path(folder)
        self.folder.mkdir(parents=True, exist_ok=True)
        self.openssl = openssl
        self.contexts = {}
        self.lock = threading.Lock()
        self.certificate = self.folder / "company.crt"
        (self.folder / "openssl.cnf").write_text(
            "[req]\ndistinguished_name = name\n[name]\n[authority]\nbasicConstraints = critical, CA:TRUE\n"
            "keyUsage = critical, keyCertSign, cRLSign\nsubjectKeyIdentifier = hash\n", encoding="ascii")
        self.run("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", "company.key", "-out", "company.crt",
                 "-days", "30", "-subj", "/CN=Contoso Web Inspection", "-config", "openssl.cnf",
                 "-extensions", "authority")

    def run(self, *arguments):
        subprocess.run([self.openssl, *arguments], cwd=self.folder, check=True, capture_output=True)

    def context(self, host):
        with self.lock:
            if host not in self.contexts:
                (self.folder / f"{host}.ext").write_text(
                    f"subjectAltName = DNS:{host}\nextendedKeyUsage = serverAuth\nbasicConstraints = CA:FALSE\n",
                    encoding="ascii")
                self.run("req", "-new", "-newkey", "rsa:2048", "-nodes", "-keyout", f"{host}.key", "-out",
                         f"{host}.csr", "-subj", f"/CN={host}", "-config", "openssl.cnf")
                self.run("x509", "-req", "-in", f"{host}.csr", "-CA", "company.crt", "-CAkey", "company.key",
                         "-CAcreateserial", "-days", "20", "-extfile", f"{host}.ext", "-out", f"{host}.crt")
                context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
                context.load_cert_chain(self.folder / f"{host}.crt", self.folder / f"{host}.key")
                self.contexts[host] = context
            return self.contexts[host]


class Proxy:
    """An HTTP proxy. What it does with a connection can be changed while it runs:

    authority  replaces the certificates of the servers with those of this one
    password   `name:password` it asks for
    answer     answers each request with this status in place of the server (needs `authority`)
    cut        breaks a connection off after so many bytes from the server
    stall      sends nothing more after so many"""

    def __init__(self):
        self.addresses = {}
        for host in SERVERS:
            with contextlib.suppress(OSError):
                self.addresses[host] = socket.gethostbyname(host)
        self.authority = self.password = self.answer = self.cut = self.stall = None
        self.asked = []
        self.closing = threading.Event()
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.port = self.listener.getsockname()[1]
        self.url = f"http://127.0.0.1:{self.port}"
        threading.Thread(target=self.accept, daemon=True).start()

    def close(self):
        self.closing.set()
        self.listener.close()

    def take_asked(self):
        asked, self.asked = self.asked, []
        return asked

    def accept(self):
        while not self.closing.is_set():
            try:
                client, _ = self.listener.accept()
            except OSError:
                return
            threading.Thread(target=self.serve, args=(client,), daemon=True).start()

    @staticmethod
    def head(connection):
        told = b""
        while b"\r\n\r\n" not in told:
            part = connection.recv(4096)
            if not part:
                return ""
            told += part
        return told.decode("latin-1")

    @staticmethod
    def fetch(client, url):
        try:
            with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(url, timeout=20) as given:
                content = given.read()
            status = "200 OK"
        except OSError:
            status, content = "502 Bad Gateway", b""
        client.sendall(f"HTTP/1.1 {status}\r\nContent-Length: {len(content)}\r\nConnection: close\r\n\r\n".encode()
                       + content)

    def serve(self, client):
        with contextlib.suppress(OSError), client:
            head = self.head(client)
            if not head:
                return
            method, target, _ = head.split("\r\n")[0].split(" ", 2)
            self.asked.append(f"{method} {target}")
            if self.password:
                token = base64.b64encode(self.password.encode()).decode()
                if f"basic {token}".lower() not in head.lower():
                    client.sendall(b"HTTP/1.1 407 Proxy Authentication Required\r\n"
                                   b'Proxy-Authenticate: Basic realm="Contoso"\r\nContent-Length: 0\r\n'
                                   b"Connection: close\r\n\r\n")
                    return
            if method != "CONNECT":  # http, as for the lists of revoked certificates
                self.fetch(client, target)
                return
            host, port = target.rsplit(":", 1)
            if self.answer:
                client.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
                with self.authority.context(host).wrap_socket(client, server_side=True) as inside:
                    asked = self.head(inside)
                    self.asked.append("  " + asked.split("\r\n")[0])
                    text = b"You have exceeded a secondary rate limit.\n"
                    inside.sendall(f"HTTP/1.1 {self.answer}\r\nContent-Type: text/plain\r\nRetry-After: 60\r\n"
                                   f"Content-Length: {len(text)}\r\nConnection: close\r\n\r\n".encode() + text)
                return
            try:
                server = socket.create_connection((self.addresses.get(host, host), int(port)), 20)
            except OSError:
                client.sendall(b"HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
                return
            server.settimeout(None)
            client.sendall(b"HTTP/1.1 200 Connection established\r\n\r\n")
            if self.authority:
                client = self.authority.context(host).wrap_socket(client, server_side=True)
                outside = ssl.create_default_context()
                # A ticket of TLS 1.3 wakes select() with nothing to pass on.
                outside.maximum_version = ssl.TLSVersion.TLSv1_2
                server = outside.wrap_socket(server, server_hostname=host)
            with client, server:
                self.pass_on(client, server)

    def pass_on(self, client, server):
        sent = 0
        both = (client, server)
        while True:
            ready = [end for end in both if getattr(end, "pending", int)()] or select.select(both, (), (), 600)[0]
            if not ready:
                return
            for end in ready:
                part = end.recv(16384)
                if not part:
                    return
                if end is client:
                    server.sendall(part)
                    continue
                sent += len(part)
                if self.stall is not None and sent > self.stall:
                    self.asked.append(f"  (nothing more after {sent - len(part)} bytes)")
                    self.closing.wait(600)
                    return
                if self.cut is not None and sent > self.cut:
                    self.asked.append(f"  (broken off after {sent - len(part)} bytes)")
                    for broken in both:  # as when the line is gone: no goodbye
                        broken.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("hh", 1, 0))
                    return
                client.sendall(part)


def _powershell(script):
    return subprocess.run(["powershell.exe", "-NoProfile", "-Command", script], capture_output=True, text=True)


@contextlib.contextmanager
def no_servers():
    """The machine finds none of SERVERS, as one without a network: their names are asked of a server
    of names that knows none."""
    address = "127.0.0.77"
    names = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    names.bind((address, 53))

    def answer():
        with contextlib.suppress(OSError):
            while True:
                asked, whom = names.recvfrom(4096)
                no_such_name = b"\x81\x83"
                question = asked[12:asked.index(b"\0", 12) + 5]
                names.sendto(asked[:2] + no_such_name + b"\0\1" + bytes(6) + question, whom)

    threading.Thread(target=answer, daemon=True).start()
    quoted = ",".join(f"'{name}'" for name in SERVERS)
    said = _powershell(f"$ErrorActionPreference = 'Stop'; foreach ($name in {quoted}) "
                       f"{{ Add-DnsClientNrptRule -Namespace $name -NameServers {address} }}; Clear-DnsClientCache")
    try:
        if said.returncode != 0:
            raise RuntimeError(said.stderr)
        try:
            found = socket.gethostbyname("github.com")
        except OSError:
            found = None
        if found:
            raise RuntimeError(f"github.com is still found, at {found}")
        yield
    finally:
        _powershell(f"Get-DnsClientNrptRule | Where-Object {{ $_.NameServers -contains '{address}' }} | "
                    "Remove-DnsClientNrptRule -Force; Clear-DnsClientCache")
        names.close()

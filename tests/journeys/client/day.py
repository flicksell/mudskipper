"""An HTTP client: fetches a news feed over TLS and shows what is in it."""

import contextlib
import functools
import http.server
import shutil
import ssl
import subprocess
import threading

from person import WINDOWS

PORT = 18443
URL = f"https://localhost:{PORT}/news.xml"


@contextlib.contextmanager
def server(folder, certificate, key):
    """An HTTPS server for the files of `folder`, as a colleague would run one."""
    quiet = type("Quiet", (http.server.SimpleHTTPRequestHandler,), {"log_message": lambda *arguments: None})
    serving = http.server.ThreadingHTTPServer(("127.0.0.1", PORT), functools.partial(quiet, directory=str(folder)))
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(certificate, key)
    serving.socket = context.wrap_socket(serving.socket, server_side=True)
    threading.Thread(target=serving.serve_forever, daemon=True).start()
    try:
        yield
    finally:
        serving.shutdown()


def certificate(folder):
    tool = shutil.which("openssl") or "C:/Program Files/Git/usr/bin/openssl.exe"
    subprocess.run([tool, "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=localhost",
                    "-addext", "subjectAltName=DNS:localhost", "-keyout", "key.pem", "-out", "local.pem"],
                   cwd=folder, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

GTEST = 'googletest = { version = "1.18.0", targets = ["GTest::gtest_main"] }'


def play(me):
    me.run("mud new feeds")
    me.cd("feeds")
    me.run("mud search xml", has=["pugixml"])
    me.run("mud info curl", has=["curl"])
    me.run("mud add curl pugixml", has=["Adding curl", "Adding pugixml"])
    me.take("include/feeds/feed.hpp", "src/feed.cpp", "src/fetch.cpp", "src/main.cpp", "tests/news.xml")
    me.run("mud build", has=["Finished dev", "isolated"])
    certificate(me.cwd)
    with server(me.cwd / "tests", me.cwd / "local.pem", me.cwd / "key.pem"):
        me.run(f"mud run -- {URL} local.pem", has=["Harbour news: 2 entries", "Fog & ice until Friday"])
        me.run(f"mud run -- {URL}", code=1, has=["feeds: https://localhost"])  # nobody vouches for it
        me.run(f"mud run -- {URL}.gone local.pem", code=1, has=["feeds: https://localhost"])
        me.run("mud run -- https://github.com/fmtlib/fmt/releases.atom", has=["Release notes from fmt"])

        me.run("mud add googletest --dev", has=["Adding googletest"])
        me.take("tests/feed.cpp")
        me.run("mud test", code=1, has=["has no main()", "GTest::gtest_main"])
        me.edit("mud.toml", 'googletest = "1.18.0"', GTEST)
        me.run("mud test", has=["100% tests passed"])

        me.run("mud add cxxopts", has=["Adding cxxopts"])
        me.take("src/main.cpp", version="later")
        me.run(f"mud run -- {URL} --ca local.pem -n 1", has=["The ferry sails again"], lacks=["Fog & ice"])
        me.run("mud run -- --help", has=["Shows what is new in a feed", "--count"])
        me.run("mud build --release", has=["Finished release"])
        me.run(f"{me.program('feeds', 'release')} {URL} --ca local.pem", has=["Harbour news: 2 entries"])
    me.update()
    me.run("mud tree", has=["curl", "pugixml"] + ([] if WINDOWS else ["openssl"]))
    me.run("mud remove cxxopts", has=["Removing cxxopts"])
    me.take("src/main.cpp")
    me.run("mud build", has=["Finished dev"])

    me.rename("src/fetch.cpp", "src/download.cpp")
    me.run("mud build", has=["Configuring", "Finished dev"])
    me.take("src/bin/feed-titles.cpp")
    me.run("mud run --bin feed-titles", has=["The ferry sails again"])
    me.breaks("src/download.cpp", "std::string body;", "string body;", ["string"])
    me.ends_the_day(["curl", "pugixml", "googletest"])

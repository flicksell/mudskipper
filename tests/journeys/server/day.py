"""A small HTTP server: two routes, and notes sent and answered as JSON."""

from person import WINDOWS

PORT = 18080
STOPPED = {0, 1} if WINDOWS else 0  # after Ctrl-C PowerShell ends with 1 whatever the program does
CURL = "curl.exe -s -S" if WINDOWS else "curl -sS"  # `curl` alone is another command in PowerShell
URL = f"http://127.0.0.1:{PORT}"


def play(me):
    me.run("mud new notes")
    me.cd("notes")
    me.run("mud search http", has=["crow", "cpp-httplib"], lacks=["zlib"])
    me.run("mud search http server", has=["crow", "cpp-httplib"], lacks=["curl"])
    me.run("mud add crow nlohmann-json", has=["Adding crow", "Adding nlohmann-json"])
    me.take("include/notes/api.hpp", "src/api.cpp", "src/main.cpp")
    me.run("mud build", has=["Finished dev", "isolated"])
    me.write("milk.json", '{"text": "buy milk"}\n')
    me.write("empty.json", "{}\n")
    server = me.start(f"mud run -- {PORT}", PORT)
    me.run(f"{CURL} {URL}/health", has=['{"ok":true}'])
    me.run(f'{CURL} -X POST -d "@milk.json" {URL}/notes', has=['{"id":1}'])
    me.run(f'{CURL} -X POST -d "@empty.json" {URL}/notes', has=["a note needs a text"])
    me.run(f"{CURL} {URL}/notes", has=['{"notes":["buy milk"]}'])
    me.stop(server, STOPPED, has=["Running"], lacks=["error"])

    me.run("mud add doctest --dev", has=["Adding doctest"])
    me.take("tests/api.cpp")
    me.run("mud test", has=["100% tests passed"])

    me.run("mud add spdlog", has=["Adding spdlog"])
    me.take("src/main.cpp", version="later")
    server = me.start(f"mud run -- {PORT}", PORT)
    me.run(f'{CURL} -X POST -d "@milk.json" {URL}/notes', has=['{"id":1}'])
    me.stop(server, STOPPED, has=[f"listening on port {PORT}", "stopped with 1 notes"], lacks=["error"])
    me.run("mud test --release", has=["100% tests passed", "Finished release"])
    server = me.start(f"{me.program('notes', 'release')} {PORT}", PORT)
    me.run(f"{CURL} {URL}/health", has=['{"ok":true}'])
    me.stop(server, STOPPED, has=["stopped with 0 notes"])
    me.run("mud update", has=["up to date"])
    me.run("mud tree", has=["crow", "asio", "spdlog", "fmt"])
    me.run("mud remove spdlog", has=["Removing spdlog"])
    me.run("mud update", has=["Removing fmt from mud.lock"])  # which only spdlog needed
    me.run("mud build", code=1, has=["main.cpp", "spdlog/spdlog.h", "mud add spdlog"])
    me.take("src/main.cpp")
    me.run("mud build", has=["Finished dev"])

    me.rename("src/api.cpp", "src/routes.cpp")
    me.run("mud build", has=["Configuring", "Finished dev"])
    me.take("src/bin/check-notes.cpp")
    me.write("notes.jsonl", '{"text": "one"}\n{"txet": "two"}\n')
    me.run("mud run --bin check-notes", has=["line 2 is no note", "1 of 2 are notes"])
    me.breaks("src/routes.cpp", "texts_.push_back(std::move(text));", "texts_.push_back(std::move(text))", ["error", ";"])
    me.ends_the_day(["crow", "nlohmann-json", "doctest"], brought=["asio"])

"""A server and its client over sockets, with a library that packs what they say."""

PORT = 17000


def play(me):
    me.run("mud new scores")
    me.cd("scores")
    me.run("mud search msgpack", has=["msgpack-cxx"])
    me.run("mud add asio msgpack-cxx", has=["Adding asio", "Adding msgpack-cxx"])
    me.delete("src/main.cpp")
    me.take("include/scores/protocol.hpp", "src/protocol.cpp", "src/exchange.cpp", "src/bin/score-server.cpp",
            "src/bin/score-client.cpp")
    me.run("mud build", has=["Finished dev", "isolated"])
    server = me.start(f"mud run --bin score-server -- {PORT} 1", PORT)
    me.run(f"mud run --bin score-client -- {PORT} Ada 10", has=["Ada 10"])
    me.finish(server, has=[f"waiting at port {PORT}", "answered 1"])

    me.run("mud add doctest --dev", has=["Adding doctest"])
    me.take("tests/protocol.cpp")
    me.run("mud test", has=["100% tests passed"])

    me.run("mud add spdlog", has=["Adding spdlog"])
    me.write("src/bin/score-server.cpp", (me.files / "later/src/score-server.cpp").read_text(encoding="utf-8"))
    me.run("mud build", has=["Finished dev"])
    me.run("mud build --release", has=["Finished release"])
    me.run("mud test --release", has=["100% tests passed"])
    me.run(f"{me.program('score-client', 'release')} 1 Ada 10", code=1, has=["score-client: "])
    me.run("mud update", has=["up to date"])
    me.run("mud remove spdlog", has=["Removing spdlog"])
    me.run("mud update", has=["Removing fmt from mud.lock"])  # which only spdlog needed
    me.take("src/bin/score-server.cpp")
    me.run("mud build", has=["Finished dev"])

    me.rename("src/exchange.cpp", "src/rounds.cpp")
    me.run("mud build", has=["Configuring", "Finished dev"])
    me.take("src/bin/score-crowd.cpp")
    me.run("mud run --bin score-crowd", has=["20 players were answered"])
    me.breaks("src/rounds.cpp", "sent = receive(socket);", "sent = receive();", ["receive"])
    me.ends_the_day(["asio", "msgpack-cxx", "doctest"])

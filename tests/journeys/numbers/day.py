"""A numeric program: the temperature along a rod, with a solver, a comparison and a benchmark."""

GTEST = 'googletest = { version = "1.18.0", targets = ["GTest::gtest_main"] }'


def play(me):
    me.run("mud new heat")
    me.cd("heat")
    me.run("mud search linear algebra", has=["eigen"])
    me.run("mud add eigen", has=["Adding eigen"])
    me.take("include/heat/rod.hpp", "src/rod.cpp", "src/main.cpp")
    me.run("mud run", has=["hottest at 0.60: 104.00", "isolated"])
    me.run("mud run -- 4", has=["hottest at 0.75"], lacks=["Building", "Configuring"])
    me.run("mud add googletest --dev", has=["Adding googletest"])
    me.take("tests/rod.cpp")
    me.run("mud test", code=1, has=["has no main()", "GTest::gtest_main"])
    me.edit("mud.toml", 'googletest = "1.18.0"', GTEST)
    me.run("mud test", has=["100% tests passed"])

    me.run("mud add benchmark", has=["Adding benchmark"])
    me.take("src/bin/bench.cpp")
    me.run("mud run --release --bin bench -- --benchmark_min_time=0.01s", has=["sparse/50", "dense/200"],
           lacks=["***WARNING*** Library was built as DEBUG"])
    me.run("mud build --release", has=["Finished release"], lacks=["Building", "Configuring"])
    me.run(me.program("heat", "release"), has=["hottest at 0.60: 104.00"])

    me.run("mud add fmt", has=["Adding fmt"])
    me.take("src/main.cpp", version="later")
    me.run("mud run --bin heat", has=["  0.60   104.00 **************************"])
    me.update()
    me.run("mud remove fmt", has=["Removing fmt"])
    me.take("src/main.cpp")
    me.run("mud build", has=["Finished dev"])

    me.rename("src/rod.cpp", "src/solve.cpp")
    me.run("mud build", has=["Configuring", "Finished dev"])
    me.take("src/bin/converge.cpp")
    me.run("mud run --bin converge", has=["256 cells: agree"])
    me.breaks("src/solve.cpp", "b(0) += left;", "b(0) += lefft;", ["lefft"])
    me.ends_the_day(["eigen", "benchmark", "googletest"])

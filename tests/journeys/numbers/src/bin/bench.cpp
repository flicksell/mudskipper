#include <benchmark/benchmark.h>

#include <heat/rod.hpp>

static void sparse(benchmark::State& state) {
  for (auto _ : state) benchmark::DoNotOptimize(heat::steady(int(state.range(0)), 20, 80, 400));
}
BENCHMARK(sparse)->Arg(50)->Arg(200);

static void dense(benchmark::State& state) {
  for (auto _ : state) benchmark::DoNotOptimize(heat::steady_dense(int(state.range(0)), 20, 80, 400));
}
BENCHMARK(dense)->Arg(50)->Arg(200);

BENCHMARK_MAIN();

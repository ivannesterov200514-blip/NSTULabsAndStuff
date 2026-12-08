#include "race.h"
#include <benchmark/benchmark.h>

using namespace std;

void race_benchmark(benchmark::State& state) {
    Method method = static_cast<Method>(state.range(0));
    int threadCount = static_cast<int>(state.range(1));
    int symbolCount = static_cast<int>(state.range(2));
    vector<string> data = generate_data(threadCount, symbolCount);
    if (!check_race(data, run_race(data, method))) {
        state.SkipWithError("Race error");
        return;
    }
    state.SetLabel(method_name(method));
    for (auto _ : state) {
        vector<RaceChar> result = run_race(data, method);
        benchmark::DoNotOptimize(result.data());
        benchmark::ClobberMemory();
    }
    state.SetItemsProcessed(state.iterations() * threadCount * symbolCount);
}

void race_args(benchmark::internal::Benchmark* bench) {
    for (int method = 0; method < 6; method++) {
        for (int threads = 2; threads <= 8; threads *= 2) {
            bench->Args({method, threads, 1000});
        }
    }
}

BENCHMARK(race_benchmark)->Apply(race_args)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK_MAIN();
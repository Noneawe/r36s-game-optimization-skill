// mali_counters: samples Mali hardware counters (libGPUCounters, /dev/mali0) every INTERVAL_MS for SECS seconds
// and prints one CSV line per sample (deltas since the previous one). Run as root beside the game.
// Usage: mali_counters [interval_ms=50] [secs=10]. Built by tools/build_mali_counters.sh.
#include <hwcpipe/counter_database.hpp>
#include <hwcpipe/gpu.hpp>
#include <hwcpipe/sampler.hpp>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <vector>
#include <unistd.h>

struct C { hwcpipe_counter id; const char* name; };
#define X(n) {n, #n}
static const C kWanted[] = {
    X(MaliGPUActiveCy), X(MaliFragQueueActiveCy), X(MaliNonFragQueueActiveCy), X(MaliTilerActiveCy), X(MaliFragActiveCy),
    X(MaliExtBusRdBy), X(MaliExtBusWrBy), X(MaliFragThread), X(MaliFragWarp), X(MaliFragLZSKillQd), X(MaliFragEZSKillQd),
    X(MaliFragQueueWaitDepCy), X(MaliFragQueueWaitFinishCy), X(MaliFragQueueWaitFlushCy), X(MaliFragQueueWaitIssueCy),
    X(MaliNonFragQueueWaitDepCy), X(MaliNonFragQueueWaitFinishCy), X(MaliNonFragQueueWaitFlushCy),
    X(MaliFragQueueJob), X(MaliFragQueueTask), X(MaliNonFragQueueJob), X(MaliNonFragQueueTask), X(MaliFragTile), X(MaliFragTileKill),
    X(MaliGeomTotalPrim), X(MaliGeomVisiblePrim), X(MaliGeomZPlaneCullPrim), X(MaliGeomFaceXYPlaneCullPrim), X(MaliGeomFaceCullPrim), X(MaliGeomSampleCullPrim), X(MaliFragRastPrim), X(MaliGeomPlaneCullPrim),
    X(MaliLSIssueCy), X(MaliTexFiltIssueCy), X(MaliTilerPosShadStallCy), X(MaliFragMainPassStallCy),
};

int main(int argc, char** argv) {
    const int interval = argc > 1 ? atoi(argv[1]) : 50;
    const int secs = argc > 2 ? atoi(argv[2]) : 10;
    auto gpu = hwcpipe::gpu(0);
    if (!gpu) { fprintf(stderr, "no /dev/mali0\n"); return 1; }
    auto config = hwcpipe::sampler_config(gpu);
    std::vector<C> used;
    for (const C& c : kWanted) {
        if (config.add_counter(c.id)) fprintf(stderr, "counter not supported: %s\n", c.name);
        else used.push_back(c);
    }
    auto sampler = hwcpipe::sampler<>(config);
    if (auto ec = sampler.start_sampling()) { fprintf(stderr, "start: %s\n", ec.message().c_str()); return 1; }
    printf("t_ms");
    for (const C& c : used) printf(",%s", c.name);
    printf("\n");
    timespec t0; clock_gettime(CLOCK_MONOTONIC, &t0);
    for (int n = 0; n < secs * 1000 / interval; n++) {
        usleep(unsigned(interval) * 1000);
        if (sampler.sample_now()) continue;
        timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
        printf("%.0f", (t.tv_sec - t0.tv_sec) * 1e3 + (t.tv_nsec - t0.tv_nsec) / 1e6);
        for (const C& c : used) {
            hwcpipe::counter_sample s;
            if (sampler.get_counter_value(c.id, s)) printf(",NA");
            else if (s.type == hwcpipe::counter_sample::type::uint64) printf(",%llu", (unsigned long long)s.value.uint64);
            else printf(",%g", s.value.float64);
        }
        printf("\n");
    }
    return 0;
}

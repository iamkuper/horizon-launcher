// Сравнение нагрузки очереди обновлений на Mac.
// Сборка из launcher:
// SDL="$PWD/../prototype/third_party/sdl2"; clang++ -std=c++17 -O2 -I"$SDL/include/SDL2" tools/benchmark_updates.cpp -o /tmp/benchmark_updates $("$SDL/bin/sdl2-config" --static-libs) -framework OpenGL -lz
#define main horizonOriginalMain
#include "../src/main.cpp"
#undef main

#include <cassert>

int main() {
    DownloadProgressThrottle throttle;
    assert(throttle.shouldPublish(0, 100));
    assert(!throttle.shouldPublish(99, 100));
    assert(throttle.shouldPublish(100, 100));
    assert(throttle.shouldPublish(101, 200));
    DownloadProgressThrottle wrap;
    assert(wrap.shouldPublish(UINT32_MAX - 49, 1));
    assert(wrap.shouldPublish(50, 1));

    UpdateService service;
    service.mutex = SDL_CreateMutex();
    service.cond = SDL_CreateCond();
    service.progress = {"GAME00001", "Game", 100, 1000, 1, false};
    service.active = true;
    using Clock = std::chrono::steady_clock;
    for (int test = 0; test < 2; ++test) {
        for (bool optimized : {false, true}) {
            std::vector<long long> times;
            uint64_t digest = 0;
            for (int trial = 0; trial < 8; ++trial) {
                DownloadProgressThrottle limiter;
                uint64_t hash = 0;
                auto start = Clock::now();
                if (test == 0) {
                    // 100 000 callbacks with simulated millisecond timestamps.
                    for (int i = 0; i < 100000; ++i) {
                        if (!optimized || limiter.shouldPublish(i, 1000))
                            UpdateService::setProgress(&service, {"GAME00001", "Game", (uint64_t)i, 1000, 1, false});
                        hash += i;
                    }
                } else {
                    for (int frame = 0; frame < 10000; ++frame) {
                        UpdateProgress shared{};
                        if (optimized)
                            shared = service.snapshot();
                        for (int card = 0; card < 9; ++card) {
                            auto progress = optimized ? shared : service.snapshot();
                            hash += progress.phase + progress.total;
                        }
                    }
                }
                auto end = Clock::now();
                digest = hash;
                if (trial)
                    times.push_back(std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
            }
            std::sort(times.begin(), times.end());
            printf("%s %s median_us=%lld digest=%llu\n", test ? "snapshots" : "progress",
                   optimized ? "after" : "before", times[3], (unsigned long long)digest);
        }
    }
    SDL_DestroyCond(service.cond);
    SDL_DestroyMutex(service.mutex);
}

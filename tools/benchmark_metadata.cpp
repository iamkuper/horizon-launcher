#define main horizonOriginalMain
#include "../src/main.cpp"
#undef main
#include <numeric>
int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: benchmark_metadata catalog.json [neo-fixture.json]\n");
        return 1;
    }
    std::ifstream f(argv[1], std::ios::binary);
    std::string json((std::istreambuf_iterator<char>(f)), {});
    if (json.empty())
        return 1;
    using Clock = std::chrono::steady_clock;
    std::vector<long long> times;
    uint64_t digest = 0;
    size_t count = 0;
    for (int i = 0; i < 9; ++i) {
        auto start = Clock::now();
        auto rows = parsePsvitaAliveStoreCatalog(json);
        auto end = Clock::now();
        if (i)
            times.push_back(
                std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
        count = rows.size();
        uint64_t h = 0;
        for (const auto &r : rows) {
            for (const auto *s : {&r.platform, &r.id, &r.title, &r.version, &r.icon, &r.description,
                                  &r.date, &r.category, &r.fullDescription, &r.requirements,
                                  &r.downloadUrl, &r.gameFilesUrl, &r.gameFilesPath})
                h = h * 31 + hashstr(*s);
            for (const auto &s : r.subcategories)
                h = h * 31 + hashstr(s);
            for (const auto &s : r.screenshots)
                h = h * 31 + hashstr(s);
            h = h * 31 + r.sizeBytes;
            h = h * 31 + r.gameFilesBytes;
        }
        digest = h;
    }
    std::sort(times.begin(), times.end());
    printf("catalog rows=%zu digest=%llu median_us=%lld min_us=%lld\n", count,
           (unsigned long long)digest, times[times.size() / 2], times.front());
    if (argc >= 3) {
        std::ifstream nf(argv[2], std::ios::binary);
        std::string data((std::istreambuf_iterator<char>(nf)), {});
        times.clear();
        uint64_t hash = 0;
        size_t size = 0;
        for (int i = 0; i < 9; i++) {
            std::unordered_map<std::string, SerialStationMeta> out;
            auto start = Clock::now();
            parseNeoVitaDbFeed(data, out);
            auto end = Clock::now();
            if (i)
                times.push_back(
                    std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
            size = out.size();
            hash = 0;
            for (const auto &entry : out)
                hash += hashstr(entry.first) ^ hashstr(entry.second.title) ^
                        hashstr(entry.second.description) ^ hashstr(entry.second.version) ^
                        hashstr(entry.second.downloadUrl);
        }
        std::sort(times.begin(), times.end());
        printf("neo rows=%zu digest=%llu median_us=%lld min_us=%lld\n", size,
               (unsigned long long)hash, times[times.size() / 2], times.front());
    }
    StoreIconLoader loader;
    loader.mutex = SDL_CreateMutex();
    loader.cond = SDL_CreateCond();
    std::vector<std::string> paths;
    for (int i = 0; i < 60; i++)
        paths.push_back("path" + std::to_string(511 - i * 3));
    times.clear();
    for (int n = 0; n < 100; n++) {
        loader.jobs.clear();
        loader.pending.clear();
        for (int i = 0; i < 512; i++) {
            std::string p = "path" + std::to_string(i);
            loader.jobs.push_back({"url", p, "id"});
            loader.pending.insert(p);
        }
        auto start = Clock::now();
        loader.prioritize(paths);
        auto end = Clock::now();
        times.push_back(std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
        if (loader.jobs.size() != 60 || loader.jobs.front().path != paths.front())
            return 2;
    }
    std::sort(times.begin(), times.end());
    printf("queue 512/60 median_us=%lld min_us=%lld\n", times[times.size() / 2], times.front());
    loader.close();
}

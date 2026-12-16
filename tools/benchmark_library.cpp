#define main horizonOriginalMain
#include "../src/main.cpp"
#undef main
int main(int argc, char **argv) {
    if (argc != 2)
        return 1;
    std::string root = argv[1], lib = root + "/app", cache = root + "/apps.tsv";
    auto seed = scan(lib, "", true);
    if (!saveAppsCache(cache, seed))
        return 1;
    using Clock = std::chrono::steady_clock;
    for (bool warm : {false, true}) {
        std::vector<long long> times;
        uint64_t digest = 0;
        size_t count = 0;
        for (int i = 0; i < 8; i++) {
            auto start = Clock::now();
            auto apps = scan(lib, warm ? cache : "", !warm);
            applyCatalog(apps, root + "/catalog.tsv");
            applyCatalog(apps, "data/homebrew_catalog.tsv");
            applyPsvitaAliveCatalog(apps, root + "/alive.tsv");
            auto end = Clock::now();
            if (i)
                times.push_back(
                    std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
            count = apps.size();
            digest = 0;
            for (const auto &a : apps)
                digest = digest * 31 + hashstr(a.id) + hashstr(a.title) + hashstr(a.description) +
                         hashstr(a.version);
        }
        std::sort(times.begin(), times.end());
        printf("%s count=%zu digest=%llu median_us=%lld min_us=%lld\n", warm ? "warm" : "cold",
               count, (unsigned long long)digest, times[times.size() / 2], times.front());
    }
}

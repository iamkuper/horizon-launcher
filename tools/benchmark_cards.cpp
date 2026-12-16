// Сравнивает подготовку видимых карточек без вызовов GPU.
#define main horizonOriginalMain
#include "../src/main.cpp"
#undef main

using BenchClock = std::chrono::steady_clock;

struct CardBenchResult {
    uint64_t digest = 0;
    long long medianUs = 0;
};

template <typename Prepare>
static CardBenchResult measureCards(const std::vector<StoreRelease> &releases, Prepare prepare) {
    std::vector<long long> times;
    uint64_t digest = 0;
    for (int trial = 0; trial < 8; ++trial) {
        auto start = BenchClock::now();
        uint64_t hash = 0;
        for (int frame = 0; frame < 10000; ++frame) {
            for (size_t card = 0; card < 9; ++card) {
                size_t index = (frame / 100 * 7 + card * 97) % releases.size();
                const auto &release = releases[index];
                prepare(index, release, hash);
            }
        }
        auto end = BenchClock::now();
        digest = hash;
        if (trial)
            times.push_back(
                std::chrono::duration_cast<std::chrono::microseconds>(end - start).count());
    }
    std::sort(times.begin(), times.end());
    return {digest, times[times.size() / 2]};
}

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fprintf(stderr, "Usage: benchmark_cards catalog.json\n");
        return 1;
    }
    std::ifstream file(argv[1], std::ios::binary);
    std::string json((std::istreambuf_iterator<char>(file)), {});
    auto releases = parsePsvitaAliveStoreCatalog(json);
    if (releases.empty())
        return 1;
    std::vector<App> apps;
    for (size_t i = 0; i < std::min<size_t>(1000, releases.size()); ++i) {
        App app;
        app.id = releases[i].id;
        apps.push_back(std::move(app));
    }
    auto before = measureCards(releases, [&](size_t, const StoreRelease &release, uint64_t &hash) {
        bool installed = std::any_of(apps.begin(), apps.end(),
                                     [&](const App &app) { return app.id == release.id; });
        hash += installed;
        for (const auto &line : storeTitleLines(release.title))
            hash += hashstr(line);
    });
    auto ids = buildInstalledIds(apps);
    StoreTitleCache titles;
    auto after =
        measureCards(releases, [&](size_t index, const StoreRelease &release, uint64_t &hash) {
            hash += ids.count(release.id) != 0;
            for (const auto &line : titles.get(index, release.title))
                hash += hashstr(line);
        });
    std::printf("before_us=%lld after_us=%lld digest_before=%llu digest_after=%llu\n",
                before.medianUs, after.medianUs, (unsigned long long)before.digest,
                (unsigned long long)after.digest);
    return before.digest == after.digest ? 0 : 2;
}

#pragma once

// Проверка новой версии Horizon в релизах GitHub.

struct SelfRelease {
    std::string version, url;
    int64_t checkedAt = 0;
    std::string updaterUrl; // Пусто, если в релизе нет Horizon Updater.
};

static constexpr const char *selfReleaseApi =
    "https://api.github.com/repos/iamkuper/horizon-launcher/releases/latest";
static constexpr const char *selfDownloadPrefix =
    "https://github.com/iamkuper/horizon-launcher/releases/download/";
static constexpr int64_t selfCheckInterval = 6 * 3600;

// Имя файла Updater в релизе. Расширение не .vpk, чтобы Horizon 0.8.6 и старше
// не приняли его за сам Horizon.
static constexpr const char *updaterAssetName = "/HorizonUpdater.zip";

// Версия релиза в формате APP_VER: 0.8.7 -> 00.87.
static std::string releaseAppVer(const std::string &version) {
    if (version.size() != 5 || version[1] != '.' || version[3] != '.')
        return {};
    for (int i : {0, 2, 4})
        if (!std::isdigit((unsigned char)version[i]))
            return {};
    return std::string("0") + version[0] + "." + version[2] + version[4];
}
static bool validUpdaterUrl(const std::string &url) {
    const std::string prefix = selfDownloadPrefix, name = updaterAssetName;
    return url.compare(0, prefix.size(), prefix) == 0 && url.size() > prefix.size() + name.size() &&
           url.compare(url.size() - name.size(), name.size(), name) == 0 &&
           std::none_of(url.begin(), url.end(), [](unsigned char c) { return c <= ' ' || c >= 127; });
}
// Принимает только VPK из релизов самого Horizon.
static bool validSelfRelease(const SelfRelease &release) {
    const std::string prefix = selfDownloadPrefix;
    if (release.version.empty() || release.version.size() > 24 ||
        release.url.compare(0, prefix.size(), prefix) != 0 || release.url.size() < 4 ||
        release.url.compare(release.url.size() - 4, 4, ".vpk") != 0)
        return false;
    for (unsigned char c : release.version)
        if (!std::isalnum(c) && c != '.' && c != '-')
            return false;
    return std::none_of(release.url.begin(), release.url.end(),
                        [](unsigned char c) { return c <= ' ' || c >= 127; });
}
static bool parseSelfRelease(const std::string &json, SelfRelease &release) {
    std::string tag;
    if (!extractJsonString(json, "tag_name", tag))
        return false;
    release.version = !tag.empty() && tag[0] == 'v' ? tag.substr(1) : tag;
    release.updaterUrl.clear();
    bool found = false;
    const std::string key = "\"browser_download_url\"";
    for (size_t pos = json.find(key); pos != std::string::npos; pos = json.find(key, pos + 1)) {
        SelfRelease candidate = release;
        if (!extractJsonString(json.substr(pos, 1024), "browser_download_url", candidate.url))
            continue;
        if (validUpdaterUrl(candidate.url))
            release.updaterUrl = candidate.url;
        else if (!found && validSelfRelease(candidate)) {
            release.url = candidate.url;
            found = true;
        }
    }
    return found;
}
static SelfRelease readSelfRelease(const std::string &path) {
    SelfRelease release;
    std::ifstream f(path);
    std::string line, time;
    if (!std::getline(f, line))
        return {};
    std::istringstream row(line);
    std::getline(row, time, '\t');
    std::getline(row, release.version, '\t');
    std::getline(row, release.url, '\t');
    std::getline(row, release.updaterUrl, '\t');
    if (!validUpdaterUrl(release.updaterUrl))
        release.updaterUrl.clear();
    if (!validSelfRelease(release))
        return {};
    release.checkedAt = std::strtoll(time.c_str(), nullptr, 10);
    return release;
}
static void writeSelfRelease(const std::string &path, const SelfRelease &release) {
    std::ofstream f(path, std::ios::trunc);
    f << release.checkedAt << '\t' << release.version << '\t' << release.url << '\t'
      << release.updaterUrl << '\n';
}
static bool selfUpdateAvailable(const SelfRelease &release) {
    return validSelfRelease(release) && versionIsNewer(release.version, appVersion);
}

// Запрашивает последний релиз в фоне. Результат забирает основной поток.
struct SelfUpdateCheck {
    SDL_Thread *thread = nullptr;
    std::atomic<bool> done{false};
    SelfRelease result;
    bool ok = false;
    static int run(void *raw) {
        auto &check = *static_cast<SelfUpdateCheck *>(raw);
        std::string body;
        long code = 0;
        check.ok = httpGetJson(selfReleaseApi, body, code) && parseSelfRelease(body, check.result);
        startupMark(check.ok ? "self.update.checked" : "self.update.check_failed",
                    check.result.version.c_str());
        check.done.store(true);
        SDL_Event event{};
        event.type = SDL_USEREVENT;
        SDL_PushEvent(&event);
        return 0;
    }
    bool start() {
        if (thread)
            return false;
        result = {};
        ok = false;
        done.store(false);
        thread = SDL_CreateThread(run, "self-update", this);
        return thread != nullptr;
    }
    bool take(SelfRelease &release) {
        if (!thread || !done.load())
            return false;
        close();
        if (ok)
            release = result;
        return ok;
    }
    void close() {
        if (thread)
            SDL_WaitThread(thread, nullptr);
        thread = nullptr;
    }
    ~SelfUpdateCheck() { close(); }
};

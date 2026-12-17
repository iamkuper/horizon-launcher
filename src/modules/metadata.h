#pragma once

// Получение и кеширование метаданных из сетевых каталогов.

// --- Кэш метаданных NeoVitaDB + SerialStation (meta_cache.tsv) ---
struct MetaCacheEntry {
    std::string id;
    std::string source; // "neovitadb" | "serialstation"
    int64_t fetchedAt = 0;
    bool notFound = false;
    std::string title;
    std::string description;
    std::string version;
    std::string downloadUrl;
    int64_t neoCheckedAt = 0;
};

struct SerialStationMeta {
    bool found = false;
    std::string title;
    std::string description;
    std::string version;
    std::string downloadUrl;
};

static constexpr int64_t metaTtlFoundSec = 7LL * 24 * 3600;
static constexpr int64_t metaTtlNotfoundSec = 3LL * 24 * 3600;

// Извлекает строковое поле JSON с обработкой экранирования.
static bool extractJsonString(const std::string &json, const std::string &key, std::string &out,
                              bool preserveLines = false) {
    std::string needle = "\"" + key + "\"";
    size_t pos = 0;
    while ((pos = json.find(needle, pos)) != std::string::npos) {
        size_t afterKey = pos + needle.size();
        while (afterKey < json.size() && std::isspace((unsigned char)json[afterKey]))
            ++afterKey;
        if (afterKey < json.size() && json[afterKey] == ':') {
            size_t valPos = afterKey + 1;
            while (valPos < json.size() && std::isspace((unsigned char)json[valPos]))
                ++valPos;
            if (valPos < json.size() && json[valPos] == '"') {
                ++valPos;
                std::string value;
                while (valPos < json.size()) {
                    char c = json[valPos++];
                    if (c == '\\' && valPos < json.size()) {
                        char esc = json[valPos++];
                        switch (esc) {
                        case '"':
                            value.push_back('"');
                            break;
                        case '\\':
                            value.push_back('\\');
                            break;
                        case '/':
                            value.push_back('/');
                            break;
                        case 'n':
                            value.push_back(preserveLines ? '\n' : ' ');
                            break;
                        case 'r':
                            if (preserveLines)
                                value.push_back('\r');
                            else
                                value.push_back(' ');
                            break;
                        case 't':
                            value.push_back(preserveLines ? '\t' : ' ');
                            break;
                        case 'u':
                            if (valPos + 4 <= json.size()) {
                                unsigned int cp = (unsigned int)std::strtoul(
                                    json.substr(valPos, 4).c_str(), nullptr, 16);
                                valPos += 4;
                                if (cp < 0x80)
                                    value.push_back((char)cp);
                                else if (cp < 0x800) {
                                    value.push_back((char)(0xc0 | (cp >> 6)));
                                    value.push_back((char)(0x80 | (cp & 63)));
                                } else {
                                    value.push_back((char)(0xe0 | (cp >> 12)));
                                    value.push_back((char)(0x80 | ((cp >> 6) & 63)));
                                    value.push_back((char)(0x80 | (cp & 63)));
                                }
                            }
                            break;
                        default:
                            value.push_back(esc);
                            break;
                        }
                    } else if (c == '"') {
                        out = value;
                        return true;
                    } else {
                        value.push_back(c);
                    }
                }
            }
        }
        pos = afterKey;
    }
    return false;
}

// Выделяет объект JSON, учитывая вложенные структуры и строки.
static std::string extractJsonObject(const std::string &json, const std::string &key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos)
        return {};
    size_t colon = json.find(':', pos + needle.size());
    if (colon == std::string::npos)
        return {};
    size_t braceStart = json.find('{', colon);
    if (braceStart == std::string::npos)
        return {};

    int depth = 0;
    bool inString = false;
    for (size_t i = braceStart; i < json.size(); ++i) {
        char c = json[i];
        if (c == '\\' && inString) {
            ++i;
            continue;
        }
        if (c == '"')
            inString = !inString;
        else if (!inString) {
            if (c == '{')
                ++depth;
            else if (c == '}') {
                --depth;
                if (depth == 0)
                    return json.substr(braceStart, i - braceStart + 1);
            }
        }
    }
    return {};
}

static std::string pickFirstField(const std::vector<std::string> &scopes,
                                  const std::vector<const char *> &keys) {
    std::string val;
    for (const auto &scope : scopes) {
        if (scope.empty())
            continue;
        for (const char *k : keys) {
            if (extractJsonString(scope, k, val) && !val.empty()) {
                return val;
            }
        }
    }
    return {};
}

// Преобразует ответ каталога в записи с метаданными приложений.
static SerialStationMeta parseTitleIdJson(const std::string &json) {
    SerialStationMeta meta;
    if (json.empty())
        return meta;

    std::vector<std::string> scopes = {json,
                                       extractJsonObject(json, "data"),
                                       extractJsonObject(json, "game"),
                                       extractJsonObject(json, "release"),
                                       extractJsonObject(json, "title_id"),
                                       extractJsonObject(json, "title")};

    meta.title = pickFirstField(scopes, {"name", "title", "display_name", "sort_name"});
    meta.description = pickFirstField(scopes, {"description", "summary", "synopsis", "overview"});
    meta.found = !meta.title.empty() || !meta.description.empty();
    return meta;
}

// Читает релизы NeoVitaDB и поля, нужные библиотеке и магазину.
static void parseNeoVitaDbFeed(const std::string &json,
                               std::unordered_map<std::string, SerialStationMeta> &outById) {
    PerformanceScope perfScope("metadata.parse.neo");
    size_t pos = 0;
    while (pos < json.size()) {
        size_t objStart = json.find('{', pos);
        if (objStart == std::string::npos)
            break;
        int depth = 0;
        bool inString = false;
        size_t objEnd = std::string::npos;
        for (size_t i = objStart; i < json.size(); ++i) {
            char c = json[i];
            if (c == '\\' && inString) {
                ++i;
                continue;
            }
            if (c == '"')
                inString = !inString;
            else if (!inString) {
                if (c == '{')
                    ++depth;
                else if (c == '}') {
                    --depth;
                    if (depth == 0) {
                        objEnd = i;
                        break;
                    }
                }
            }
        }
        if (objEnd == std::string::npos)
            break;
        std::string obj = json.substr(objStart, objEnd - objStart + 1);
        pos = objEnd + 1;

        std::string tid;
        if (!extractJsonString(obj, "titleid", tid) && !extractJsonString(obj, "title_id", tid))
            continue;
        for (char &ch : tid)
            if (ch >= 'a' && ch <= 'z')
                ch -= 32;
        if (!validId(tid))
            continue;

        std::string name, desc, version, downloadUrl;
        extractJsonString(obj, "name", name);
        extractJsonString(obj, "version", version);
        extractJsonString(obj, "url", downloadUrl);
        // В каталоге VitaDB пользовательское описание называется
        // «long_description». Также поддерживаем поле «description».
        if (!extractJsonString(obj, "description", desc) || desc.empty())
            extractJsonString(obj, "long_description", desc);
        if (desc.empty())
            extractJsonString(obj, "summary", desc);
        if (desc.empty())
            extractJsonString(obj, "synopsis", desc);
        if (name.empty() && desc.empty() && version.empty() && downloadUrl.empty())
            continue;

        auto &slot = outById[tid];
        if (slot.title.empty() && !name.empty())
            slot.title = name;
        if (slot.description.empty() && !desc.empty())
            slot.description = desc;
        if (slot.version.empty() && !version.empty())
            slot.version = version;
        if (slot.downloadUrl.empty() && downloadUrl.rfind("https://", 0) == 0)
            slot.downloadUrl = downloadUrl;
        slot.found = !slot.title.empty() || !slot.description.empty() || !slot.version.empty() ||
                     !slot.downloadUrl.empty();
    }
}

// Разбирает числовые части версии для сравнения.
static std::vector<uint64_t> versionNumbers(const std::string &value) {
    std::vector<uint64_t> out;
    for (size_t i = 0; i < value.size();) {
        if (!std::isdigit((unsigned char)value[i])) {
            i++;
            continue;
        }
        uint64_t n = 0;
        while (i < value.size() && std::isdigit((unsigned char)value[i])) {
            unsigned d = (unsigned)(value[i++] - '0');
            n = n > (UINT64_MAX - d) / 10 ? UINT64_MAX : n * 10 + d;
        }
        out.push_back(n);
    }
    return out;
}
// Сравнивает версии по числовым компонентам.
static bool versionIsNewer(const std::string &latest, const std::string &installed) {
    auto a = versionNumbers(latest), b = versionNumbers(installed);
    if (a.empty() || b.empty())
        return false;
    for (size_t i = 0; i < std::max(a.size(), b.size()); i++) {
        uint64_t av = i < a.size() ? a[i] : 0, bv = i < b.size() ? b[i] : 0;
        if (av != bv)
            return av > bv;
    }
    return false;
}
// Отсекает служебные версии вроде 00.00.
static bool isPlaceholderVersion(const std::string &value) {
    bool hasDigits = false;
    for (unsigned char c : value) {
        if (std::isdigit(c)) {
            hasDigits = true;
            if (c != '0')
                return false;
        }
    }
    return hasDigits;
}
// Сопоставляем магазин по Title ID независимо от категории в библиотеке.
// Сопоставляет установленные приложения с релизами магазина.
static void applyStoreUpdates(std::vector<App> &apps, const std::vector<StoreRelease> &releases) {
    std::unordered_map<std::string, const StoreRelease *> byId;
    for (const auto &r : releases)
        if (validId(r.id) && !r.version.empty() && !isPlaceholderVersion(r.version) &&
            r.downloadUrl.rfind("https://", 0) == 0) {
            auto it = byId.find(r.id);
            if (it == byId.end() || versionIsNewer(r.version, it->second->version))
                byId[r.id] = &r;
        }
    for (auto &app : apps) {
        if (app.demo || app.isVpk || app.id == storeId)
            continue;
        auto it = byId.find(app.id);
        if (it == byId.end())
            continue;
        const StoreRelease &r = *it->second;
        if (app.latestVersion.empty() || isPlaceholderVersion(app.latestVersion) ||
            !versionIsNewer(app.latestVersion, r.version)) {
            app.latestVersion = r.version;
            app.latestVpkUrl = r.downloadUrl;
        }
    }
}
static bool hasAvailableUpdate(const App &app) {
    return !app.demo && !app.isVpk && !app.version.empty() && !isPlaceholderVersion(app.version) &&
           !app.latestVersion.empty() && !isPlaceholderVersion(app.latestVersion) &&
           versionIsNewer(app.latestVersion, app.version);
}
// Версия в пакете иногда старее версии в магазине. После установки из магазина используем версию каталога,
// пока APP_VER установленного приложения не изменится. Храним Title ID, APP_VER и версию магазина.
struct StoreVersionOverrides {
    SDL_mutex *mutex = nullptr;
    std::string path;
    std::unordered_map<std::string, std::pair<std::string, std::string>> items;
    void init(const std::string &p) {
        path = p;
        if (!mutex)
            mutex = SDL_CreateMutex();
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        items.clear();
        std::ifstream f(path);
        std::string line;
        while (std::getline(f, line)) {
            std::istringstream row(line);
            std::string id, sfo, store;
            std::getline(row, id, '\t');
            std::getline(row, sfo, '\t');
            std::getline(row, store, '\t');
            if (!id.empty() && !store.empty())
                items[id] = {sfo, store};
        }
        SDL_UnlockMutex(mutex);
    }
    void saveLocked() {
        if (path.empty())
            return;
        std::string tmp = path + ".tmp";
        {
            std::ofstream f(tmp, std::ios::trunc);
            if (!f)
                return;
            for (const auto &e : items)
                f << e.first << '\t' << e.second.first << '\t' << e.second.second << '\n';
        }
        std::remove(path.c_str());
        std::rename(tmp.c_str(), path.c_str());
    }
    // При следующем сканировании связываем версию магазина с APP_VER приложения.
    void record(const std::string &id, const std::string &store) {
        if (!mutex || id.empty() || store.empty())
            return;
        SDL_LockMutex(mutex);
        items[id] = {"", store};
        saveLocked();
        SDL_UnlockMutex(mutex);
    }
    void forget(const std::string &id) {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        if (items.erase(id))
            saveLocked();
        SDL_UnlockMutex(mutex);
    }
    // Выбираем версию для отображения с учётом версии в SFO.
    std::string effective(const std::string &id, const std::string &sfoVersion) {
        if (!mutex)
            return sfoVersion;
        std::string out = sfoVersion;
        SDL_LockMutex(mutex);
        auto it = items.find(id);
        if (it != items.end()) {
            if (it->second.first.empty()) {
                it->second.first = sfoVersion;
                saveLocked();
            }
            if (it->second.first == sfoVersion)
                out = it->second.second;
            else {
                items.erase(it);
                saveLocked();
            }
        }
        SDL_UnlockMutex(mutex);
        return out;
    }
    // Возвращаем APP_VER, связанный с сохранённой версией магазина.
    std::string packageVersionOf(const std::string &id) {
        if (!mutex)
            return "";
        SDL_LockMutex(mutex);
        auto it = items.find(id);
        std::string out = it == items.end() ? "" : it->second.first;
        SDL_UnlockMutex(mutex);
        return out;
    }
};
static StoreVersionOverrides storeVersions;
static std::string normalizeVersionTag(const std::string &raw) {
    size_t start = raw.find_first_of("0123456789");
    if (start == std::string::npos)
        return raw.empty() ? "" : ("v " + raw);
    std::string number;
    for (size_t i = start; i < raw.size() && (std::isdigit((unsigned char)raw[i]) || raw[i] == '.');
         i++)
        number.push_back(raw[i]);
    while (!number.empty() && number.back() == '.')
        number.pop_back();
    std::string normalized;
    size_t p = 0;
    while (p < number.size()) {
        size_t q = number.find('.', p);
        if (q == std::string::npos)
            q = number.size();
        size_t nz = p;
        while (nz + 1 < q && number[nz] == '0')
            nz++;
        if (!normalized.empty())
            normalized.push_back('.');
        normalized.append(number, nz, q - nz);
        p = q + 1;
    }
    return normalized.empty() ? "" : "v " + normalized;
}
static int64_t readMetaCheckTime(const std::string &path) {
    std::ifstream f(path);
    int64_t value = 0;
    if (f)
        f >> value;
    return value;
}
static void writeMetaCheckTime(const std::string &path, int64_t value) {
    if (path.empty())
        return;
    std::ofstream f(path, std::ios::trunc);
    if (f)
        f << value << '\n';
}

#ifdef __vita__
static bool setCurlCaBundle(CURL *curl, std::vector<char> &bundle) {
    std::ifstream file("app0:data/cacert.pem", std::ios::binary | std::ios::ate);
    if (!file)
        return false;
    auto length = file.tellg();
    if (length <= 0)
        return false;
    bundle.resize((size_t)length);
    file.seekg(0);
    if (!file.read(bundle.data(), (std::streamsize)length))
        return false;
    curl_blob blob{bundle.data(), bundle.size(), CURL_BLOB_NOCOPY};
    return curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &blob) == CURLE_OK;
}
#endif

// Извлекает метку версии из строки заголовка ответа.
static bool parseEtagHeader(const std::string &line, std::string &out) {
    static const char name[] = "etag:";
    for (size_t i = 0; i < 5; ++i)
        if (i >= line.size() || std::tolower((unsigned char)line[i]) != name[i])
            return false;
    size_t begin = line.find_first_not_of(" \t", 5), end = line.find_last_not_of(" \t\r\n");
    out = begin == std::string::npos || end < begin ? "" : line.substr(begin, end - begin + 1);
    return true;
}

// etag: на входе метка сохраненной копии или пустая строка, на выходе метка нового ответа.
// Если копия не устарела, сервер отвечает 304 без тела, а функция возвращает false.
static bool httpGetJson(const std::string &url, std::string &outBody, long &outHttpCode,
                        int timeoutSeconds = 0, std::string *etag = nullptr) {
    PerformanceScope perfScope("network.http");
    if (timeoutSeconds <= 0) {
#ifdef __vita__
        timeoutSeconds = 24;
#else
        timeoutSeconds = 8;
#endif
    }
    outBody.clear();
    outHttpCode = 0;
#ifndef __vita__
    // Читаем ответ curl как байты: изображения могут содержать нулевые байты.
    auto quote = [](const std::string &value) {
        std::string quoted = "'";
        for (char c : value) {
            if (c == '\'')
                quoted += "'\\''";
            else
                quoted += c;
        }
        return quoted + "'";
    };
    std::string cmd = "curl -fsSL --compressed --connect-timeout 4 --max-time " +
                      std::to_string(std::max(1, timeoutSeconds)) +
                      (etag && !etag->empty() ? " -H " + quote("If-None-Match: " + *etag) : "") +
                      " -w '\\n%{http_code} %header{etag}' " + quote(url);
    FILE *pipe = popen(cmd.c_str(), "r");
    if (!pipe)
        return false;
    char buf[8192];
    std::string raw;
    size_t count;
    while ((count = std::fread(buf, 1, sizeof(buf), pipe)) > 0)
        raw.append(buf, count);
    int status = pclose(pipe);
    if (status != 0)
        return false;
    size_t nl = raw.find_last_of('\n');
    if (nl == std::string::npos)
        return false;
    outHttpCode = std::strtol(raw.c_str() + nl + 1, nullptr, 10);
    if (etag && outHttpCode == 200) {
        size_t space = raw.find(' ', nl);
        *etag = space == std::string::npos ? "" : raw.substr(space + 1);
    }
    outBody = raw.substr(0, nl);
    return outHttpCode == 200;
#else
    struct Buffer {
        std::string *body;
        bool tooLarge;
    };
    Buffer buffer{&outBody, false};
    auto writeData = [](char *data, size_t size, size_t count, void *opaque) -> size_t {
        Buffer *b = (Buffer *)opaque;
        if (size && count > SIZE_MAX / size)
            return 0;
        size_t bytes = size * count;
        if (b->body->size() + bytes > 8u * 1024u * 1024u) {
            b->tooLarge = true;
            return 0;
        }
        b->body->append(data, bytes);
        return bytes;
    };
    CURL *curl = curl_easy_init();
    if (!curl) {
        startupMark("curl.init.failed", url.c_str());
        return false;
    }
    std::vector<char> caBundle;
    if (!setCurlCaBundle(curl, caBundle)) {
        startupMark("curl.ca_bundle.failed");
        curl_easy_cleanup(curl);
        return false;
    }
    if (appClosing.load()) {
        curl_easy_cleanup(curl);
        return false;
    }
    auto stopOnExit = [](void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
        return appClosing.load() ? 1 : 0;
    };
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, +stopOnExit);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    // Пустая строка разрешает все сжатия, с которыми собрана libcurl.
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    std::string newEtag;
    curl_slist *headers = nullptr;
    if (etag) {
        if (!etag->empty())
            headers = curl_slist_append(nullptr, ("If-None-Match: " + *etag).c_str());
        if (headers)
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        auto readHeader = [](char *data, size_t size, size_t count, void *opaque) -> size_t {
            std::string line(data, size * count);
            auto &out = *(std::string *)opaque;
            if (line.rfind("HTTP/", 0) == 0)
                out.clear(); // Новый ответ после перенаправления.
            else
                parseEtagHeader(line, out);
            return size * count;
        };
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, +readHeader);
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &newEtag);
    }
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "HorizonDash/" HORIZON_VERSION);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, std::min(8, std::max(1, timeoutSeconds)));
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, std::max(1, timeoutSeconds));
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
    CURLcode writeFnResult = curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +writeData);
    CURLcode writeDataResult = curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);
    if (writeFnResult != CURLE_OK || writeDataResult != CURLE_OK) {
        char detail[96];
        std::snprintf(detail, sizeof(detail), "write_fn=%d write_data=%d", (int)writeFnResult,
                      (int)writeDataResult);
        startupMark("curl.write_callback.setup_failed", detail);
        curl_easy_cleanup(curl);
        curl_slist_free_all(headers);
        return false;
    }
    CURLcode result = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &outHttpCode);
    char detail[240];
    std::snprintf(detail, sizeof(detail), "url=%s curl=%d (%s) http=%ld bytes=%u overflow=%d",
                  url.c_str(), (int)result, curl_easy_strerror(result), outHttpCode,
                  (unsigned)outBody.size(), buffer.tooLarge ? 1 : 0);
    startupMark("curl.request.result", detail);
    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);
    if (etag && outHttpCode == 200)
        *etag = newEtag;
    return result == CURLE_OK && outHttpCode == 200 && !buffer.tooLarge;
#endif
}

static bool jsonStringAt(const std::string &json, size_t &pos, std::string &out,
                         bool preserveLines = false) {
    while (pos < json.size() && std::isspace((unsigned char)json[pos]))
        pos++;
    if (pos >= json.size() || json[pos] != '"')
        return false;
    pos++;
    out.clear();
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"')
            return true;
        if (c != '\\') {
            out.push_back(c);
            continue;
        }
        if (pos >= json.size())
            break;
        char e = json[pos++];
        switch (e) {
        case '"':
            out.push_back('"');
            break;
        case '\\':
            out.push_back('\\');
            break;
        case '/':
            out.push_back('/');
            break;
        case 'n':
            out.push_back(preserveLines ? '\n' : ' ');
            break;
        case 'r':
            out.push_back(preserveLines ? '\r' : ' ');
            break;
        case 't':
            out.push_back(preserveLines ? '\t' : ' ');
            break;
        case 'u':
            if (pos + 4 <= json.size()) {
                unsigned cp = (unsigned)std::strtoul(json.substr(pos, 4).c_str(), nullptr, 16);
                pos += 4;
                if (cp < 0x80)
                    out.push_back((char)cp);
                else if (cp < 0x800) {
                    out.push_back((char)(0xc0 | (cp >> 6)));
                    out.push_back((char)(0x80 | (cp & 63)));
                } else {
                    out.push_back((char)(0xe0 | (cp >> 12)));
                    out.push_back((char)(0x80 | ((cp >> 6) & 63)));
                    out.push_back((char)(0x80 | (cp & 63)));
                }
            }
            break;
        default:
            out.push_back(e);
            break;
        }
    }
    return false;
}
static bool extractJsonNumber(const std::string &json, const std::string &key, uint64_t &out) {
    std::string needle = "\"" + key + "\"";
    size_t p = json.find(needle);
    if (p == std::string::npos)
        return false;
    p = json.find(':', p + needle.size());
    if (p == std::string::npos)
        return false;
    p++;
    while (p < json.size() && std::isspace((unsigned char)json[p]))
        p++;
    if (p < json.size() && json[p] == '"')
        p++;
    char *end = nullptr;
    unsigned long long n = std::strtoull(json.c_str() + p, &end, 10);
    if (end == json.c_str() + p)
        return false;
    out = (uint64_t)n;
    return true;
}
static uint64_t extractCatalogLinkSize(const std::string &json, const std::string &wantedType,
                                       const std::string &wantedName) {
    size_t key = json.find("\"l\"");
    if (key == std::string::npos)
        return 0;
    size_t arrayStart = json.find('[', key);
    if (arrayStart == std::string::npos)
        return 0;
    size_t arrayEnd = std::string::npos;
    int arrayDepth = 0;
    bool quoted = false;
    for (size_t i = arrayStart; i < json.size(); ++i) {
        char c = json[i];
        if (c == '\\' && quoted) {
            ++i;
            continue;
        }
        if (c == '\"') {
            quoted = !quoted;
            continue;
        }
        if (!quoted) {
            if (c == '[')
                arrayDepth++;
            else if (c == ']' && --arrayDepth == 0) {
                arrayEnd = i;
                break;
            }
        }
    }
    if (arrayEnd == std::string::npos)
        return 0;
    uint64_t total = 0;
    size_t pos = arrayStart + 1;
    while ((pos = json.find('{', pos)) != std::string::npos && pos < arrayEnd) {
        size_t start = pos;
        int depth = 0;
        quoted = false;
        size_t end = std::string::npos;
        for (size_t i = start; i < arrayEnd; ++i) {
            char c = json[i];
            if (c == '\\' && quoted) {
                ++i;
                continue;
            }
            if (c == '\"')
                quoted = !quoted;
            else if (!quoted) {
                if (c == '{')
                    depth++;
                else if (c == '}' && --depth == 0) {
                    end = i;
                    break;
                }
            }
        }
        if (end == std::string::npos)
            break;
        std::string entry = json.substr(start, end - start + 1), type, name;
        uint64_t size = 0;
        if (extractJsonString(entry, "t", type) && type == wantedType &&
            extractJsonString(entry, "n", name) && name == wantedName &&
            extractJsonNumber(entry, "sz", size)) {
            if (UINT64_MAX - total < size)
                return UINT64_MAX;
            total += size;
        }
        pos = end + 1;
    }
    return total;
}
static std::vector<std::string> extractJsonStringArray(const std::string &json,
                                                       const std::string &key) {
    std::vector<std::string> out;
    std::string needle = "\"" + key + "\"";
    size_t p = json.find(needle);
    if (p == std::string::npos)
        return out;
    p = json.find(':', p + needle.size());
    if (p == std::string::npos)
        return out;
    p++;
    while (p < json.size() && std::isspace((unsigned char)json[p]))
        p++;
    if (p >= json.size() || json[p++] != '[')
        return out;
    while (p < json.size()) {
        while (p < json.size() && (std::isspace((unsigned char)json[p]) || json[p] == ','))
            p++;
        if (p >= json.size() || json[p] == ']')
            break;
        std::string value;
        if (!jsonStringAt(json, p, value))
            break;
        if (!value.empty())
            out.push_back(std::move(value));
    }
    return out;
}
// Выбирает ссылку на файл загрузки из данных каталога.
static std::string storeDownloadUrl(const std::string &json, bool gameFiles = false,
                                    std::string *destination = nullptr) {
    size_t key = json.find("\"l\"");
    if (key == std::string::npos)
        return {};
    size_t start = json.find('[', key);
    if (start == std::string::npos)
        return {};
    bool quoted = false;
    int depth = 0;
    size_t object = 0;
    for (size_t i = start + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '\\' && quoted) {
            ++i;
            continue;
        }
        if (c == '"') {
            quoted = !quoted;
            continue;
        }
        if (quoted)
            continue;
        if (c == ']' && depth == 0)
            break;
        if (c == '{') {
            if (depth++ == 0)
                object = i;
        } else if (c == '}' && depth > 0 && --depth == 0) {
            std::string entry = json.substr(object, i - object + 1), type, name, url;
            if (extractJsonString(entry, "t", type) && extractJsonString(entry, "n", name) &&
                type == (gameFiles ? "Game Files" : "Download") &&
                name == (gameFiles ? "Game Files" : "VPK") && extractJsonString(entry, "u", url) &&
                url.rfind("https://", 0) == 0) {
                if (destination)
                    extractJsonString(entry, "xp", *destination);
                return url;
            }
        }
    }
    return {};
}
// Индекс полей верхнего уровня. Значения остаются в исходной строке,
// поэтому большие описания не копируются при поиске соседних полей.
struct JsonObjectIndex {
    struct Field {
        std::string_view key;
        size_t value;
    };
    std::array<Field, 32> fields{};
    size_t count = 0;
    bool valid = false;

    explicit JsonObjectIndex(const std::string &object) {
        size_t pos = 0;
        auto skipSpace = [&]() {
            while (pos < object.size() && std::isspace((unsigned char)object[pos]))
                ++pos;
        };
        auto skipString = [&]() {
            ++pos; // Открывающая кавычка.
            while (pos < object.size()) {
                pos = object.find_first_of("\"\\\\", pos);
                if (pos == std::string::npos)
                    return false;
                if (object[pos++] == '"')
                    return true;
                if (pos < object.size())
                    ++pos;
            }
            return false;
        };
        skipSpace();
        if (pos >= object.size() || object[pos++] != '{')
            return;
        for (;;) {
            skipSpace();
            if (pos >= object.size())
                return;
            if (object[pos] == '}') {
                valid = true;
                return;
            }
            if (object[pos] != '"' || count == fields.size())
                return;
            size_t keyStart = ++pos;
            pos = object.find('"', pos);
            if (pos == std::string::npos)
                return;
            std::string_view key(object.data() + keyStart, pos - keyStart);
            ++pos;
            skipSpace();
            if (pos >= object.size() || object[pos++] != ':')
                return;
            skipSpace();
            if (pos >= object.size())
                return;
            fields[count++] = {key, pos};

            // Пропускаем значение целиком, учитывая вложенные массивы и строки.
            int depth = 0;
            while (pos < object.size()) {
                char c = object[pos];
                if (c == '"') {
                    if (!skipString())
                        return;
                    continue;
                }
                if (depth == 0 && (c == ',' || c == '}'))
                    break;
                if (c == '{' || c == '[')
                    ++depth;
                else if (c == '}' || c == ']') {
                    if (depth == 0)
                        return;
                    --depth;
                }
                ++pos;
            }
            if (pos >= object.size())
                return;
            if (object[pos] == '}') {
                valid = true;
                return;
            }
            ++pos;
        }
    }

    size_t find(std::string_view key) const {
        for (size_t i = 0; i < count; ++i)
            if (fields[i].key == key)
                return fields[i].value;
        return std::string::npos;
    }
};

// Преобразует каталог PSVitaAlive в список релизов магазина.
static std::vector<StoreRelease> parsePsvitaAliveStoreCatalog(const std::string &json) {
    PerformanceScope perfScope("store.catalog.parse");
    std::vector<StoreRelease> out;
    size_t pos = 0;
    while (pos < json.size()) {
        size_t start = json.find('{', pos);
        if (start == std::string::npos)
            break;
        int depth = 0;
        bool quoted = false;
        size_t end = std::string::npos;
        for (size_t i = start; i < json.size(); ++i) {
            char c = json[i];
            if (c == '\\' && quoted) {
                ++i;
                continue;
            }
            if (c == '"')
                quoted = !quoted;
            else if (!quoted) {
                if (c == '{')
                    depth++;
                else if (c == '}' && --depth == 0) {
                    end = i;
                    break;
                }
            }
        }
        if (end == std::string::npos)
            break;
        std::string obj = json.substr(start, end - start + 1);
        pos = end + 1;
        StoreRelease item;
        JsonObjectIndex index(obj);
        auto readString = [&](const char *key, std::string &value, bool preserveLines = false) {
            if (!index.valid)
                return extractJsonString(obj, key, value, preserveLines);
            size_t at = index.find(key);
            return at != std::string::npos && jsonStringAt(obj, at, value, preserveLines);
        };
        auto readStrings = [&](const char *key) {
            if (!index.valid)
                return extractJsonStringArray(obj, key);
            std::vector<std::string> values;
            size_t at = index.find(key);
            if (at == std::string::npos || obj[at] != '[')
                return values;
            ++at;
            while (at < obj.size()) {
                while (at < obj.size() && (std::isspace((unsigned char)obj[at]) || obj[at] == ','))
                    ++at;
                std::string value;
                if (!jsonStringAt(obj, at, value))
                    break;
                if (!value.empty())
                    values.push_back(std::move(value));
            }
            return values;
        };
        readString("tid", item.id);
        for (char &c : item.id)
            if (c >= 'a' && c <= 'z')
                c -= 32;
        readString("n", item.title);
        readString("v", item.version);
        readString("ic", item.icon);
        readString("d", item.description);
        readString("ld", item.fullDescription, true);
        readString("req", item.requirements, true);
        item.downloadUrl = storeDownloadUrl(obj);
        item.gameFilesUrl = storeDownloadUrl(obj, true, &item.gameFilesPath);
        readString("vd", item.date);
        readString("cid", item.category);
        size_t sizeAt = index.find("sz");
        if (index.valid && sizeAt != std::string::npos) {
            if (obj[sizeAt] == '"')
                ++sizeAt;
            item.sizeBytes = std::strtoull(obj.c_str() + sizeAt, nullptr, 10);
        } else if (!index.valid) {
            extractJsonNumber(obj, "sz", item.sizeBytes);
        }
        item.gameFilesBytes = extractCatalogLinkSize(obj, "Game Files", "Game Files");
        item.subcategories = readStrings("sids");
        item.screenshots = readStrings("ss");
        if (item.title.empty() || !validId(item.id))
            continue;
        item.platform = item.category;
        out.push_back(std::move(item));
    }
    std::stable_sort(out.begin(), out.end(), [](const StoreRelease &a, const StoreRelease &b) {
        if (a.date.empty() != b.date.empty())
            return !a.date.empty();
        return a.date > b.date;
    });
    return out;
}
// Сохраняет каталог для последующего запуска без сети.
static bool saveStoreCatalogCache(const std::string &path, const std::vector<StoreRelease> &rows) {
    if (path.empty() || rows.empty())
        return false;
    std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f)
            return false;
        f << "STORE_CATALOG\t5\n";
        for (const auto &r : rows) {
            std::string sids, shots;
            for (const auto &s : r.subcategories) {
                if (!sids.empty())
                    sids.push_back('|');
                sids += sanitizeField(s);
            }
            for (const auto &s : r.screenshots) {
                if (!shots.empty())
                    shots.push_back('|');
                shots += sanitizeField(s);
            }
            f << sanitizeField(r.platform) << '\t' << sanitizeField(r.id) << '\t'
              << sanitizeField(r.title) << '\t' << sanitizeField(r.version) << '\t'
              << sanitizeField(r.icon) << '\t' << sanitizeField(r.description) << '\t'
              << sanitizeField(r.date) << '\t' << r.sizeBytes << '\t' << sanitizeField(r.category)
              << '\t' << sids << '\t' << shots << '\t' << r.gameFilesBytes << '\t'
              << encodeStoreField(r.fullDescription) << '\t' << encodeStoreField(r.requirements)
              << '\t' << encodeStoreField(r.downloadUrl) << '\t' << encodeStoreField(r.gameFilesUrl)
              << '\t' << encodeStoreField(r.gameFilesPath) << '\n';
        }
        f.flush();
        if (!f)
            return false;
    }
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}
// Метка версии каталога хранится рядом с ним. Она действует только для той же сборки Horizon
// и нетронутого файла каталога, иначе каталог нужно скачать заново.
static std::string storeCatalogEtagKey(const std::string &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    std::streamoff size = f ? (std::streamoff)f.tellg() : 0;
    return size > 0 ? std::string(HORIZON_VERSION) + " " + std::to_string((long long)size) : "";
}
static std::string readStoreCatalogEtag(const std::string &path) {
    std::ifstream f(path + ".etag");
    std::string key, etag;
    if (!std::getline(f, key) || !std::getline(f, etag) || key.empty() ||
        key != storeCatalogEtagKey(path))
        return "";
    return etag;
}
static void writeStoreCatalogEtag(const std::string &path, const std::string &etag) {
    std::string key = storeCatalogEtagKey(path);
    if (etag.empty() || key.empty()) {
        std::remove((path + ".etag").c_str());
        return;
    }
    std::ofstream(path + ".etag", std::ios::trunc) << key << '\n' << etag << '\n';
}
// Фоновая синхронизация каталога. Интерфейс забирает готовый результат через take.
struct StoreCatalogSync {
    SDL_mutex *mutex = nullptr;
    SDL_Thread *thread = nullptr;
    bool ready = false, done = false;
    std::string cachePath;
    std::vector<StoreRelease> result;
    // Загружает и разбирает каталог в рабочем потоке.
    static int run(void *data) {
        auto *self = (StoreCatalogSync *)data;
        std::string json;
        long code = 0;
        std::string etag = readStoreCatalogEtag(self->cachePath);
        bool ok = httpGetJson(
            "https://raw.githubusercontent.com/VegettoSan/PSVitaAlive/main/catalog.json?psva_refresh=1797376975448-1",
            json, code, 0, &etag);
        auto rows = ok ? parsePsvitaAliveStoreCatalog(json) : std::vector<StoreRelease>{};
        bool saved = !rows.empty() && saveStoreCatalogCache(self->cachePath, rows);
        if (saved)
            writeStoreCatalogEtag(self->cachePath, etag);
        startupMark(saved ? "store.catalog.cache.updated"
                    : code == 304 ? "store.catalog.not_modified"
                          : (rows.empty() ? "store.catalog.request.failed"
                                          : "store.catalog.cache.save_failed"));
        SDL_LockMutex(self->mutex);
        if (!rows.empty()) {
            self->result = std::move(rows);
            self->ready = true;
        }
        self->done = true;
        SDL_UnlockMutex(self->mutex);
        SDL_Event ev{};
        ev.type = SDL_USEREVENT;
        SDL_PushEvent(&ev);
        return 0;
    }
    bool start(const std::string &path) {
        if (!mutex)
            mutex = SDL_CreateMutex();
        if (!mutex)
            return false;
        if (thread) {
            if (!isDone())
                return false;
            SDL_WaitThread(thread, nullptr);
            thread = nullptr;
        }
        SDL_LockMutex(mutex);
        cachePath = path;
        done = false;
        SDL_UnlockMutex(mutex);
        thread = SDL_CreateThread(run, "store-catalog", this);
        if (!thread) {
            SDL_LockMutex(mutex);
            done = true;
            SDL_UnlockMutex(mutex);
        }
        return thread != nullptr;
    }
    // Передает готовый каталог основному потоку под защитой мьютекса.
    bool take(std::vector<StoreRelease> &out) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        if (!ready) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        out = std::move(result);
        ready = false;
        SDL_UnlockMutex(mutex);
        return true;
    }
    bool isDone() {
        if (!mutex)
            return true;
        SDL_LockMutex(mutex);
        bool resultDone = done;
        SDL_UnlockMutex(mutex);
        return resultDone;
    }
    void close() {
        if (thread) {
            SDL_WaitThread(thread, nullptr);
            thread = nullptr;
        }
        if (mutex) {
            SDL_DestroyMutex(mutex);
            mutex = nullptr;
        }
    }
};

// Декодирует ответ сервера и уменьшает изображение для кеша.
static bool decodeStoreImageBody(const std::string &body, std::vector<Uint8> &rgba, int outW,
                                 int outH, int radius) {
    PerformanceScope perfScope("store.image.decode");
    if (body.empty() || body.size() > INT_MAX || outW <= 0 || outH <= 0)
        return false;
    int w = 0, h = 0, n = 0;
    if (!stbi_info_from_memory((const stbi_uc *)body.data(), (int)body.size(), &w, &h, &n) ||
        w <= 0 || h <= 0 || (int64_t)w * h > 4096 * 4096)
        return false;
    stbi_uc *pixels =
        stbi_load_from_memory((const stbi_uc *)body.data(), (int)body.size(), &w, &h, &n, 4);
    if (!pixels)
        return false;
    SDL_Surface *source =
        SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    SDL_Surface *scaled = SDL_CreateRGBSurfaceWithFormat(0, outW, outH, 32, SDL_PIXELFORMAT_RGBA32);
    bool ok = source && scaled;
    if (ok) {
        SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_NONE);
        float srcAspect = (float)w / h, dstAspect = (float)outW / outH;
        SDL_Rect crop{0, 0, w, h};
        if (srcAspect > dstAspect) {
            crop.w = (int)std::round(h * dstAspect);
            crop.x = (w - crop.w) / 2;
        } else {
            crop.h = (int)std::round(w / dstAspect);
            crop.y = (h - crop.h) / 2;
        }
        ok = SDL_BlitScaled(source, &crop, scaled, nullptr) == 0;
    }
    if (ok) {
        if (SDL_MUSTLOCK(scaled))
            SDL_LockSurface(scaled);
        rgba.resize((size_t)outW * outH * 4);
        for (int y = 0; y < outH; y++) {
            auto *src = (Uint8 *)scaled->pixels + y * scaled->pitch;
            auto *dst = rgba.data() + (size_t)y * outW * 4;
            for (int x = 0; x < outW; x++) {
                float dx = std::max(0.f, radius - std::min(x + .5f, outW - x - .5f));
                float dy = std::max(0.f, radius - std::min(y + .5f, outH - y - .5f));
                float coverage = 1.f;
                if (radius > 0 && dx > 0 && dy > 0) {
                    float d =
                        std::sqrt((dx / radius) * (dx / radius) + (dy / radius) * (dy / radius));
                    coverage = std::max(0.f, std::min(1.f, (1.f - d) * radius + .5f));
                }
                std::memcpy(dst + x * 4, src + x * 4, 4);
                dst[x * 4 + 3] = (Uint8)std::round(dst[x * 4 + 3] * coverage);
            }
        }
        if (SDL_MUSTLOCK(scaled))
            SDL_UnlockSurface(scaled);
    }
    if (source)
        SDL_FreeSurface(source);
    if (scaled)
        SDL_FreeSurface(scaled);
    stbi_image_free(pixels);
    return ok;
}
// Читает уменьшенную картинку из дискового кеша.
static bool loadStoreCardCache(const std::string &path, std::vector<Uint8> &rgba, int expectedW,
                               int expectedH) {
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    char header[8];
    f.read(header, 8);
    if (!f || std::memcmp(header, "HCD1", 4) != 0)
        return false;
    uint16_t w = (uint8_t)header[4] | ((uint16_t)(uint8_t)header[5] << 8),
             h = (uint8_t)header[6] | ((uint16_t)(uint8_t)header[7] << 8);
    if (w != expectedW || h != expectedH)
        return false;
    std::vector<Uint8> packed((size_t)w * h * 3);
    f.read((char *)packed.data(), (std::streamsize)packed.size());
    if (!f)
        return false;
    rgba.resize((size_t)w * h * 4);
    for (size_t i = 0, j = 0; i < (size_t)w * h; i++, j += 3) {
        uint16_t p = (uint8_t)packed[j] | ((uint16_t)(uint8_t)packed[j + 1] << 8);
        rgba[i * 4] = (Uint8)(((p >> 11) & 31) * 255 / 31);
        rgba[i * 4 + 1] = (Uint8)(((p >> 5) & 63) * 255 / 63);
        rgba[i * 4 + 2] = (Uint8)((p & 31) * 255 / 31);
        rgba[i * 4 + 3] = packed[j + 2];
    }
    return true;
}
// Сохраняет подготовленную картинку для повторного использования.
static bool saveStoreCardCache(const std::string &path, const std::vector<Uint8> &rgba, int w,
                               int h) {
    if (rgba.size() != (size_t)w * h * 4)
        return false;
    std::vector<Uint8> packed((size_t)w * h * 3);
    for (size_t i = 0, j = 0; i < rgba.size(); i += 4, j += 3) {
        uint16_t p = (uint16_t)(rgba[i] >> 3) << 11 | (uint16_t)(rgba[i + 1] >> 2) << 5 |
                     (uint16_t)(rgba[i + 2] >> 3);
        packed[j] = (Uint8)p;
        packed[j + 1] = (Uint8)(p >> 8);
        packed[j + 2] = rgba[i + 3];
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f)
        return false;
    char header[8] = {
        'H', 'C', 'D', '1', (char)(w & 255), (char)(w >> 8), (char)(h & 255), (char)(h >> 8)};
    f.write(header, 8);
    f.write((const char *)packed.data(), (std::streamsize)packed.size());
    f.flush();
    return (bool)f;
}
// Очередь загрузки изображений магазина с приоритетом видимых карточек.
struct StoreIconLoader {
    struct Job {
        std::string url, path, id;
        int w = storeCardW, h = storeCardH, r = storeCardRadius;
    };
    struct Ready {
        std::string path, id;
        int w = 0, h = 0;
        std::vector<Uint8> rgba;
    };
    SDL_mutex *mutex = nullptr;
    SDL_cond *cond = nullptr;
    std::array<SDL_Thread *, 3> threads{};
    bool stop = false;
    std::vector<Job> jobs;
    std::vector<Ready> ready;
    std::set<std::string> pending;
    // После неудачи не запрашиваем изображение повторно до указанного времени.
    static constexpr Uint32 retryDelayMs = 30000;
    std::unordered_map<std::string, Uint32> retryAt;
    // Загружает и декодирует изображения вне потока отрисовки.
    static int run(void *data) {
        auto *self = (StoreIconLoader *)data;
        for (;;) {
            SDL_LockMutex(self->mutex);
            while (!self->stop && self->jobs.empty())
                SDL_CondWait(self->cond, self->mutex);
            if (self->stop) {
                SDL_UnlockMutex(self->mutex);
                break;
            }
            Job job = std::move(self->jobs.front());
            self->jobs.erase(self->jobs.begin());
            SDL_UnlockMutex(self->mutex);
            std::vector<Uint8> rgba;
            bool ok = loadStoreCardCache(job.path, rgba, job.w, job.h);
            if (!ok) {
                std::string body;
                std::string legacy = job.path;
                size_t ext = legacy.rfind(".card");
                if (ext != std::string::npos && job.w == storeCardW && job.h == storeCardH) {
                    legacy.replace(ext, 5, ".img");
                    std::ifstream old(legacy, std::ios::binary);
                    if (old)
                        body.assign(std::istreambuf_iterator<char>(old),
                                    std::istreambuf_iterator<char>());
                }
                long code = 0;
                bool haveSource = !body.empty();
                if (!haveSource)
                    haveSource = httpGetJson(job.url, body, code, 8) && code == 200;
                if (haveSource && decodeStoreImageBody(body, rgba, job.w, job.h, job.r)) {
                    saveStoreCardCache(job.path, rgba, job.w, job.h);
                    if (!legacy.empty() && legacy != job.path)
                        std::remove(legacy.c_str());
                } else
                    rgba.clear();
            }
            const bool failed = rgba.empty();
            if (!failed) {
                SDL_LockMutex(self->mutex);
                if (!self->stop) {
                    if (self->ready.size() >= 18)
                        self->ready.erase(self->ready.begin());
                    self->ready.push_back({job.path, job.id, job.w, job.h, std::move(rgba)});
                }
                SDL_UnlockMutex(self->mutex);
                SDL_Event event{};
                event.type = SDL_USEREVENT;
                SDL_PushEvent(&event);
            }
            SDL_LockMutex(self->mutex);
            self->pending.erase(job.path);
            if (failed)
                self->retryAt[job.path] = SDL_GetTicks() + retryDelayMs;
            else
                self->retryAt.erase(job.path);
            SDL_UnlockMutex(self->mutex);
        }
        return 0;
    }
    bool start() {
        mutex = SDL_CreateMutex();
        cond = SDL_CreateCond();
        if (!mutex || !cond)
            return false;
        for (auto &thread : threads)
            thread = SDL_CreateThread(run, "store-cards", this);
        return std::any_of(threads.begin(), threads.end(),
                           [](SDL_Thread *thread) { return thread != nullptr; });
    }
    // Добавляет запрос изображения в очередь с указанием размера и пути кеша.
    void request(const std::string &url, const std::string &path, const std::string &id,
                 int w = storeCardW, int h = storeCardH, int radius = storeCardRadius) {
        if (std::none_of(threads.begin(), threads.end(),
                         [](SDL_Thread *thread) { return thread != nullptr; }) ||
            url.rfind("https://", 0) != 0)
            return;
        SDL_LockMutex(mutex);
        bool alreadyReady =
            std::any_of(ready.begin(), ready.end(), [&](const Ready &r) { return r.path == path; });
        auto retry = retryAt.find(path);
        bool waiting = retry != retryAt.end() && !SDL_TICKS_PASSED(SDL_GetTicks(), retry->second);
        if (!waiting && !pending.count(path) && !alreadyReady) {
            if (jobs.size() >= 512) {
                pending.erase(jobs.back().path);
                jobs.pop_back();
            }
            jobs.push_back({url, path, id, w, h, radius});
            pending.insert(path);
        }
        SDL_CondBroadcast(cond);
        SDL_UnlockMutex(mutex);
    }
    void clearQueued() {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        for (const auto &job : jobs)
            pending.erase(job.path);
        jobs.clear();
        ready.clear();
        SDL_UnlockMutex(mutex);
    }
    // Перемещает запросы видимых карточек ближе к началу очереди.
    void prioritize(const std::vector<std::string> &paths) {
        if (!mutex || paths.empty())
            return;
        SDL_LockMutex(mutex);
        std::vector<Job> ordered;
        ordered.reserve(std::min(paths.size(), jobs.size()));
        // Индексируем запрошенные пути один раз. Строки принадлежат paths
        // и остаются действительными до выхода из метода.
        std::unordered_map<std::string_view, size_t> requested;
        requested.reserve(paths.size());
        for (size_t i = 0; i < paths.size(); ++i)
            requested.emplace(paths[i], i);
        std::vector<size_t> indices(paths.size(), std::string::npos);
        for (size_t i = 0; i < jobs.size(); ++i) {
            auto it = requested.find(jobs[i].path);
            if (it != requested.end() && indices[it->second] == std::string::npos) {
                indices[it->second] = i;
            } else {
                pending.erase(jobs[i].path);
            }
        }
        for (size_t index : indices)
            if (index != std::string::npos)
                ordered.push_back(std::move(jobs[index]));
        jobs.swap(ordered);
        SDL_CondBroadcast(cond);
        SDL_UnlockMutex(mutex);
    }
    // Передает готовые пиксели интерфейсу для создания текстур.
    bool takeReady(std::vector<Ready> &out) {
        SDL_LockMutex(mutex);
        if (ready.empty()) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        out.swap(ready);
        SDL_UnlockMutex(mutex);
        return true;
    }
    void close() {
        if (mutex) {
            SDL_LockMutex(mutex);
            stop = true;
            SDL_CondBroadcast(cond);
            SDL_UnlockMutex(mutex);
        }
        for (auto &thread : threads)
            if (thread) {
                SDL_WaitThread(thread, nullptr);
                thread = nullptr;
            }
        if (cond) {
            SDL_DestroyCond(cond);
            cond = nullptr;
        }
        if (mutex) {
            SDL_DestroyMutex(mutex);
            mutex = nullptr;
        }
    }
};

// Загружает локальные описания и версии.
static std::unordered_map<std::string, MetaCacheEntry> loadMetaCache(const std::string &path) {
    std::unordered_map<std::string, MetaCacheEntry> out;
    if (path.empty())
        return out;
    std::ifstream f(path);
    if (!f) {
        f.clear();
        f.open(path + ".bak");
    }
    if (!f)
        return out;
    std::string header;
    if (!std::getline(f, header))
        return out;
    const bool hasVersion =
        header == "META_VER\t2" || header == "META_VER\t3" || header == "META_VER\t4";
    const bool hasUrl = header == "META_VER\t3" || header == "META_VER\t4";
    const bool hasNeoCheck = header == "META_VER\t4";
    if (!hasVersion && header != "META_VER\t1")
        return out;
    std::string line;
    while (std::getline(f, line)) {
        size_t p1 = line.find('\t');
        if (p1 == std::string::npos)
            continue;
        size_t p2 = line.find('\t', p1 + 1);
        if (p2 == std::string::npos)
            continue;
        size_t p3 = line.find('\t', p2 + 1);
        if (p3 == std::string::npos)
            continue;
        size_t p4 = line.find('\t', p3 + 1);
        if (p4 == std::string::npos)
            continue;
        size_t p5 = line.find('\t', p4 + 1);
        if (p5 == std::string::npos)
            continue;
        size_t p6 = line.find('\t', p5 + 1);
        std::string id = line.substr(0, p1);
        if (!validId(id))
            continue;
        MetaCacheEntry e;
        e.id = id;
        e.source = line.substr(p1 + 1, p2 - p1 - 1);
        e.fetchedAt = std::strtoll(line.substr(p2 + 1, p3 - p2 - 1).c_str(), nullptr, 10);
        e.notFound = line.substr(p3 + 1, p4 - p3 - 1) == "1";
        e.title = line.substr(p4 + 1, p5 - p4 - 1);
        e.description = hasVersion && p6 != std::string::npos ? line.substr(p5 + 1, p6 - p5 - 1)
                                                              : line.substr(p5 + 1);
        if (hasVersion && p6 != std::string::npos) {
            size_t p7 = line.find('\t', p6 + 1);
            e.version =
                line.substr(p6 + 1, p7 == std::string::npos ? std::string::npos : p7 - p6 - 1);
            if (hasUrl && p7 != std::string::npos) {
                size_t p8 = line.find('\t', p7 + 1);
                e.downloadUrl =
                    line.substr(p7 + 1, p8 == std::string::npos ? std::string::npos : p8 - p7 - 1);
                if (hasNeoCheck && p8 != std::string::npos)
                    e.neoCheckedAt = std::strtoll(line.substr(p8 + 1).c_str(), nullptr, 10);
            }
        }
        out[id] = std::move(e);
    }
    return out;
}

// Записывает обновленный кеш метаданных.
static bool saveMetaCache(const std::string &path,
                          const std::unordered_map<std::string, MetaCacheEntry> &cache) {
    if (path.empty())
        return false;
    std::string temp = path + ".tmp";
    {
        std::ofstream f(temp, std::ios::trunc);
        if (!f)
            return false;
        f << "META_VER\t4\n";
        for (const auto &kv : cache) {
            const auto &e = kv.second;
            f << e.id << '\t' << sanitizeField(e.source) << '\t' << e.fetchedAt << '\t'
              << (e.notFound ? '1' : '0') << '\t' << sanitizeField(e.title) << '\t'
              << sanitizeField(e.description) << '\t' << sanitizeField(e.version) << '\t'
              << sanitizeField(e.downloadUrl) << '\t' << e.neoCheckedAt << '\n';
        }
        f.flush();
        if (!f) {
            f.close();
            std::remove(temp.c_str());
            return false;
        }
    }
    return replaceWithBackup(path, temp);
}

// Накладывает локальные метаданные на записи библиотеки.
static void applyMetaCache(std::vector<App> &apps,
                           const std::unordered_map<std::string, MetaCacheEntry> &cache,
                           bool sortAfter = true) {
    if (cache.empty())
        return;
    bool anyChanged = false;
    for (App &app : apps) {
        auto it = cache.find(metadataId(app));
        if (it == cache.end() || it->second.notFound)
            continue;
        const auto &m = it->second;
        if (!app.localTitle && !m.title.empty()) {
            std::string cleaned = cleanTitle(m.title);
            if (!cleaned.empty() && app.title != cleaned) {
                app.title = cleaned;
                anyChanged = true;
            }
        }
        if ((!app.localDescription || app.isVpk) && !m.description.empty() &&
            app.description != m.description) {
            app.description = m.description;
            if (app.isVpk)
                app.localDescription = true;
            app.wrappedDescReady = false;
            anyChanged = true;
        }
        if (!m.version.empty())
            app.latestVersion = m.version;
        if (!m.downloadUrl.empty())
            app.latestVpkUrl = m.downloadUrl;
    }
    if (anyChanged && sortAfter) {
        std::sort(apps.begin(), apps.end(),
                  [](const App &a, const App &b) { return a.title < b.title; });
    }
}

// Проверяет срок действия записи перед повторным сетевым запросом.
static bool isMetaEntryFresh(const MetaCacheEntry &e, int64_t nowSec) {
    if (e.fetchedAt <= 0 || nowSec <= 0)
        return false;
    int64_t age = nowSec - e.fetchedAt;
    if (age < 0)
        return false;
    return age < (e.notFound ? metaTtlNotfoundSec : metaTtlFoundSec);
}

// Фоновое получение метаданных и версий без блокировки цикла интерфейса.
struct MetadataSync {
    SDL_mutex *mutex = nullptr;
    SDL_cond *cond = nullptr;
    SDL_Thread *thread = nullptr;
    bool stop = false;
    bool hasJob = false;
    bool working = false;
    bool ready = false;
    bool checkVersions = false;
    std::string cachePath;
    std::vector<std::string> targetIds;
    std::set<std::string> packageIds;
    std::set<std::string> versionCheckIds;
    std::set<std::string> installedIds;
    std::string linkTargetId;
    std::unordered_map<std::string, MetaCacheEntry> resultCache;

    // Обновляет метаданные в фоне и публикует результат после обработки задания.
    static int run(void *data) {
        auto *self = (MetadataSync *)data;
        bool firstJob = true;
        for (;;) {
            SDL_LockMutex(self->mutex);
            while (!self->stop && !self->hasJob)
                SDL_CondWait(self->cond, self->mutex);
            if (self->stop) {
                SDL_UnlockMutex(self->mutex);
                break;
            }
            self->working = true;
            self->hasJob = false;
            std::string path = self->cachePath;
            std::vector<std::string> ids = std::move(self->targetIds);
            std::set<std::string> packages = std::move(self->packageIds);
            std::set<std::string> versionIds = std::move(self->versionCheckIds);
            std::set<std::string> installedIds = std::move(self->installedIds);
            std::string requestedLinkId = std::move(self->linkTargetId);
            const bool checkVersions = self->checkVersions;
            self->checkVersions = false;
            SDL_UnlockMutex(self->mutex);
            {
                char detail[64];
                std::snprintf(detail, sizeof(detail), "ids=%u", (unsigned)ids.size());
                startupMark(firstJob ? "metadata.sync.first.begin" : "metadata.sync.begin", detail);
            }
            firstJob = false;

            auto cache = loadMetaCache(path);
            int64_t nowSec = (int64_t)time(nullptr);
            bool dirty = false;

            std::vector<std::string> needLookup;
            for (const auto &id : ids) {
                if (!validId(id) || id == storeId)
                    continue;
                auto it = cache.find(id);
                const bool missingNeoDescription = it != cache.end() &&
                                                   it->second.source == "neovitadb" &&
                                                   it->second.description.empty();
                const bool needNeoEnrichment =
                    installedIds.count(id) && it != cache.end() && it->second.neoCheckedAt <= 0;
                const bool missingPackageDescription =
                    packages.count(id) && it != cache.end() &&
                    (it->second.notFound || it->second.description.empty()) &&
                    nowSec - it->second.fetchedAt >= 300;
                if (it == cache.end() || missingNeoDescription || needNeoEnrichment ||
                    missingPackageDescription || !isMetaEntryFresh(it->second, nowSec)) {
                    needLookup.push_back(id);
                }
            }

            if (!needLookup.empty() || checkVersions) {
#ifdef __vita__
                // Если сетевой сервис недоступен, сохраняем
                // существующий кеш метаданных и продолжаем запуск.
                int inetState = SCE_NETCTL_STATE_DISCONNECTED;
                if (sceNetCtlInetGetState(&inetState) < 0 ||
                    inetState != SCE_NETCTL_STATE_CONNECTED) {
                    SDL_LockMutex(self->mutex);
                    self->working = false;
                    self->resultCache = std::move(cache);
                    self->ready = true;
                    SDL_UnlockMutex(self->mutex);
                    startupMark("metadata.sync.offline");
                    SDL_Event ev{};
                    ev.type = SDL_USEREVENT;
                    SDL_PushEvent(&ev);
                    continue;
                }
#endif
                std::unordered_map<std::string, SerialStationMeta> neoMap;
                std::string vitaJson, pspJson;
                long vitaCode = 0, pspCode = 0;
                startupMark("metadata.vita.request.begin");
                bool vitaOk = httpGetJson("https://robin994.github.io/NeoVitaDB-Catalog/vita.json",
                                          vitaJson, vitaCode) &&
                              vitaCode == 200;
                startupMark(vitaOk ? "metadata.vita.request.done" : "metadata.vita.request.failed");
                startupMark("metadata.psp.request.begin");
                bool pspOk = httpGetJson("https://robin994.github.io/NeoVitaDB-Catalog/psp.json",
                                         pspJson, pspCode) &&
                             pspCode == 200;
                startupMark(pspOk ? "metadata.psp.request.done" : "metadata.psp.request.failed");
                if (vitaOk) {
                    parseNeoVitaDbFeed(vitaJson, neoMap);
                }
                if (pspOk) {
                    parseNeoVitaDbFeed(pspJson, neoMap);
                }
                {
                    size_t urls = 0;
                    for (const auto &row : neoMap)
                        if (!row.second.downloadUrl.empty())
                            urls++;
                    char detail[112];
                    std::snprintf(
                        detail, sizeof(detail), "vita=%ld/%u psp=%ld/%u ids=%u urls=%u lookup=%u",
                        vitaCode, (unsigned)vitaJson.size(), pspCode, (unsigned)pspJson.size(),
                        (unsigned)neoMap.size(), (unsigned)urls, (unsigned)needLookup.size());
                    startupMark("metadata.feed.result", detail);
                }
                if (!requestedLinkId.empty()) {
                    auto it = neoMap.find(requestedLinkId);
                    char detail[192];
                    if (it == neoMap.end())
                        std::snprintf(detail, sizeof(detail), "id=%s feed_match=0 version_check=%d",
                                      requestedLinkId.c_str(),
                                      versionIds.count(requestedLinkId) ? 1 : 0);
                    else
                        std::snprintf(detail, sizeof(detail),
                                      "id=%s feed_match=1 version=%s url_len=%u",
                                      requestedLinkId.c_str(), it->second.version.c_str(),
                                      (unsigned)it->second.downloadUrl.size());
                    startupMark("metadata.link.feed", detail);
                }

                if (checkVersions) {
                    for (const auto &id : versionIds) {
                        auto nit = neoMap.find(id);
                        if (nit == neoMap.end() || !nit->second.found)
                            continue;
                        auto it = cache.find(id);
                        if (it == cache.end()) {
                            cache[id] = MetaCacheEntry{id,
                                                       "neovitadb",
                                                       nowSec,
                                                       false,
                                                       nit->second.title,
                                                       nit->second.description,
                                                       nit->second.version,
                                                       nit->second.downloadUrl};
                            dirty = true;
                            continue;
                        }
                        if (!nit->second.version.empty() &&
                            it->second.version != nit->second.version) {
                            it->second.version = nit->second.version;
                            dirty = true;
                        }
                        if (it->second.downloadUrl != nit->second.downloadUrl) {
                            it->second.downloadUrl = nit->second.downloadUrl;
                            dirty = true;
                        }
                        if (it->second.notFound) {
                            it->second.notFound = false;
                            dirty = true;
                        }
                        if (it->second.source == "neovitadb") {
                            if (!nit->second.title.empty() &&
                                it->second.title != nit->second.title) {
                                it->second.title = nit->second.title;
                                dirty = true;
                            }
                            if (!nit->second.description.empty() &&
                                it->second.description != nit->second.description) {
                                it->second.description = nit->second.description;
                                dirty = true;
                            }
                            if (it->second.notFound) {
                                it->second.notFound = false;
                                dirty = true;
                            }
                        }
                    }
                }

                for (const auto &id : needLookup) {
                    if (self->stop)
                        break;
                    auto nit = neoMap.find(id);
                    if (nit != neoMap.end() && nit->second.found) {
                        cache[id] = MetaCacheEntry{id,
                                                   "neovitadb",
                                                   nowSec,
                                                   false,
                                                   nit->second.title,
                                                   nit->second.description,
                                                   nit->second.version,
                                                   nit->second.downloadUrl};
                        dirty = true;
                        continue;
                    }

                    std::string body;
                    long httpCode = 0;
                    startupMark("metadata.serialstation.request.begin", id.c_str());
                    bool serialOk = httpGetJson("https://api.serialstation.com/v1/title-ids/" + id,
                                                body, httpCode);
                    startupMark(serialOk ? "metadata.serialstation.request.done"
                                         : "metadata.serialstation.request.failed",
                                id.c_str());
                    if (serialOk && httpCode == 200) {
                        SerialStationMeta sm = parseTitleIdJson(body);
                        if (sm.found) {
                            cache[id] = MetaCacheEntry{id,    "serialstation", nowSec,
                                                       false, sm.title,        sm.description};
                        } else {
                            cache[id] = MetaCacheEntry{id, "serialstation", nowSec, true, "", ""};
                        }
                        dirty = true;
                    } else if (httpCode == 404) {
                        cache[id] = MetaCacheEntry{id, "serialstation", nowSec, true, "", ""};
                        dirty = true;
                    }
                }

                for (const auto &id : installedIds) {
                    auto it = cache.find(id);
                    if (it != cache.end() && it->second.neoCheckedAt <= 0) {
                        it->second.neoCheckedAt = nowSec;
                        dirty = true;
                    }
                }

                if (!requestedLinkId.empty()) {
                    auto it = cache.find(requestedLinkId);
                    char detail[192];
                    if (it == cache.end())
                        std::snprintf(detail, sizeof(detail), "id=%s cache_entry=0",
                                      requestedLinkId.c_str());
                    else
                        std::snprintf(detail, sizeof(detail),
                                      "id=%s source=%s version=%s url_len=%u not_found=%d",
                                      requestedLinkId.c_str(), it->second.source.c_str(),
                                      it->second.version.c_str(),
                                      (unsigned)it->second.downloadUrl.size(),
                                      it->second.notFound ? 1 : 0);
                    startupMark("metadata.link.cache", detail);
                }

                if (dirty && !path.empty()) {
                    bool saved = saveMetaCache(path, cache);
                    startupMark(saved ? "metadata.cache.saved" : "metadata.cache.save_failed");
                }
            }

            SDL_LockMutex(self->mutex);
            self->working = false;
            if (!self->stop) {
                self->resultCache = std::move(cache);
                self->ready = true;
            }
            SDL_UnlockMutex(self->mutex);
            startupMark("metadata.sync.done");

            SDL_Event ev{};
            ev.type = SDL_USEREVENT;
            SDL_PushEvent(&ev);
        }
        return 0;
    }

    bool start() {
        mutex = SDL_CreateMutex();
        cond = SDL_CreateCond();
        if (!mutex || !cond)
            return false;
        thread = SDL_CreateThread(run, "meta-sync", this);
        return thread != nullptr;
    }

    // Передает рабочему потоку снимок списка приложений для проверки метаданных.
    void request(const std::string &path, const std::vector<App> &apps,
                 const std::string &requestedLinkId = {}) {
        if (!thread)
            return;
        std::vector<std::string> ids;
        std::set<std::string> packages;
        std::set<std::string> versions;
        std::set<std::string> installed;
        ids.reserve(apps.size());
        for (const auto &a : apps) {
            const std::string &id = metadataId(a);
            if (!a.demo && a.id != storeId && validId(id)) {
                ids.push_back(id);
                if (a.isVpk)
                    packages.insert(id);
                else {
                    installed.insert(id);
                    if (!a.version.empty() && !isPlaceholderVersion(a.version))
                        versions.insert(id);
                }
            }
        }
        SDL_LockMutex(mutex);
        cachePath = path;
        targetIds = std::move(ids);
        packageIds = std::move(packages);
        versionCheckIds = std::move(versions);
        installedIds = std::move(installed);
        linkTargetId = requestedLinkId;
        checkVersions = !versionCheckIds.empty();
        hasJob = !targetIds.empty();
        ready = false;
        if (hasJob)
            SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
    }

    bool isBusy() {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool b = working || hasJob;
        SDL_UnlockMutex(mutex);
        return b;
    }

    // Забирает обновленный кеш под мьютексом, не блокируя сетевые запросы.
    bool take(std::unordered_map<std::string, MetaCacheEntry> &out) {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        if (!ready) {
            SDL_UnlockMutex(mutex);
            return false;
        }
        out = std::move(resultCache);
        ready = false;
        SDL_UnlockMutex(mutex);
        return true;
    }

    void close() {
        if (thread) {
            SDL_LockMutex(mutex);
            stop = true;
            SDL_CondSignal(cond);
            SDL_UnlockMutex(mutex);
            SDL_WaitThread(thread, nullptr);
        }
        if (cond)
            SDL_DestroyCond(cond);
        if (mutex)
            SDL_DestroyMutex(mutex);
    }
};

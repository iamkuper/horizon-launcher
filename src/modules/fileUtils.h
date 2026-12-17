#pragma once

// Работа с файлами и путями кеша.

// Вычисляет стабильный хеш для имен кеша и запасных цветов карточек.
static uint32_t hashstr(const std::string &s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s)
        h = (h ^ c) * 16777619u;
    return h;
}
static std::string storeImageCachePath(const std::string &directory, const StoreRelease &release,
                                       const std::string &url) {
    char suffix[16];
    std::snprintf(suffix, sizeof(suffix), "%08X", hashstr(url));
    return directory + release.id + "-" + suffix + ".card";
}
static std::string storeIconCachePath(const std::string &directory, const StoreRelease &release) {
    std::string path = storeImageCachePath(directory, release, release.icon);
    size_t ext = path.rfind(".card");
    if (ext != std::string::npos)
        path.replace(ext, 5, ".icon");
    return path;
}
// Иконка релиза в размер карточки библиотеки.
static std::string storeCoverCachePath(const std::string &directory, const StoreRelease &release) {
    return storeIconCachePath(directory, release) + ".cover";
}
static std::string storeCardImageUrl(const StoreRelease &release) {
    return release.screenshots.empty() ? release.icon : release.screenshots.front();
}
static bool validId(const std::string &s) {
    if (s.size() != 9)
        return false;
    for (char c : s)
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            return false;
    return true;
}
static uint16_t u16(const std::vector<uint8_t> &v, size_t p) {
    return uint16_t(v[p]) | (uint16_t(v[p + 1]) << 8);
}
static uint32_t u32(const std::vector<uint8_t> &v, size_t p) {
    return uint32_t(v[p]) | (uint32_t(v[p + 1]) << 8) | (uint32_t(v[p + 2]) << 16) |
           (uint32_t(v[p + 3]) << 24);
}

// Файл с 64-битными позициями. На Vita std::ifstream и fseek считают их в 32 битах
// и ломаются на файлах больше 2 ГБ, а игровые данные бывают и по 8 ГБ.
struct BigFile {
    enum Mode { reading, writing, appending };
#ifdef __vita__
    SceUID fd = -1;
    bool open(const std::string &path, Mode mode) {
        close();
        fd = sceIoOpen(path.c_str(),
                       mode == reading ? SCE_O_RDONLY
                                       : SCE_O_WRONLY | SCE_O_CREAT |
                                             (mode == writing ? SCE_O_TRUNC : SCE_O_APPEND),
                       0777);
        return fd >= 0;
    }
    bool isOpen() const { return fd >= 0; }
    uint64_t size() {
        const SceOff end = sceIoLseek(fd, 0, SCE_SEEK_END);
        return end > 0 ? (uint64_t)end : 0;
    }
    bool seek(uint64_t position) {
        return sceIoLseek(fd, (SceOff)position, SCE_SEEK_SET) == (SceOff)position;
    }
    bool read(void *data, size_t count) {
        for (size_t done = 0; done < count;) {
            const int part = sceIoRead(fd, (char *)data + done, count - done);
            if (part <= 0)
                return false;
            done += (size_t)part;
        }
        return true;
    }
    bool write(const void *data, size_t count) {
        for (size_t done = 0; done < count;) {
            const int part = sceIoWrite(fd, (const char *)data + done, count - done);
            if (part <= 0)
                return false;
            done += (size_t)part;
        }
        return true;
    }
    bool close() {
        const bool ok = fd < 0 || sceIoClose(fd) >= 0;
        fd = -1;
        return ok;
    }
#else
    FILE *file = nullptr;
    bool open(const std::string &path, Mode mode) {
        close();
        file = std::fopen(path.c_str(), mode == reading ? "rb" : mode == writing ? "wb" : "ab");
        return file != nullptr;
    }
    bool isOpen() const { return file != nullptr; }
    uint64_t size() {
        fseeko(file, 0, SEEK_END);
        const off_t end = ftello(file);
        return end > 0 ? (uint64_t)end : 0;
    }
    bool seek(uint64_t position) { return fseeko(file, (off_t)position, SEEK_SET) == 0; }
    bool read(void *data, size_t count) { return std::fread(data, 1, count, file) == count; }
    bool write(const void *data, size_t count) { return std::fwrite(data, 1, count, file) == count; }
    bool close() {
        const bool ok = !file || std::fclose(file) == 0;
        file = nullptr;
        return ok;
    }
#endif
    BigFile() = default;
    BigFile(const BigFile &) = delete;
    BigFile &operator=(const BigFile &) = delete;
    ~BigFile() { close(); }
};

static uint64_t u64(const std::vector<uint8_t> &v, size_t p) {
    return (uint64_t)u32(v, p) | (uint64_t)u32(v, p + 4) << 32;
}
// Читает оглавление архива, в том числе ZIP64.
static bool zipDirectory(BigFile &file, uint64_t length, std::vector<uint8_t> &directory) {
    if (length < 22)
        return false;
    const size_t tailSize = (size_t)std::min<uint64_t>(length, 65557 + 20);
    const uint64_t tailStart = length - tailSize;
    std::vector<uint8_t> tail(tailSize);
    if (!file.seek(tailStart) || !file.read(tail.data(), tailSize))
        return false;
    size_t end = tailSize;
    for (size_t p = tailSize - 22;; --p) {
        if (u32(tail, p) == 0x06054b50u && p + 22u + u16(tail, p + 20) == tailSize) {
            end = p;
            break;
        }
        if (!p)
            break;
    }
    if (end == tailSize)
        return false;
    uint64_t size = u32(tail, end + 12), offset = u32(tail, end + 16);
    if (end >= 20 && u32(tail, end - 20) == 0x07064b50u) {
        const uint64_t record = u64(tail, end - 12);
        std::vector<uint8_t> data(56);
        if (record > length || length - record < data.size() || !file.seek(record) ||
            !file.read(data.data(), data.size()) || u32(data, 0) != 0x06064b50u)
            return false;
        size = u64(data, 40);
        offset = u64(data, 48);
    }
    if (size > 32 * 1024 * 1024u || offset > length || size > length - offset)
        return false;
    directory.resize((size_t)size);
    return file.seek(offset) && file.read(directory.data(), directory.size());
}
struct ZipEntry {
    std::string name;
    uint16_t flags = 0, method = 0;
    uint32_t crc = 0, attributes = 0;
    uint64_t packed = 0, raw = 0, local = 0;
    // Разбирает запись оглавления и переходит к следующей.
    bool parse(const std::vector<uint8_t> &cd, size_t &p) {
        if (p + 46 > cd.size() || u32(cd, p) != 0x02014b50u)
            return false;
        flags = u16(cd, p + 8);
        method = u16(cd, p + 10);
        crc = u32(cd, p + 16);
        packed = u32(cd, p + 20);
        raw = u32(cd, p + 24);
        attributes = u32(cd, p + 38);
        local = u32(cd, p + 42);
        const size_t nameAt = p + 46, extraAt = nameAt + u16(cd, p + 28),
                     extraEnd = extraAt + u16(cd, p + 30), next = extraEnd + u16(cd, p + 32);
        if (next > cd.size() || extraAt == nameAt)
            return false;
        name.assign((const char *)cd.data() + nameAt, extraAt - nameAt);
        // Большие значения лежат в дополнительном поле в постоянном порядке.
        if (packed == 0xffffffffu || raw == 0xffffffffu || local == 0xffffffffu)
            for (size_t e = extraAt; e + 4 <= extraEnd;) {
                size_t at = e + 4, fieldEnd = at + u16(cd, e + 2);
                if (fieldEnd > extraEnd)
                    return false;
                if (u16(cd, e) == 1)
                    for (uint64_t *value : {&raw, &packed, &local})
                        if (*value == 0xffffffffu) {
                            if (at + 8 > fieldEnd)
                                return false;
                            *value = u64(cd, at);
                            at += 8;
                        }
                e = fieldEnd;
            }
        p = next;
        return true;
    }
    // Находит начало данных файла и становится на него.
    bool seekData(BigFile &file, uint64_t length) const {
        std::vector<uint8_t> header(30);
        if (local > length || length - local < 30 || !file.seek(local) || !file.read(header.data(), 30) ||
            u32(header, 0) != 0x04034b50u)
            return false;
        const uint64_t start = local + 30 + u16(header, 26) + u16(header, 28);
        return start <= length && packed <= length - start && file.seek(start);
    }
};

// Разбирает бинарный SFO с проверкой границ таблиц и значений.
static std::map<std::string, std::string> parseSfo(const std::vector<uint8_t> &v) {
    if (v.size() < 20 || u32(v, 0) != 0x46535000u)
        return {};
    uint32_t keys = u32(v, 8), data = u32(v, 12), n = u32(v, 16);
    if (n > 1024 || 20ull + n * 16ull > v.size() || keys >= v.size() || data >= v.size())
        return {};
    std::map<std::string, std::string> out;
    for (uint32_t i = 0; i < n; i++) {
        size_t p = 20 + i * 16, k = keys + u16(v, p), d = data + u32(v, p + 12);
        uint16_t fmt = u16(v, p + 2);
        uint32_t len = u32(v, p + 4);
        if (fmt != 0x0204 || k >= v.size() || d >= v.size() || len > v.size() - d)
            continue;
        size_t e = k;
        while (e < v.size() && v[e])
            e++;
        if (e == v.size())
            continue;
        size_t t = 0;
        while (t < len && v[d + t])
            t++;
        out[std::string((char *)&v[k], e - k)] = std::string((char *)&v[d], t);
    }
    return out;
}
// Читает поля SFO из файла приложения или распакованного пакета.
static std::map<std::string, std::string> sfo(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return {};
    // SFO — обычный файл. Читаем его одним буфером без роста вектора по байтам.
    f.seekg(0, std::ios::end);
    std::streamoff size = f.tellg();
    if (size <= 0)
        return {};
    f.seekg(0, std::ios::beg);
    std::vector<uint8_t> v(static_cast<size_t>(size));
    if (!f.read(reinterpret_cast<char *>(v.data()), size))
        return {};
    return parseSfo(v);
}
// Извлекает отдельный файл из ZIP/VPK без распаковки всего пакета.
static bool zipReadEntry(const std::string &path, const std::string &wanted,
                         std::vector<uint8_t> &output) {
    PerformanceScope perfScope("archive.read_entry");
    BigFile file;
    if (!file.open(path, BigFile::reading))
        return false;
    const uint64_t length = file.size();
    std::vector<uint8_t> cd;
    if (!zipDirectory(file, length, cd))
        return false;
    ZipEntry entry;
    for (size_t p = 0; p < cd.size() && entry.parse(cd, p);) {
        // Только точное имя: одноименный файл из подкаталога не должен подменять искомый.
        if (entry.name != wanted)
            continue;
        if (entry.packed > 256 * 1024 * 1024u || entry.raw > 256 * 1024 * 1024u ||
            !entry.seekData(file, length))
            return false;
        std::vector<uint8_t> packed((size_t)entry.packed);
        if (!file.read(packed.data(), packed.size()))
            return false;
        if (entry.method == 0)
            output = std::move(packed);
        else if (entry.method == 8) {
            int decoded = 0;
            char *bytes = stbi_zlib_decode_noheader_malloc((const char *)packed.data(),
                                                           (int)packed.size(), &decoded);
            if (!bytes)
                return false;
            output.assign((uint8_t *)bytes, (uint8_t *)bytes + std::max(0, decoded));
            stbi_image_free((stbi_uc *)bytes);
        } else
            return false;
        return output.size() == entry.raw &&
               crc32(0L, output.data(), (uInt)output.size()) == entry.crc;
    }
    return false;
}

// Проверяет, что архив содержит именно это приложение.
static bool packageHasTitle(const std::string &vpk, const std::string &titleId) {
    std::vector<uint8_t> data;
    return zipReadEntry(vpk, "sce_sys/param.sfo", data) && parseSfo(data)["TITLE_ID"] == titleId;
}

static bool makeDirectories(const std::string &path) {
    std::string current;
    for (size_t i = 0; i < path.size(); ++i) {
        current.push_back(path[i]);
        if (path[i] == '/' || i + 1 == path.size()) {
            if (current.size() <= 1)
                continue;
#ifdef __vita__
            sceIoMkdir(current.c_str(), 0777);
#else
            mkdir(current.c_str(), 0777);
#endif
        }
    }
    return true;
}

// Проверяет относительный путь перед извлечением, чтобы архив не записывал файлы вне целевого каталога.
static bool safeZipPath(const std::string &name) {
    if (name.empty() || name[0] == '/' || name[0] == '\\' || name.find(':') != std::string::npos)
        return false;
    size_t p = 0;
    while (p < name.size()) {
        size_t q = name.find_first_of("/\\", p);
        if (q == std::string::npos)
            q = name.size();
        if (name.compare(p, q - p, "..") == 0)
            return false;
        p = q + 1;
    }
    return true;
}

// Распаковывает архив потоком с проверкой CRC, чтобы не держать большие файлы в памяти Vita.
// writeFailed отличает нехватку места от поврежденного архива.
static bool extractArchive(const std::string &archive, const std::string &destination,
                           bool *writeFailed = nullptr) {
    auto failWrite = [&] {
        if (writeFailed)
            *writeFailed = true;
        return false;
    };
    BigFile f;
    if (!f.open(archive, BigFile::reading))
        return false;
    const uint64_t length = f.size();
    std::vector<uint8_t> cd;
    if (!zipDirectory(f, length, cd))
        return false;
    std::vector<uint8_t> inBuf(128 * 1024), outBuf(128 * 1024);
    ZipEntry entry;
    for (size_t p = 0; p < cd.size();) {
        if (!entry.parse(cd, p) || (entry.flags & 1) ||
            ((entry.attributes >> 16) & 0170000) == 0120000)
            return false;
        std::string name = entry.name;
        const uint16_t method = entry.method;
        const uint64_t packed = entry.packed, raw = entry.raw;
        if (name.find('\0') != std::string::npos || !safeZipPath(name))
            return false;
        std::replace(name.begin(), name.end(), '\\', '/');
        std::string outPath = destination + "/" + name;
        if (name.back() == '/') {
            makeDirectories(outPath);
            continue;
        }
        if (method != 0 && method != 8)
            return false;
        size_t slash = outPath.find_last_of('/');
        if (slash != std::string::npos)
            makeDirectories(outPath.substr(0, slash));
        std::string tmp = outPath + ".horizon-part";
        if (!entry.seekData(f, length))
            return false;
        BigFile out;
        if (!out.open(tmp, BigFile::writing))
            return failWrite();
        bool writeOk = true;
        uint64_t remaining = packed, written = 0;
        uLong crc = crc32(0L, Z_NULL, 0);
        z_stream z{};
        bool initialized = method == 8 && inflateInit2(&z, -MAX_WBITS) == Z_OK;
        bool ok = method == 0 || initialized;
        int status = Z_OK;
        while (ok && remaining) {
            size_t count = (size_t)std::min<uint64_t>(remaining, inBuf.size());
            if (!f.read(inBuf.data(), count)) {
                ok = false;
                break;
            }
            remaining -= count;
            if (method == 0) {
                writeOk = out.write(inBuf.data(), count);
                crc = crc32(crc, inBuf.data(), (uInt)count);
                written += count;
                ok = writeOk;
                continue;
            }
            z.next_in = inBuf.data();
            z.avail_in = (uInt)count;
            while (ok) {
                z.next_out = outBuf.data();
                z.avail_out = (uInt)outBuf.size();
                status = inflate(&z, Z_NO_FLUSH);
                size_t n = outBuf.size() - z.avail_out;
                // Входной блок исчерпан и ожидающих данных нет: читаем следующий.
                if (status == Z_BUF_ERROR && !n) {
                    status = Z_OK;
                    break;
                }
                if (status != Z_OK && status != Z_STREAM_END) {
                    ok = false;
                    break;
                }
                if (n) {
                    writeOk = out.write(outBuf.data(), n);
                    crc = crc32(crc, outBuf.data(), (uInt)n);
                    written += n;
                    if (!writeOk || written > raw) {
                        ok = false;
                        break;
                    }
                }
                if (status == Z_STREAM_END) {
                    if (z.avail_in || remaining)
                        ok = false;
                    break;
                }
                // Полный выходной буфер означает, что inflate мог удержать часть данных.
                if (!z.avail_in && z.avail_out)
                    break;
            }
            if (status == Z_STREAM_END)
                break;
        }
        if (initialized)
            inflateEnd(&z);
        if (method == 8 && status != Z_STREAM_END)
            ok = false;
        if (!out.close() || !writeOk) {
            std::remove(tmp.c_str());
            return failWrite();
        }
        ok = ok && written == raw && (uint32_t)crc == entry.crc;
        if (!ok) {
            std::remove(tmp.c_str());
            return false;
        }
        if (!replaceWithBackup(outPath, tmp)) {
            std::remove(tmp.c_str());
            return failWrite();
        }
    }
    return true;
}

// Распаковывает содержимое VPK в заданный каталог.
static bool zipExtractAll(const std::string &archive, const std::string &destination) {
    PerformanceScope perfScope("archive.extract");
    makeDirectories(destination);
    return extractArchive(archive, destination);
}

// Распаковывает игровые данные в разрешенный каталог назначения.
static bool extractGameFiles(const std::string &archive, const std::string &destination,
                             bool *writeFailed = nullptr) {
    return extractArchive(archive, destination, writeFailed);
}

// Убирает служебные приставки и лишние обозначения из отображаемого названия.
static std::string cleanTitle(std::string title) {
    const std::set<std::string> tags = {"en",        "eng",
                                        "english",   "ja",
                                        "jp",        "jpn",
                                        "japanese",  "fr",
                                        "fra",       "french",
                                        "de",        "ger",
                                        "german",    "es",
                                        "spa",       "spanish",
                                        "it",        "ita",
                                        "italian",   "pt",
                                        "por",       "portuguese",
                                        "ru",        "rus",
                                        "russian",   "ko",
                                        "kor",       "korean",
                                        "zh",        "chi",
                                        "chinese",   "nl",
                                        "dutch",     "pl",
                                        "polish",    "sv",
                                        "swedish",   "da",
                                        "danish",    "no",
                                        "norwegian", "fi",
                                        "finnish",   "usa",
                                        "us",        "eur",
                                        "europe",    "eu",
                                        "japan",     "world",
                                        "asia",      "australia",
                                        "vita",      "psvita",
                                        "ps",        "psv",
                                        "multi",     "multilanguage",
                                        "languages", "language"};
    for (size_t pos = 0; pos < title.size();) {
        char open = title[pos];
        if (open != '(' && open != '[') {
            ++pos;
            continue;
        }
        char close = open == '(' ? ')' : ']';
        size_t end = title.find(close, pos + 1);
        if (end == std::string::npos) {
            ++pos;
            continue;
        }
        std::string word;
        bool ok = true, hasTag = false;
        auto finish = [&]() {
            if (word.empty())
                return;
            if (!tags.count(word))
                ok = false;
            else
                hasTag = true;
            word.clear();
        };
        for (size_t j = pos + 1; j < end; j++) {
            unsigned char c = title[j];
            if (c >= 'A' && c <= 'Z')
                c += 32;
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
                word.push_back((char)c);
            else if (c == ' ' || c == ',' || c == '/' || c == '+' || c == '-' || c == ':' ||
                     c == '&')
                finish();
            else {
                ok = false;
                break;
            }
        }
        finish();
        if (ok && hasTag) {
            size_t begin = pos;
            while (begin > 0 && title[begin - 1] == ' ')
                --begin;
            title.erase(begin, end - begin + 1);
            pos = begin;
        } else
            pos = end + 1;
    }
    while (!title.empty() && title.back() == ' ')
        title.pop_back();
    std::string lower = title;
    for (char &c : lower)
        if (c >= 'A' && c <= 'Z')
            c += 32;
    const std::string suffix = " full game";
    if (lower.size() > suffix.size() &&
        lower.compare(lower.size() - suffix.size(), suffix.size(), suffix) == 0)
        title.resize(title.size() - suffix.size());
    return title;
}

static int64_t readDirMtime(const std::string &path) {
#ifdef __vita__
    SceIoStat st{};
    if (sceIoGetstat(path.c_str(), &st) < 0)
        return 0;
    SceDateTime dt = st.st_mtime;
    struct tm t{};
    t.tm_year = dt.year - 1900;
    t.tm_mon = dt.month - 1;
    t.tm_mday = dt.day;
    t.tm_hour = dt.hour;
    t.tm_min = dt.minute;
    t.tm_sec = dt.second;
    int64_t ts = (int64_t)mktime(&t);
    return ts > 0 ? ts
                  : ((int64_t)dt.year * 10000000000LL + (int64_t)dt.month * 100000000LL +
                     (int64_t)dt.day * 1000000LL + (int64_t)dt.hour * 10000LL +
                     (int64_t)dt.minute * 100LL + dt.second);
#else
    struct stat st{};
    if (stat(path.c_str(), &st) != 0)
        return 0;
    return (int64_t)st.st_mtime;
#endif
}

// Заменяет файл временной копией с сохранением предыдущей версии.
static bool replaceWithBackup(const std::string &path, const std::string &temporary) {
    std::string backup = path + ".bak";
    std::ifstream existing(path);
    bool hadOld = existing.good();
    existing.close();
    if (hadOld) {
        std::remove(backup.c_str());
        if (std::rename(path.c_str(), backup.c_str()) != 0) {
            std::remove(temporary.c_str());
            return false;
        }
    }
    if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        if (hadOld)
            std::rename(backup.c_str(), path.c_str());
        std::remove(temporary.c_str());
        return false;
    }
    if (hadOld)
        std::remove(backup.c_str());
    return true;
}

// Подготавливает текстовое поле для записи в TSV.
static std::string sanitizeField(std::string s) {
    for (char &c : s) {
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    }
    return s;
}

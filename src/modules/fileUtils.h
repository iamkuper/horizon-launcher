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
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return false;
    f.seekg(0, std::ios::end);
    std::streamoff fileSize = f.tellg();
    if (fileSize < 22)
        return false;
    size_t tailSize = (size_t)std::min<std::streamoff>(fileSize, 65557);
    std::vector<uint8_t> tail(tailSize);
    f.seekg(fileSize - (std::streamoff)tailSize);
    f.read((char *)tail.data(), tail.size());
    if ((size_t)f.gcount() != tail.size())
        return false;
    size_t eocd = tail.size();
    for (size_t p = tail.size() - 22;; --p) {
        if (u32(tail, p) == 0x06054b50u && p + 22u + u16(tail, p + 20) == tail.size()) {
            eocd = p;
            break;
        }
        if (p == 0)
            break;
    }
    if (eocd == tail.size() || eocd + 22 > tail.size())
        return false;
    uint32_t cdSize = u32(tail, eocd + 12), cdOffset = u32(tail, eocd + 16);
    if (cdOffset == 0xffffffffu || cdSize == 0xffffffffu || cdSize > 16 * 1024 * 1024u ||
        (uint64_t)cdOffset + cdSize > (uint64_t)fileSize)
        return false;
    std::vector<uint8_t> cd(cdSize);
    f.clear();
    f.seekg(cdOffset);
    f.read((char *)cd.data(), cd.size());
    if ((size_t)f.gcount() != cd.size())
        return false;
    for (size_t p = 0; p + 46 <= cd.size() && u32(cd, p) == 0x02014b50u;) {
        uint16_t flags = u16(cd, p + 8), method = u16(cd, p + 10), nameLen = u16(cd, p + 28),
                 extraLen = u16(cd, p + 30), commentLen = u16(cd, p + 32);
        uint32_t comp = u32(cd, p + 20), raw = u32(cd, p + 24), local = u32(cd, p + 42);
        size_t next = p + 46u + nameLen + extraLen + commentLen;
        if (next > cd.size())
            return false;
        std::string name((char *)cd.data() + p + 46, nameLen);
        if (name == wanted ||
            name.size() > wanted.size() &&
                name.compare(name.size() - wanted.size(), wanted.size(), wanted) == 0) {
            if (comp > 256 * 1024 * 1024u || raw > 256 * 1024 * 1024u ||
                (uint64_t)local + 30 > (uint64_t)fileSize)
                return false;
            std::vector<uint8_t> hdr(30);
            f.clear();
            f.seekg(local);
            f.read((char *)hdr.data(), hdr.size());
            if ((size_t)f.gcount() != hdr.size() || u32(hdr, 0) != 0x04034b50u)
                return false;
            uint16_t ln = u16(hdr, 26), le = u16(hdr, 28);
            uint64_t data = (uint64_t)local + 30 + ln + le;
            if (data + comp > (uint64_t)fileSize)
                return false;
            std::vector<uint8_t> packed(comp);
            f.seekg((std::streamoff)data);
            f.read((char *)packed.data(), packed.size());
            if ((size_t)f.gcount() != packed.size())
                return false;
            if (method == 0) {
                output = std::move(packed);
                return output.size() == raw;
            }
            if (method == 8) {
                int decoded = 0;
                char *bytes = stbi_zlib_decode_noheader_malloc((const char *)packed.data(),
                                                               (int)packed.size(), &decoded);
                if (!bytes || decoded < 0 || (uint32_t)decoded != raw) {
                    if (bytes)
                        stbi_image_free((stbi_uc *)bytes);
                    return false;
                }
                output.assign((uint8_t *)bytes, (uint8_t *)bytes + decoded);
                stbi_image_free((stbi_uc *)bytes);
                return true;
            }
            return false;
        }
        p = next;
    }
    return false;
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

// Распаковывает содержимое архива в заданный каталог.
static bool zipExtractAll(const std::string &archive, const std::string &destination) {
    PerformanceScope perfScope("archive.extract");
    std::ifstream f(archive, std::ios::binary);
    if (!f)
        return false;
    f.seekg(0, std::ios::end);
    std::streamoff fileSize = f.tellg();
    if (fileSize < 22)
        return false;
    size_t tailSize = (size_t)std::min<std::streamoff>(fileSize, 65557);
    std::vector<uint8_t> tail(tailSize);
    f.seekg(fileSize - (std::streamoff)tailSize);
    f.read((char *)tail.data(), tail.size());
    if ((size_t)f.gcount() != tail.size())
        return false;
    size_t eocd = tail.size();
    for (size_t p = tail.size() - 22;; --p) {
        if (u32(tail, p) == 0x06054b50u && p + 22u + u16(tail, p + 20) == tail.size()) {
            eocd = p;
            break;
        }
        if (p == 0)
            break;
    }
    if (eocd == tail.size())
        return false;
    uint32_t cdSize = u32(tail, eocd + 12), cdOffset = u32(tail, eocd + 16);
    if (cdOffset == 0xffffffffu || cdSize == 0xffffffffu || cdSize > 32 * 1024 * 1024u ||
        (uint64_t)cdOffset + cdSize > (uint64_t)fileSize)
        return false;
    std::vector<uint8_t> cd(cdSize);
    f.clear();
    f.seekg(cdOffset);
    f.read((char *)cd.data(), cd.size());
    if ((size_t)f.gcount() != cd.size())
        return false;
    makeDirectories(destination);
    for (size_t p = 0; p + 46 <= cd.size() && u32(cd, p) == 0x02014b50u;) {
        uint16_t nameLen = u16(cd, p + 28), extraLen = u16(cd, p + 30),
                 commentLen = u16(cd, p + 32);
        size_t next = p + 46u + nameLen + extraLen + commentLen;
        if (next > cd.size())
            return false;
        std::string name((char *)cd.data() + p + 46, nameLen);
        p = next;
        if (!safeZipPath(name))
            return false;
        std::string outPath = destination + "/" + name;
        if (name.back() == '/' || name.back() == '\\') {
            makeDirectories(outPath);
            continue;
        }
        std::vector<uint8_t> bytes;
        if (!zipReadEntry(archive, name, bytes))
            return false;
        size_t slash = outPath.find_last_of("/\\");
        if (slash != std::string::npos)
            makeDirectories(outPath.substr(0, slash));
        std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out.write((const char *)bytes.data(), (std::streamsize)bytes.size());
        out.close();
        if (!out)
            return false;
    }
    return true;
}

// Распаковываем игровые данные потоком, чтобы не держать большие файлы в памяти Vita.
// Распаковывает игровые данные в разрешенный каталог назначения.
static bool extractGameFiles(const std::string &archive, const std::string &destination) {
    std::ifstream f(archive, std::ios::binary);
    if (!f)
        return false;
    f.seekg(0, std::ios::end);
    std::streamoff length = f.tellg();
    if (length < 22)
        return false;
    size_t tailSize = (size_t)std::min<std::streamoff>(length, 65557);
    std::vector<uint8_t> tail(tailSize);
    f.seekg(length - (std::streamoff)tailSize);
    f.read((char *)tail.data(), tailSize);
    if ((size_t)f.gcount() != tailSize)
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
    uint32_t cdSize = u32(tail, end + 12), cdOffset = u32(tail, end + 16);
    if (cdSize == 0xffffffffu || cdOffset == 0xffffffffu || cdSize > 32 * 1024 * 1024u ||
        (uint64_t)cdOffset + cdSize > (uint64_t)length)
        return false;
    std::vector<uint8_t> cd(cdSize);
    f.clear();
    f.seekg(cdOffset);
    f.read((char *)cd.data(), cdSize);
    if ((size_t)f.gcount() != cdSize)
        return false;
    size_t p = 0;
    while (p < cd.size()) {
        if (p + 46 > cd.size() || u32(cd, p) != 0x02014b50u)
            return false;
        uint16_t flags = u16(cd, p + 8), method = u16(cd, p + 10), nl = u16(cd, p + 28),
                 el = u16(cd, p + 30), cl = u16(cd, p + 32);
        uint32_t expectedCrc = u32(cd, p + 16), packed = u32(cd, p + 20), raw = u32(cd, p + 24),
                 local = u32(cd, p + 42), attrs = u32(cd, p + 38);
        size_t next = p + 46u + nl + el + cl;
        if (next > cd.size() || !nl || (flags & 1) || ((attrs >> 16) & 0170000) == 0120000)
            return false;
        std::string name((char *)cd.data() + p + 46, nl);
        p = next;
        if (name.find('\0') != std::string::npos || !safeZipPath(name))
            return false;
        std::replace(name.begin(), name.end(), '\\', '/');
        std::string outPath = destination + "/" + name;
        if (name.back() == '/') {
            makeDirectories(outPath);
            continue;
        }
        if ((method != 0 && method != 8) || (uint64_t)local + 30 > (uint64_t)length)
            return false;
        std::vector<uint8_t> hdr(30);
        f.clear();
        f.seekg(local);
        f.read((char *)hdr.data(), 30);
        if (f.gcount() != 30 || u32(hdr, 0) != 0x04034b50u)
            return false;
        uint64_t start = (uint64_t)local + 30 + u16(hdr, 26) + u16(hdr, 28);
        if (start + packed > (uint64_t)length)
            return false;
        size_t slash = outPath.find_last_of('/');
        if (slash != std::string::npos)
            makeDirectories(outPath.substr(0, slash));
        std::string tmp = outPath + ".horizon-part";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        f.clear();
        f.seekg((std::streamoff)start);
        uint8_t inBuf[16384], outBuf[16384];
        uint64_t remaining = packed, written = 0;
        uLong crc = crc32(0L, Z_NULL, 0);
        z_stream z{};
        bool initialized = method == 8 && inflateInit2(&z, -MAX_WBITS) == Z_OK;
        bool ok = method == 0 || initialized;
        int status = Z_OK;
        while (ok && remaining) {
            size_t count = (size_t)std::min<uint64_t>(remaining, sizeof inBuf);
            f.read((char *)inBuf, count);
            if ((size_t)f.gcount() != count) {
                ok = false;
                break;
            }
            remaining -= count;
            if (method == 0) {
                out.write((char *)inBuf, count);
                crc = crc32(crc, inBuf, (uInt)count);
                written += count;
                ok = (bool)out;
                continue;
            }
            z.next_in = inBuf;
            z.avail_in = (uInt)count;
            while (ok && z.avail_in) {
                z.next_out = outBuf;
                z.avail_out = sizeof outBuf;
                status = inflate(&z, Z_NO_FLUSH);
                size_t n = sizeof outBuf - z.avail_out;
                if (status != Z_OK && status != Z_STREAM_END) {
                    ok = false;
                    break;
                }
                if (n) {
                    out.write((char *)outBuf, n);
                    crc = crc32(crc, outBuf, (uInt)n);
                    written += n;
                    if (!out || written > raw) {
                        ok = false;
                        break;
                    }
                }
                if (status == Z_STREAM_END) {
                    if (z.avail_in || remaining)
                        ok = false;
                    break;
                }
            }
            if (status == Z_STREAM_END)
                break;
        }
        if (initialized)
            inflateEnd(&z);
        if (method == 8 && status != Z_STREAM_END)
            ok = false;
        out.close();
        ok = ok && (bool)out && written == raw && (uint32_t)crc == expectedCrc;
        if (!ok) {
            std::remove(tmp.c_str());
            return false;
        }
        if (!replaceWithBackup(outPath, tmp)) {
            std::remove(tmp.c_str());
            return false;
        }
    }
    return true;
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

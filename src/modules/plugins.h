#pragma once

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <vector>

// Установка плагинов Horizon. Они лежат внутри приложения, Horizon копирует их в ur0:tai
// и дописывает в config.txt. Проверка на Mac: tests/plugins.cpp.
struct PluginSetup {
    struct Plugin {
        const char *file, *section;
    };
    static constexpr int count = 3;
    static const Plugin &at(int index) {
        static const Plugin plugins[count] = {{"horizon-cover.skprx", "*KERNEL"},
                                              {"horizon-return.suprx", "*main"},
                                              {"horizon-download.suprx", "*main"}};
        return plugins[index];
    }
    // Так помечены строки, отключенные Horizon. При удалении плагинов они возвращаются.
    static constexpr const char *offMark = "#[Horizon] ";

    // Папки можно заменить для проверки.
    std::string source = "app0:plugins/", target = "ur0:tai/";
    std::string configs[2] = {"ux0:tai/config.txt", "ur0:tai/config.txt"};

    enum State { absent, outdated, current };
    enum Result { done, noConfig, noSpace, badConfig, writeFailed };

    static std::string trim(const std::string &s) {
        const size_t from = s.find_first_not_of(" \t\r\xEF\xBB\xBF"), to = s.find_last_not_of(" \t\r");
        return from == std::string::npos || to < from ? "" : s.substr(from, to - from + 1);
    }
    static std::string lower(std::string s) {
        for (char &c : s)
            c = (char)std::tolower((unsigned char)c);
        return s;
    }
    // Имя файла плагина из строки конфига. Пусто для разделов, комментариев и пустых строк.
    static std::string fileName(const std::string &line) {
        const std::string s = trim(line);
        if (s.empty() || s[0] == '#' || s[0] == '*')
            return "";
        return lower(s.substr(s.find_last_of("/:") + 1));
    }
    static bool rival(const std::string &line) {
        return fileName(line).rfind("return-to-launcher", 0) == 0;
    }
    static int own(const std::string &line) {
        const std::string name = fileName(line);
        for (int i = 0; i < count; ++i)
            if (name == at(i).file)
                return i;
        return -1;
    }
    static std::vector<std::string> split(const std::string &text) {
        std::vector<std::string> lines;
        for (size_t from = 0; from < text.size();) {
            const size_t end = text.find('\n', from);
            if (end == std::string::npos) {
                lines.push_back(text.substr(from));
                break;
            }
            lines.push_back(text.substr(from, end - from));
            from = end + 1;
        }
        return lines;
    }
    static bool hasRival(const std::string &text) {
        const auto lines = split(text);
        return std::any_of(lines.begin(), lines.end(), rival);
    }
    // Все три плагина записаны в своих разделах.
    static int entries(const std::string &text) {
        std::string section;
        bool found[count] = {};
        for (const std::string &line : split(text)) {
            const std::string s = trim(line);
            if (!s.empty() && s[0] == '*')
                section = s;
            const int i = own(line);
            if (i >= 0 && section == at(i).section)
                found[i] = true;
        }
        return found[0] + found[1] + found[2];
    }

    // Возвращает новый текст конфига. Чужие строки, комментарии и порядок загрузки сохраняются.
    std::string edit(const std::string &text, bool install) const {
        const std::string end = text.find("\r\n") != std::string::npos ? "\r" : "";
        std::vector<std::string> lines;
        std::string current;
        bool placed[count] = {};
        for (const std::string &line : split(text)) {
            const std::string s = trim(line);
            if (!s.empty() && s[0] == '*')
                current = s;
            const int mine = own(line);
            if (mine >= 0) {
                // Уже стоящая строка остается на своем месте, лишние убираем.
                if (install && !placed[mine] && current == at(mine).section) {
                    placed[mine] = true;
                    lines.push_back(target + at(mine).file + end);
                }
                continue;
            }
            if (install && rival(line))
                lines.push_back(offMark + line);
            else if (!install && line.rfind(offMark, 0) == 0)
                lines.push_back(line.substr(std::string(offMark).size()));
            else
                lines.push_back(line);
        }
        if (install)
            for (const char *section : {"*KERNEL", "*main"}) {
                std::vector<std::string> added;
                for (int i = 0; i < count; ++i)
                    if (!placed[i] && std::string(at(i).section) == section)
                        added.push_back(target + at(i).file + end);
                if (added.empty())
                    continue;
                size_t place = lines.size();
                bool inside = false, exists = false;
                for (size_t i = 0; i < lines.size(); ++i) {
                    const std::string s = trim(lines[i]);
                    if (!s.empty() && s[0] == '*') {
                        if (exists)
                            break;
                        inside = exists = s == section;
                    }
                    // После последнего плагина раздела, а в пустом разделе сразу после заголовка.
                    if (inside && !s.empty() && (s[0] != '#' || lines[i].rfind(offMark, 0) == 0))
                        place = i + 1;
                }
                if (!exists) {
                    // Плагины ядра принято писать первыми, но порядок разделов ни на что не влияет.
                    lines.push_back(section + end);
                    place = lines.size();
                }
                lines.insert(lines.begin() + (long)place, added.begin(), added.end());
            }
        std::string result;
        for (const std::string &line : lines)
            result += line + "\n";
        // В последней строке без перевода могло не быть и \r.
        return result;
    }
    // Список чужих плагинов с их разделами: после правки он обязан совпасть.
    static std::string others(const std::string &text) {
        std::string section, result;
        for (const std::string &line : split(text)) {
            const std::string s = trim(line);
            if (!s.empty() && s[0] == '*')
                section = s;
            else if (!fileName(line).empty() && own(line) < 0 && !rival(line))
                result += section + "|" + s + "\n";
        }
        return result;
    }

    static bool read(const std::string &path, std::string &data) {
        data.clear();
        FILE *f = std::fopen(path.c_str(), "rb");
        if (!f)
            return false;
        static char part[16384];
        size_t size;
        while ((size = std::fread(part, 1, sizeof part, f)) > 0)
            data.append(part, size);
        const bool ok = !std::ferror(f);
        std::fclose(f);
        return ok;
    }
    // Пишет рядом, перечитывает и только потом заменяет. Прежний файл остается в backup.
    static bool write(const std::string &path, const std::string &data, const std::string &backup) {
        const std::string temporary = path + ".hzn";
        FILE *f = std::fopen(temporary.c_str(), "wb");
        if (!f)
            return false;
        bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
        ok = std::fclose(f) == 0 && ok;
#ifdef __vita__
        sceIoSync("ur0:", 0);
        sceIoSync("ux0:", 0);
#endif
        std::string check;
        ok = ok && read(temporary, check) && check == data;
        std::string old;
        const bool existed = ok && read(path, old);
        if (ok && existed) {
            std::remove(backup.c_str());
            ok = std::rename(path.c_str(), backup.c_str()) == 0;
        }
        if (ok && std::rename(temporary.c_str(), path.c_str()) != 0) {
            if (existed)
                std::rename(backup.c_str(), path.c_str());
            ok = false;
        }
        if (!ok)
            std::remove(temporary.c_str());
#ifdef __vita__
        sceIoSync("ur0:", 0);
        sceIoSync("ux0:", 0);
#endif
        return ok;
    }

    // taiHEN берет конфиг с ux0, а ur0 только если там его нет.
    std::string config(std::string &text) const {
        for (const std::string &path : configs)
            if (read(path, text))
                return path;
        return "";
    }
    bool available() const {
        std::string data;
        for (int i = 0; i < count; ++i)
            if (!read(source + at(i).file, data) || data.empty())
                return false;
        return true;
    }
    bool rivalActive() const {
        std::string text;
        return !config(text).empty() && hasRival(text);
    }
    State state() const {
        std::string text, mine, theirs;
        if (config(text).empty())
            return absent;
        const int found = entries(text);
        if (!found)
            return absent;
        if (found < count)
            return outdated;
        for (int i = 0; i < count; ++i)
            if (read(source + at(i).file, mine) &&
                (!read(target + at(i).file, theirs) || mine != theirs))
                return outdated;
        return current;
    }

    // Сначала файлы, потом конфиг: оборванная установка не оставит ссылок на отсутствующие плагины.
    Result install() const {
        std::string text, data, old;
        const std::string path = config(text);
        if (path.empty())
            return noConfig;
        const std::string next = edit(text, true);
        if (entries(next) != count || hasRival(next) || others(next) != others(text))
            return badConfig;
        for (int i = 0; i < count; ++i) {
            const std::string to = target + at(i).file;
            if (!read(source + at(i).file, data) || data.empty())
                return writeFailed;
            if (read(to, old) && old == data)
                continue;
            const bool ok = write(to, data, to + ".old");
            std::remove((to + ".old").c_str());
            if (!ok)
                return noSpace;
        }
        if (next == text)
            return done;
        return write(path, next, backupPath(path)) ? done : writeFailed;
    }
    Result remove() const {
        std::string text;
        const std::string path = config(text);
        if (path.empty())
            return noConfig;
        const std::string next = edit(text, false);
        if (entries(next) || (next != text && !write(path, next, backupPath(path))))
            return writeFailed;
        for (int i = 0; i < count; ++i)
            std::remove((target + at(i).file).c_str());
        return done;
    }
    static std::string backupPath(const std::string &config) {
        return config.substr(0, config.size() - 4) + ".before-horizon.txt";
    }
};

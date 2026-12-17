#pragma once

// Хранение истории запусков и статистики активности.

// Пользовательские названия хранятся отдельно от обновляемых метаданных.
static std::map<std::string, std::string> readCustomNames(const std::string &path) {
    std::map<std::string, std::string> names;
    std::ifstream f(path);
    if (!f) {
        f.clear();
        f.open(path + ".bak");
    }
    std::string line;
    while (std::getline(f, line)) {
        size_t split = line.find('\t');
        if (split != std::string::npos && validId(line.substr(0, split)))
            names[line.substr(0, split)] = line.substr(split + 1);
    }
    return names;
}
static bool saveCustomNames(const std::string &path,
                            const std::map<std::string, std::string> &names) {
    std::string temp = path + ".tmp";
    std::ofstream f(temp, std::ios::trunc);
    for (const auto &entry : names)
        f << entry.first << '\t' << entry.second << '\n';
    f.close();
    return f && replaceWithBackup(path, temp);
}

// Читает пользовательские категории по Title ID. Старое обозначение PS1 приводится к PSOne.
static std::map<std::string, int> readCategories(const std::string &path) {
    std::map<std::string, int> result;
    std::ifstream f(path);
    if (!f) {
        std::string backup = path + ".bak";
        f.clear();
        f.open(backup);
    }
    std::string id, name;
    while (f >> id >> name) {
        if (!validId(id))
            continue;
        if (name == "PS1")
            name = "PSOne";
        for (int i = 1; i < tabCount; i++)
            if (name == tabNames[i])
                result[id] = i;
    }
    return result;
}

struct LaunchEntry {
    int64_t timestamp = 0;
    uint64_t order = 0;
};
using LaunchHistory = std::map<std::string, LaunchEntry>;
// Загружает историю запусков. Порядковый номер помогает различать события в одну секунду.
static LaunchHistory readHistory(const std::string &path) {
    LaunchHistory history;
    std::ifstream f(path);
    if (!f) {
        f.clear();
        f.open(path + ".bak");
    }
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream row(line);
        std::string id;
        int64_t timestamp = 0;
        uint64_t order = 0;
        if (row >> id >> timestamp >> order && validId(id) && timestamp > 0 && order > 0)
            history[id] = {timestamp, order};
    }
    return history;
}
struct ResumeSelection {
    int category = -1;
    std::string appId;
};
// Восстанавливает категорию и выбранную карточку после возврата из игры.
static ResumeSelection readResumeSelection(const std::string &path) {
    ResumeSelection state;
    std::ifstream f(path);
    if (!f)
        return state;
    int category = -1;
    std::string appId;
    if (f >> category >> appId && category >= 0 && category < tabCount && validId(appId)) {
        state.category = category;
        state.appId = appId;
    }
    return state;
}
// Сохраняет положение курсора перед выходом в другое приложение.
static bool saveResumeSelection(const std::string &path, int category, const std::string &appId) {
    if (path.empty() || category < 0 || category >= tabCount || !validId(appId))
        return false;
    std::ofstream f(path, std::ios::trunc);
    if (!f)
        return false;
    f << category << ' ' << appId << '\n';
    f.flush();
    return (bool)f;
}
// Записывает историю через временный файл, чтобы не потерять прежние данные при сбое.
static bool saveHistory(const std::string &path, const LaunchHistory &history) {
    std::string temp = path + ".tmp";
    {
        std::ofstream f(temp, std::ios::trunc);
        if (!f)
            return false;
        for (const auto &row : history)
            f << row.first << ' ' << row.second.timestamp << ' ' << row.second.order << '\n';
        f.flush();
        if (!f) {
            f.close();
            std::remove(temp.c_str());
            return false;
        }
    }
    return replaceWithBackup(path, temp);
}
// Обновляет отметку активности приложения при добавлении или изменении.
static bool touchActivity(LaunchHistory &history, const std::string &id) {
    if (!validId(id))
        return false;
    uint64_t order = 0;
    int64_t stamp = (int64_t)time(nullptr);
    for (const auto &entry : history) {
        order = std::max(order, entry.second.order);
        stamp = std::max(stamp, entry.second.timestamp);
    }
    if (stamp <= 0 || order == UINT64_MAX)
        return false;
    history[id] = {stamp, order + 1};
    return true;
}
// Согласует историю с текущей библиотекой после сканирования.
static bool reconcileActivity(LaunchHistory &history, const std::vector<App> &current,
                              const std::vector<App> &previous, bool complete) {
    if (current.empty())
        return false;
    std::map<std::string, const App *> old;
    for (const auto &app : previous)
        old[app.id] = &app;
    std::set<std::string> present;
    bool changed = false;
    uint64_t order = 0;
    int64_t stamp = (int64_t)time(nullptr);
    for (const auto &entry : history) {
        order = std::max(order, entry.second.order);
        stamp = std::max(stamp, entry.second.timestamp);
    }
    for (const auto &app : current) {
        if (!validId(app.id))
            continue;
        present.insert(app.id);
        if (app.id == storeId)
            continue;
        auto prior = old.find(app.id);
        bool modified = prior != old.end() && !app.demo && !app.isVpk &&
                        (app.version != prior->second->version ||
                         (app.dirMtime > 0 && prior->second->dirMtime > 0 &&
                          app.dirMtime != prior->second->dirMtime));
        if ((!history.count(app.id) || modified) && stamp > 0 && order < UINT64_MAX) {
            history[app.id] = {stamp, ++order};
            changed = true;
        }
    }
    if (complete)
        for (auto it = history.begin(); it != history.end();) {
            if (!present.count(it->first)) {
                it = history.erase(it);
                changed = true;
            } else
                ++it;
        }
    return changed;
}
// Сортирует видимые карточки по активности с учетом закрепленных элементов.
static void sortRecent(std::vector<int> &visible, const std::vector<App> &apps,
                       const LaunchHistory &history, int category) {
    (void)category;
    struct SortEntry {
        int index;
        LaunchEntry activity;
    };
    std::vector<SortEntry> entries;
    entries.reserve(visible.size());
    // Ищем историю один раз на карточку. Компаратор вызывается много раз при сортировке.
    for (int index : visible) {
        auto it = history.find(apps[index].id);
        entries.push_back({index, it == history.end() ? LaunchEntry{} : it->second});
    }
    std::stable_sort(entries.begin(), entries.end(), [&](const SortEntry &a, const SortEntry &b) {
        const auto &x = a.activity;
        const auto &y = b.activity;
        if (x.timestamp != y.timestamp)
            return x.timestamp > y.timestamp;
        if (x.order != y.order)
            return x.order > y.order;
        return apps[a.index].title < apps[b.index].title;
    });
    for (size_t i = 0; i < entries.size(); ++i)
        visible[i] = entries[i].index;
    pinStore(visible, apps, category);
}
// Порядок карточек. Числа сохраняются в настройках, поэтому менять их нельзя.
enum LibraryOrder { sortByActivity = 0, sortByName = 1, sortByPlayTime = 2, sortByNewest = 3 };
// Приводит латиницу и кириллицу к одному регистру, «ё» сравнивается как «е».
static std::string foldTitle(const std::string &title) {
    std::string out;
    out.reserve(title.size());
    for (size_t i = 0; i < title.size(); ++i) {
        unsigned char c = (unsigned char)title[i];
        unsigned char next = i + 1 < title.size() ? (unsigned char)title[i + 1] : 0;
        if ((c == 0xD0 && next == 0x81) || (c == 0xD1 && next == 0x91))
            out += "\xD0\xB5", ++i;
        else if (c == 0xD0 && next >= 0x90 && next <= 0x9F)
            out += '\xD0', out += (char)(next + 0x20), ++i;
        else if (c == 0xD0 && next >= 0xA0 && next <= 0xAF)
            out += '\xD1', out += (char)(next - 0x20), ++i;
        else
            out += c < 0x80 ? (char)std::tolower(c) : (char)c;
    }
    return out;
}
// Упорядочивает карточки по настройке. При равных значениях сохраняется порядок по активности.
static void sortLibrary(std::vector<int> &visible, const std::vector<App> &apps,
                        const LaunchHistory &history, const PlayTimeMap &playTimes,
                        const std::map<std::string, std::string> &customNames, int order,
                        int category) {
    sortRecent(visible, apps, history, category);
    if (order == sortByActivity)
        return;
    struct SortEntry {
        int index;
        std::string name;
        int64_t value;
    };
    std::vector<SortEntry> entries;
    entries.reserve(visible.size());
    for (int index : visible) {
        const App &app = apps[index];
        SortEntry entry{index, {}, 0};
        if (order == sortByName) {
            auto custom = customNames.find(app.id);
            entry.name = foldTitle(custom == customNames.end() ? app.title : custom->second);
        } else if (order == sortByPlayTime) {
            auto played = playTimes.find(app.id);
            entry.value = played == playTimes.end() ? 0 : (int64_t)played->second;
        } else {
            // У VPK нет папки приложения, поэтому берем время появления в библиотеке.
            auto seen = app.isVpk ? history.find(app.id) : history.end();
            entry.value = seen != history.end() ? seen->second.timestamp : app.dirMtime;
        }
        entries.push_back(std::move(entry));
    }
    std::stable_sort(entries.begin(), entries.end(), [](const SortEntry &a, const SortEntry &b) {
        return a.value != b.value ? a.value > b.value : a.name < b.name;
    });
    for (size_t i = 0; i < entries.size(); ++i)
        visible[i] = entries[i].index;
    pinStore(visible, apps, category);
}
// Сохраняет ручные изменения категорий в локальный файл.
static bool saveCategories(const std::string &path, const std::map<std::string, int> &entries) {
    std::string temporary = path + ".tmp";
    {
        std::ofstream f(temporary, std::ios::trunc);
        if (!f)
            return false;
        for (const auto &entry : entries)
            f << entry.first << ' ' << tabNames[entry.second] << '\n';
        f.flush();
        if (!f) {
            f.close();
            std::remove(temporary.c_str());
            return false;
        }
    }
    return replaceWithBackup(path, temporary);
}

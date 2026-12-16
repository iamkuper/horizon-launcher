#pragma once

// Чтение и запись полей каталога магазина.

// Экранирует управляющие символы для хранения поля в одной строке кеша.
static std::string encodeStoreField(const std::string &value) {
    std::string out;
    for (char c : value) {
        if (c == '\\')
            out += "\\\\";
        else if (c == '\n')
            out += "\\n";
        else if (c == '\r')
            out += "\\r";
        else if (c == '\t')
            out += "\\t";
        else
            out += c;
    }
    return out;
}
// Восстанавливает переносы строк и другие экранированные символы из кеша.
static std::string decodeStoreField(const std::string &value) {
    std::string out;
    for (size_t i = 0; i < value.size(); ++i) {
        char c = value[i];
        if (c == '\\' && i + 1 < value.size()) {
            char e = value[++i];
            switch (e) {
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case 't':
                out += '\t';
                break;
            default:
                out += e;
                break;
            }
        } else
            out += c;
    }
    return out;
}
// Выбирает единицы размера для отображения в карточке магазина.
static std::string formatStoreSize(uint64_t bytes) {
    char label[24];
    if (bytes >= 1024ULL * 1024 * 1024)
        std::snprintf(label, sizeof(label), "%.1f GB", bytes / (1024.0 * 1024 * 1024));
    else if (bytes >= 1024ULL * 1024)
        std::snprintf(label, sizeof(label), "%.1f MB", bytes / (1024.0 * 1024));
    else
        std::snprintf(label, sizeof(label), "%.1f KB", bytes / 1024.0);
    return label;
}
// Преобразует дату каталога в читаемый вид с учетом языка.
static std::string formatStoreDate(const std::string &value, bool russian) {
    if (value.size() != 10 || value[4] != '-' || value[7] != '-')
        return value;
    int year = 0, month = 0, day = 0;
    if (std::sscanf(value.c_str(), "%4d-%2d-%2d", &year, &month, &day) != 3 || month < 1 ||
        month > 12 || day < 1 || day > 31)
        return value;
    static const char *ru[] = {"января", "февраля", "марта",    "апреля",  "мая",    "июня",
                               "июля",   "августа", "сентября", "октября", "ноября", "декабря"};
    static const char *en[] = {"January",   "February", "March",    "April",
                               "May",       "June",     "July",     "August",
                               "September", "October",  "November", "December"};
    return std::to_string(day) + " " + (russian ? ru[month - 1] : en[month - 1]) + " " +
           std::to_string(year);
}
// Приводит запись версии к единому отображаемому формату.
static std::string formatStoreVersion(const std::string &value) {
    size_t start = 0;
    while (start < value.size() && std::isspace((unsigned char)value[start]))
        ++start;
    if (value.size() - start >= 7) {
        std::string prefix = value.substr(start, 7);
        for (char &c : prefix)
            c = (char)std::tolower((unsigned char)c);
        if (prefix == "version")
            start += 7;
    }
    size_t prefixStart = start;
    while (start < value.size()) {
        unsigned char c = (unsigned char)value[start];
        if (std::isspace(c) || c == 'v' || c == 'V' || c == '.')
            ++start;
        else
            break;
    }
    if (start < value.size() && !std::isdigit((unsigned char)value[start]) && start > prefixStart &&
        start - prefixStart == 1 && (value[prefixStart] == 'v' || value[prefixStart] == 'V'))
        start = prefixStart;
    return start == value.size() ? "" : "v " + value.substr(start);
}
static std::string storeCategoryLabel(const std::string &value, bool russian) {
    static const std::pair<const char *, const char *> labels[] = {{"all", "Все"},
                                                                   {"customization", "Оформление"},
                                                                   {"demos", "Демо"},
                                                                   {"development", "Разработка"},
                                                                   {"education", "Обучение"},
                                                                   {"emulators", "Эмуляторы"},
                                                                   {"games", "Игры"},
                                                                   {"modding", "Моды"},
                                                                   {"media", "Медиа"},
                                                                   {"networking", "Сеть"},
                                                                   {"plugins", "Плагины"},
                                                                   {"ports", "Порты"},
                                                                   {"system", "Система"},
                                                                   {"utilities", "Утилиты"}};
    if (russian)
        for (const auto &entry : labels)
            if (value == entry.first)
                return entry.second;
    std::string result = value;
    bool capitalize = true;
    for (char &c : result) {
        if (c == '_' || c == '-') {
            c = ' ';
            capitalize = true;
        } else if (capitalize && c >= 'a' && c <= 'z') {
            c = (char)(c - 32);
            capitalize = false;
        } else if (c != ' ')
            capitalize = false;
    }
    return result.empty() ? "All" : result;
}
static std::string lowerSearchText(std::string value) {
    for (char &c : value)
        if ((unsigned char)c < 128)
            c = (char)std::tolower((unsigned char)c);
    return value;
}
static void eraseLastUtf8(std::string &value) {
    if (value.empty())
        return;
    size_t cut = value.size() - 1;
    while (cut > 0 && ((unsigned char)value[cut] & 0xc0) == 0x80)
        --cut;
    value.resize(cut);
}
// Читает сохраненный каталог релизов с диска.
static std::vector<StoreRelease> readStoreReleases(const std::string &path) {
    std::vector<StoreRelease> out;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream row(line);
        StoreRelease item;
        std::getline(row, item.platform, '\t');
        std::getline(row, item.id, '\t');
        std::getline(row, item.title, '\t');
        std::getline(row, item.version, '\t');
        std::getline(row, item.icon, '\t');
        std::getline(row, item.description, '\t');
        std::getline(row, item.date, '\t');
        std::string size;
        std::getline(row, size, '\t');
        if (!size.empty())
            item.sizeBytes = std::strtoull(size.c_str(), nullptr, 10);
        std::getline(row, item.category, '\t');
        std::string sids;
        std::getline(row, sids, '\t');
        std::istringstream sidStream(sids);
        std::string sid;
        while (std::getline(sidStream, sid, '|'))
            if (!sid.empty())
                item.subcategories.push_back(sid);
        std::string screenshots;
        std::getline(row, screenshots, '\t');
        std::istringstream shotStream(screenshots);
        std::string shot;
        while (std::getline(shotStream, shot, '|'))
            if (shot.rfind("https://", 0) == 0)
                item.screenshots.push_back(shot);
        std::string gameFiles;
        std::getline(row, gameFiles, '\t');
        if (!gameFiles.empty())
            item.gameFilesBytes = std::strtoull(gameFiles.c_str(), nullptr, 10);
        std::string field;
        std::getline(row, field, '\t');
        item.fullDescription = decodeStoreField(field);
        field.clear();
        std::getline(row, field, '\t');
        item.requirements = decodeStoreField(field);
        field.clear();
        std::getline(row, field, '\t');
        item.downloadUrl = decodeStoreField(field);
        field.clear();
        std::getline(row, field, '\t');
        item.gameFilesUrl = decodeStoreField(field);
        field.clear();
        std::getline(row, field, '\t');
        item.gameFilesPath = decodeStoreField(field);
        if (!item.title.empty())
            out.push_back(std::move(item));
    }
    return out;
}

#pragma once

// Отрисовка текста, значков и элементов интерфейса.

static SDL_Renderer *renderer;
static SDL_Texture *fontTex;
static SDL_Texture *packageBadgeTexture = nullptr;
static SDL_Texture *updateBadgeTexture = nullptr;
static SDL_Texture *syncIconTexture = nullptr;
static SDL_Texture *clockTagTexture = nullptr;
static SDL_Texture *trophyTagTexture = nullptr;
static SDL_Texture *searchIconTexture = nullptr;
static SDL_Texture *storeFadeTexture = nullptr;
static SDL_Texture *storeFooterFadeTexture = nullptr;
// Декодирует следующий символ UTF-8 и сдвигает указатель.
static uint32_t nextChar(const char *&p) {
    unsigned char c = *p++;
    if (c < 128)
        return c;
    if ((c & 0xe0) == 0xc0 && (*p & 0xc0) == 0x80) {
        uint32_t n = ((c & 31) << 6) | (*p++ & 63);
        return n;
    }
    if ((c & 0xf0) == 0xe0 && p[0] && p[1]) {
        uint32_t n = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63);
        p += 2;
        return n;
    }
    while ((*p & 0xc0) == 0x80)
        p++;
    return '?';
}
static std::string capitalizeDescription(std::string value) {
    const char *base = value.c_str();
    const char *p = base;
    while (*p) {
        const char *start = p;
        uint32_t cp = nextChar(p), upper = cp;
        if (cp >= 'a' && cp <= 'z')
            upper = cp - 32;
        else if (cp >= 0x430 && cp <= 0x44f)
            upper = cp - 0x20;
        else if (cp == 0x451)
            upper = 0x401;
        else if ((cp >= 'A' && cp <= 'Z') || (cp >= 0x410 && cp <= 0x42f) || cp == 0x401 ||
                 cp >= 0x80)
            break;
        if (upper != cp) {
            std::string replacement;
            if (upper < 128)
                replacement.push_back((char)upper);
            else {
                replacement.push_back((char)(0xc0 | (upper >> 6)));
                replacement.push_back((char)(0x80 | (upper & 63)));
            }
            value.replace(start - base, p - start, replacement);
            break;
        }
    }
    return value;
}
// Находит ячейку символа в атласе шрифта.
static int glyph(uint32_t c) {
    if (c >= 32 && c < 127)
        return c - 32;
    if (c >= 0x410 && c <= 0x44f)
        return 95 + c - 0x410;
    if (c == 0x401)
        return 159;
    if (c == 0x451)
        return 160;
    // Точку-разделитель рисуем обычной точкой, поднятой в text().
    if (c == 0x00b7)
        return '.' - 32;
    if (c == 0x00ae)
        return 161;
    if (c == 0x2122)
        return 162;
    if (c == 0x00a9)
        return 163;
    if (c == 0x2014)
        return 164;
    if (c == 0x2013)
        return 165;
    if (c == 0x2018)
        return 166;
    if (c == 0x2019)
        return 167;
    if (c == 0x201c)
        return 168;
    if (c == 0x201d)
        return 169;
    if (c == 0x2026)
        return 170;
    if (c == 0x00ab)
        return 171;
    if (c == 0x00bb)
        return 172;
    return '?' - 32;
}

static std::unordered_map<std::string, int> textWidthCache;
static bool textWidthCacheLanguage = false;

static void invalidateTextWidthCache() {
    textWidthCache.clear();
}

// Измеряет строку с учетом метрик шрифта и кеширует результат.
static int textWidth(const std::string &s, int size) {
    if (textWidthCacheLanguage != russianUi) {
        textWidthCache.clear();
        textWidthCacheLanguage = russianUi;
    }
    if (textWidthCache.size() > 2048) {
        textWidthCache.clear();
    }
    std::string key;
    key.reserve(s.size() + 4);
    key.push_back((char)(size & 0xFF));
    key.push_back((char)((size >> 8) & 0xFF));
    key.append(s);

    auto it = textWidthCache.find(key);
    if (it != textWidthCache.end())
        return it->second;

    std::string localized = tr(s);
    const char *p = localized.c_str();
    int n = 0;
    while (*p) {
        int g = glyph(nextChar(p));
        n += (int)std::round(FONT_ADV[g] * size / 58.f);
    }
    textWidthCache.emplace(std::move(key), n);
    return n;
}
// Сокращает строку до доступной ширины.
static std::string fitTextToWidth(std::string value, int size, int maxWidth) {
    if (textWidth(value, size) <= maxWidth)
        return value;
    while (!value.empty() && textWidth(value + "...", size) > maxWidth) {
        size_t cut = value.size() - 1;
        while (cut > 0 && ((unsigned char)value[cut] & 0xc0) == 0x80)
            --cut;
        value.resize(cut);
    }
    return value.empty() ? std::string() : value + "...";
}

// Разбивает длинное название магазина на строки карточки.
static std::vector<std::string> storeTitleLines(const std::string &title) {
    size_t characters = 0;
    for (unsigned char c : title)
        if ((c & 0xc0) != 0x80)
            ++characters;
    constexpr int width = storeCardW - 20;
    if (characters <= 20 || title.find(": ") == std::string::npos)
        return {fitTextToWidth(title, 18, width)};
    std::vector<std::string> lines;
    size_t start = 0;
    while (lines.size() < 3) {
        size_t colon = title.find(": ", start);
        if (colon == std::string::npos)
            break;
        lines.push_back(fitTextToWidth(title.substr(start, colon - start + 1), 18, width));
        start = colon + 2;
    }
    if (start < title.size())
        lines.push_back(fitTextToWidth(title.substr(start), 18, width));
    return lines;
}

// Заголовок карточки раскладывается один раз до смены каталога или языка.
struct StoreTitleCache {
    std::unordered_map<size_t, std::vector<std::string>> lines;
    bool language = russianUi;

    const std::vector<std::string> &get(size_t index, const std::string &title) {
        if (language != russianUi) {
            clear();
            language = russianUi;
        }
        auto it = lines.find(index);
        if (it == lines.end())
            it = lines.emplace(index, storeTitleLines(title)).first;
        return it->second;
    }

    void clear() {
        lines.clear();
    }
};

static int tabWidth(int i) {
    return textWidth(tabNames[i], tabFont) + 2 * tabPadding;
}
static int tabX(int i) {
    int x = tabStartX;
    for (int j = 0; j < i; ++j)
        x += tabWidth(j) + tabGap;
    return x;
}
// Рисует символы из атласа в координатах интерфейса.
static void text(int x, int y, const std::string &s, int size,
                 SDL_Color color = {255, 255, 255, 255}, bool heavy = false) {
    SDL_SetTextureColorMod(fontTex, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(fontTex, color.a);
    std::string localized = tr(s);
    const char *p = localized.c_str();
    int scaleW = size * 64 / 58, scaleH = size * 80 / 58;
    while (*p) {
        uint32_t c = nextChar(p);
        int g = glyph(c);
        SDL_Rect src = {(g % 16) * 64, (g / 16) * 80 + (heavy ? 1120 : 0), 64, 80},
                 dst = {x, c == 0x00b7 ? y - (size + 2) / 4 : y, scaleW, scaleH};
        SDL_RenderCopy(renderer, fontTex, &src, &dst);
        x += (int)std::round(FONT_ADV[g] * size / 58.f);
    }
}
static int boldWidth(const std::string &s, int size) {
    int width = 0;
    const char *chars = "0123456789%-";
    for (char c : s) {
        const char *p = std::strchr(chars, c);
        if (p)
            width += (int)std::round(FONT_BOLD_ADV[p - chars] * size / 58.f);
    }
    return width;
}
static void boldText(int x, int y, const std::string &s, int size, SDL_Color color) {
    SDL_SetTextureColorMod(fontTex, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(fontTex, color.a);
    for (char c : s) {
        const char *chars = "0123456789%-";
        const char *p = std::strchr(chars, c);
        if (!p)
            continue;
        int i = (int)(p - chars);
        SDL_Rect src{i * 64, 1040, 64, 80}, dst{x, y, size * 64 / 58, size * 80 / 58};
        SDL_RenderCopy(renderer, fontTex, &src, &dst);
        x += (int)std::round(FONT_BOLD_ADV[i] * size / 58.f);
    }
}

// Переносит текст по доступной ширине с учетом границ UTF-8.
static std::vector<std::string> buildWrappedLines(const std::string &original, int size,
                                                  int maxWidth, int maxLines) {
    std::vector<std::string> lines;
    std::string value = tr(original);
    std::string line;
    size_t pos = 0;
    while (pos < value.size() && (int)lines.size() < maxLines) {
        size_t end = value.find(' ', pos);
        if (end == std::string::npos)
            end = value.size();
        std::string word = value.substr(pos, end - pos);
        std::string candidate = line.empty() ? word : line + " " + word;
        if (textWidth(candidate, size) > maxWidth && !line.empty()) {
            lines.push_back(std::move(line));
            line.clear();
            if ((int)lines.size() >= maxLines)
                return lines;
        }
        if (textWidth(word, size) > maxWidth) {
            while (!word.empty() && textWidth(word + "...", size) > maxWidth) {
                size_t cut = word.size() - 1;
                while (cut > 0 && ((unsigned char)word[cut] & 0xc0) == 0x80)
                    --cut;
                word.resize(cut);
            }
            word += "...";
        }
        line = line.empty() ? word : line + " " + word;
        pos = end == value.size() ? end : end + 1;
    }
    if (!line.empty() && (int)lines.size() < maxLines) {
        lines.push_back(std::move(line));
    }
    return lines;
}

static void wrappedText(int x, int y, const std::string &original, int size, int maxWidth,
                        int maxLines, SDL_Color color) {
    auto lines = buildWrappedLines(original, size, maxWidth, maxLines);
    for (size_t row = 0; row < lines.size(); ++row) {
        text(x, y + (int)row * (size + 6), lines[row], size, color);
    }
}

// Переиспользует подготовленные строки описания карточки.
static void wrappedAppDescription(int x, int y, App &app, int size, int maxWidth, int maxLines,
                                  SDL_Color color) {
    if (!app.wrappedDescReady) {
        std::string raw = app.description.empty()
                              ? (app.demo ? "Demo library" : "Description unavailable")
                              : capitalizeDescription(app.description);
        app.wrappedDesc = buildWrappedLines(raw, size, maxWidth, maxLines);
        app.wrappedDescReady = true;
    }
    for (size_t row = 0; row < app.wrappedDesc.size(); ++row) {
        text(x, y + (int)row * (size + 6), app.wrappedDesc[row], size, color);
    }
}

static void buttonIcon(int id, int x, int y, int size, Uint8 alpha = 235) {
    SDL_SetTextureColorMod(fontTex, 255, 255, 255);
    SDL_SetTextureAlphaMod(fontTex, alpha);
    SDL_Rect src = size == 18   ? SDL_Rect{id * 18, 1000, 18, 18}
                   : size == 16 ? SDL_Rect{id * 16, 972, 16, 16}
                                : SDL_Rect{id * 64, 900, 64, 64};
    SDL_Rect dst = {x, y, size, size};
    SDL_RenderCopy(renderer, fontTex, &src, &dst);
}
static void rect(int x, int y, int w, int h, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
    SDL_Rect a{x, y, w, h};
    SDL_RenderFillRect(renderer, &a);
}
static void roundRect(int x, int y, int w, int h, int r, SDL_Color c) {
    r = std::min(r, std::min(w, h) / 2);
    if (r <= 0) {
        rect(x, y, w, h, c);
        return;
    }
    rect(x + r, y, w - 2 * r, h, c);
    rect(x, y + r, r, h - 2 * r, c);
    rect(x + w - r, y + r, r, h - 2 * r, c);
    for (int j = 0; j < r; j++) {
        float dy = r - j - .5f, edge = r - std::sqrt(std::max(0.f, r * (float)r - dy * dy));
        int solid = (int)std::ceil(edge), edgePixel = (int)std::floor(edge);
        if (solid < r) {
            rect(x + solid, y + j, r - solid, 1, c);
            rect(x + w - r, y + j, r - solid, 1, c);
            rect(x + solid, y + h - 1 - j, r - solid, 1, c);
            rect(x + w - r, y + h - 1 - j, r - solid, 1, c);
        }
        float coverage = solid - edge;
        if (coverage > 0.f && edgePixel < r) {
            SDL_Color aa = c;
            aa.a = (Uint8)std::round(c.a * coverage);
            rect(x + edgePixel, y + j, 1, 1, aa);
            rect(x + w - 1 - edgePixel, y + j, 1, 1, aa);
            rect(x + edgePixel, y + h - 1 - j, 1, 1, aa);
            rect(x + w - 1 - edgePixel, y + h - 1 - j, 1, 1, aa);
        }
    }
}

enum MarkdownStyle { mdBold = 1, mdItalic = 2, mdCode = 4, mdLink = 8, mdStrike = 16 };
struct MarkdownRun {
    std::string value;
    int style = 0;
};
struct MarkdownLine {
    std::vector<MarkdownRun> runs;
    int size = 17, indent = 0, height = 24;
};

// Разбирает встроенное форматирование Markdown.
static void markdownInline(const std::string &value, int style, std::vector<MarkdownRun> &out,
                           int depth = 0) {
    if (depth > 8) {
        if (!value.empty())
            out.push_back({value, style});
        return;
    }
    std::string plain;
    auto flush = [&]() {
        if (!plain.empty()) {
            out.push_back({plain, style});
            plain.clear();
        }
    };
    for (size_t i = 0; i < value.size();) {
        if (value[i] == '\\' && i + 1 < value.size() &&
            std::strchr("\\*_~\x60[]()#!", value[i + 1])) {
            plain += value[i + 1];
            i += 2;
            continue;
        }
        size_t labelStart = i + (value[i] == '!' ? 2 : 1);
        if ((value[i] == '[' || (value[i] == '!' && i + 1 < value.size() && value[i + 1] == '[')) &&
            labelStart <= value.size()) {
            size_t close = value.find("](", labelStart),
                   end = close == std::string::npos ? close : value.find(')', close + 2);
            if (end != std::string::npos) {
                flush();
                markdownInline(value.substr(labelStart, close - labelStart), style | mdLink, out,
                               depth + 1);
                i = end + 1;
                continue;
            }
        }
        const char *markers[] = {"***", "___", "**", "__", "~~", "\x60", "*", "_"};
        const int flags[] = {mdBold | mdItalic, mdBold | mdItalic, mdBold, mdBold, mdStrike, mdCode,
                             mdItalic,          mdItalic};
        bool matched = false;
        for (size_t m = 0; m < sizeof(markers) / sizeof(markers[0]); ++m) {
            size_t n = std::strlen(markers[m]);
            if (value.compare(i, n, markers[m]) != 0)
                continue;
            if (markers[m][0] == '_' && i > 0 && std::isalnum((unsigned char)value[i - 1]))
                continue;
            size_t end = value.find(markers[m], i + n);
            if (end == std::string::npos || end == i + n)
                continue;
            flush();
            std::string inner = value.substr(i + n, end - i - n);
            if (flags[m] == mdCode)
                out.push_back({inner, style | mdCode});
            else
                markdownInline(inner, style | flags[m], out, depth + 1);
            i = end + n;
            matched = true;
            break;
        }
        if (matched)
            continue;
        plain += value[i++];
    }
    flush();
}

// Готовит строки Markdown для отрисовки с переносами.
static std::vector<MarkdownLine> markdownLayout(const std::string &source, int baseSize,
                                                int width) {
    std::vector<MarkdownLine> result;
    bool fenced = false;
    size_t start = 0;
    while (start <= source.size()) {
        size_t end = source.find('\n', start);
        if (end == std::string::npos)
            end = source.size();
        std::string row = source.substr(start, end - start);
        if (!row.empty() && row.back() == '\r')
            row.pop_back();
        size_t lead = 0;
        while (lead < row.size() && row[lead] == ' ')
            ++lead;
        std::string line = row.substr(lead);
        if (line.rfind("\x60\x60\x60", 0) == 0 || line.rfind("~~~", 0) == 0) {
            fenced = !fenced;
        } else if (line.empty()) {
            if (!result.empty())
                result.push_back({{}, baseSize, 0, std::max(8, baseSize / 2)});
        } else {
            int size = baseSize, style = fenced ? mdCode : 0, indent = 0;
            std::string prefix;
            if (!fenced) {
                size_t hashes = 0;
                while (hashes < line.size() && line[hashes] == '#')
                    ++hashes;
                if (hashes > 0 && hashes <= 6 && hashes < line.size() && line[hashes] == ' ') {
                    size = baseSize + std::max(1, 7 - (int)hashes);
                    style |= mdBold;
                    line.erase(0, hashes + 1);
                } else if (line[0] == '>') {
                    indent = 14;
                    style |= mdItalic;
                    while (!line.empty() && line[0] == '>') {
                        line.erase(0, 1);
                        if (!line.empty() && line[0] == ' ')
                            line.erase(0, 1);
                    }
                } else if (line.size() > 2 &&
                           (line[0] == '-' || line[0] == '*' || line[0] == '+') && line[1] == ' ') {
                    indent = std::min(48, 12 + (int)lead * 3);
                    prefix = "– ";
                    line.erase(0, 2);
                } else {
                    size_t n = 0;
                    while (n < line.size() && std::isdigit((unsigned char)line[n]))
                        ++n;
                    if (n && n + 1 < line.size() && (line[n] == '.' || line[n] == ')') &&
                        line[n + 1] == ' ') {
                        indent = std::min(48, 12 + (int)lead * 3);
                        prefix = line.substr(0, n) + ". ";
                        line.erase(0, n + 2);
                    }
                }
            }
            std::vector<MarkdownRun> runs;
            if (!prefix.empty())
                runs.push_back({prefix, style});
            if (fenced)
                runs.push_back({line, style});
            else
                markdownInline(line, style, runs);
            MarkdownLine current;
            current.size = size;
            current.height = size + 7;
            current.indent = indent;
            int used = 0, limit = std::max(30, width - indent);
            auto finish = [&]() {
                result.push_back(std::move(current));
                current = MarkdownLine{};
                current.size = size;
                current.height = size + 7;
                current.indent = indent;
                used = 0;
            };
            for (const auto &run : runs) {
                size_t pos = 0;
                while (pos < run.value.size()) {
                    bool space = std::isspace((unsigned char)run.value[pos]);
                    size_t stop = pos + 1;
                    while (stop < run.value.size() &&
                           !!std::isspace((unsigned char)run.value[stop]) == space)
                        ++stop;
                    std::string word = run.value.substr(pos, stop - pos);
                    pos = stop;
                    if (space) {
                        if (!used)
                            continue;
                        word = " ";
                    }
                    int w = textWidth(word, size);
                    if (!space && used && used + w > limit) {
                        while (!current.runs.empty() && current.runs.back().value == " ") {
                            used -= textWidth(" ", size);
                            current.runs.pop_back();
                        }
                        finish();
                    }
                    if (space && used + w > limit) {
                        finish();
                        continue;
                    }
                    if (!space &&
                        w > limit) { // Переносим длинные строки по границам символов UTF-8.
                        const char *p = word.c_str();
                        std::string piece;
                        while (*p) {
                            const char *before = p;
                            nextChar(p);
                            std::string ch(before, p);
                            if (!piece.empty() && textWidth(piece + ch, size) > limit - used) {
                                current.runs.push_back({piece, run.style});
                                finish();
                                piece.clear();
                            }
                            piece += ch;
                        }
                        if (!piece.empty()) {
                            used += textWidth(piece, size);
                            current.runs.push_back({piece, run.style});
                        }
                        continue;
                    }
                    current.runs.push_back({word, run.style});
                    used += w;
                }
            }
            if (!current.runs.empty())
                finish();
        }
        if (end == source.size())
            break;
        start = end + 1;
    }
    while (!result.empty() && result.back().runs.empty())
        result.pop_back();
    return result;
}

static int markdownLineHeight(const std::vector<MarkdownLine> &lines) {
    int h = 0;
    for (const auto &line : lines)
        h += line.height;
    return h;
}
// Рисует строку из фрагментов с разным форматированием.
static void drawMarkdownLine(int x, int y, const MarkdownLine &line, SDL_Color color) {
    x += line.indent;
    for (const auto &run : line.runs) {
        int w = textWidth(run.value, line.size);
        SDL_Color ink = (run.style & mdLink) ? SDL_Color{115, 173, 255, color.a} : color;
        if (run.style & mdCode)
            roundRect(x - 1, y + 2, w + 2, line.size + 3, 3, {0, 0, 0, 95});
        if (run.style & mdItalic) {
            SDL_SetTextureColorMod(fontTex, ink.r, ink.g, ink.b);
            SDL_SetTextureAlphaMod(fontTex, ink.a);
            const char *p = run.value.c_str();
            int dx = x, sz = line.size, sw = sz * 64 / 58, sh = sz * 80 / 58;
            while (*p) {
                int g = glyph(nextChar(p)), sx = (g % 16) * 64,
                    sy = (g / 16) * 80 + ((run.style & mdBold) ? 1120 : 0);
                for (int band = 0; band < 4; ++band) {
                    int a = band * 20, b = (band + 1) * 20;
                    SDL_Rect src{sx, sy + a, 64, b - a},
                        dst{dx + (3 - band) * std::max(1, sz / 12), y + a * sh / 80, sw,
                            (b * sh / 80) - (a * sh / 80)};
                    SDL_RenderCopy(renderer, fontTex, &src, &dst);
                }
                dx += (int)std::round(FONT_ADV[g] * sz / 58.f);
            }
        } else
            text(x, y, run.value, line.size, ink, (run.style & mdBold) != 0);
        if (run.style & mdLink)
            rect(x, y + line.size + 3, w, 1, ink);
        if (run.style & mdStrike)
            rect(x, y + line.size / 2 + 3, w, 1, ink);
        x += w;
    }
}

// Маскирует углы области при отрисовке.
static void maskRoundedCorners(int x, int y, int w, int h, int r, SDL_Color cornerBg) {
    r = std::min(r, std::min(w, h) / 2);
    if (r <= 0)
        return;
    for (int j = 0; j < r; j++) {
        float dy = r - j - .5f;
        float edge = r - std::sqrt(std::max(0.f, r * (float)r - dy * dy));
        int solid = (int)std::floor(edge);
        if (solid > 0) {
            rect(x, y + j, solid, 1, cornerBg);
            rect(x + w - solid, y + j, solid, 1, cornerBg);
            rect(x, y + h - 1 - j, solid, 1, cornerBg);
            rect(x + w - solid, y + h - 1 - j, solid, 1, cornerBg);
        }
        float outside = edge - solid;
        if (outside > 0.f && solid < r) {
            SDL_Color aa = cornerBg;
            aa.a = (Uint8)std::round(255.f * outside);
            rect(x + solid, y + j, 1, 1, aa);
            rect(x + w - 1 - solid, y + j, 1, 1, aa);
            rect(x + solid, y + h - 1 - j, 1, 1, aa);
            rect(x + w - 1 - solid, y + h - 1 - j, 1, 1, aa);
        }
    }
}

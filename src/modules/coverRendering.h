#pragma once

// Загрузка и отрисовка обложек приложений.

static SDL_Color color(uint32_t h) {
    return {(Uint8)(40 + (h & 63)), (Uint8)(60 + ((h >> 8) & 63)), (Uint8)(78 + ((h >> 16) & 63)),
            255};
}
static std::string artPath(const App &a, const char *type) {
#ifdef __vita__
    return std::string(HORIZON_DATA_DIR "/") + type + "/" + a.id + ".raw";
#else
    return std::string("assets/") + type + "/" + a.id + ".raw";
#endif
}

static constexpr uint32_t rawCoverMagic = 0x35363552u;
struct RawCoverHeader {
    uint32_t magic;
    uint16_t w;
    uint16_t h;
};

static bool fileExistsFast(const std::string &path) {
#ifdef __vita__
    SceIoStat st{};
    return sceIoGetstat(path.c_str(), &st) >= 0 && st.st_size >= (SceOff)sizeof(RawCoverHeader);
#else
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && st.st_size >= (off_t)sizeof(RawCoverHeader);
#endif
}

// Проверяет заголовок и размеры сырой обложки перед чтением пикселей.
static SDL_Surface *loadRawCoverSurface(const std::string &path, int expectedSize) {
    const size_t pixelBytes = (size_t)expectedSize * (size_t)expectedSize * 2u;
    SDL_Surface *surf =
        SDL_CreateRGBSurfaceWithFormat(0, expectedSize, expectedSize, 16, SDL_PIXELFORMAT_RGB565);
    if (!surf)
        return nullptr;

    RawCoverHeader hdr{};
    bool ok = false;

#ifdef __vita__
    SceUID fd = sceIoOpen(path.c_str(), SCE_O_RDONLY, 0);
    if (fd >= 0) {
        if (sceIoRead(fd, &hdr, sizeof(hdr)) == (int)sizeof(hdr) && hdr.magic == rawCoverMagic &&
            hdr.w == expectedSize && hdr.h == expectedSize) {
            if (surf->pitch == expectedSize * 2) {
                ok = sceIoRead(fd, surf->pixels, (SceSize)pixelBytes) == (int)pixelBytes;
            } else {
                ok = true;
                for (int y = 0; y < expectedSize; ++y) {
                    if (sceIoRead(fd, (uint8_t *)surf->pixels + y * surf->pitch,
                                  (SceSize)(expectedSize * 2)) != expectedSize * 2) {
                        ok = false;
                        break;
                    }
                }
            }
        }
        sceIoClose(fd);
    }
#else
    FILE *f = std::fopen(path.c_str(), "rb");
    if (f) {
        if (std::fread(&hdr, 1, sizeof(hdr), f) == sizeof(hdr) && hdr.magic == rawCoverMagic &&
            hdr.w == expectedSize && hdr.h == expectedSize) {
            if (surf->pitch == expectedSize * 2) {
                ok = std::fread(surf->pixels, 1, pixelBytes, f) == pixelBytes;
            } else {
                ok = true;
                for (int y = 0; y < expectedSize; ++y) {
                    if (std::fread((uint8_t *)surf->pixels + y * surf->pitch, 1,
                                   (size_t)(expectedSize * 2), f) != (size_t)(expectedSize * 2)) {
                        ok = false;
                        break;
                    }
                }
            }
        }
        std::fclose(f);
    }
#endif

    if (!ok) {
        SDL_FreeSurface(surf);
        return nullptr;
    }
    return surf;
}

// Сохраняет подготовленные пиксели в компактный дисковый кеш.
static bool saveRawCoverSurface(const std::string &path, SDL_Surface *surf) {
    if (!surf || surf->w <= 0 || surf->h <= 0)
        return false;
    std::string tmp = path + ".tmp";
    RawCoverHeader hdr{rawCoverMagic, (uint16_t)surf->w, (uint16_t)surf->h};
    const size_t rowBytes = (size_t)surf->w * 2u;
    bool ok = false;

    if (SDL_MUSTLOCK(surf))
        SDL_LockSurface(surf);
#ifdef __vita__
    SceUID fd = sceIoOpen(tmp.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd >= 0) {
        if (sceIoWrite(fd, &hdr, sizeof(hdr)) == (int)sizeof(hdr)) {
            ok = true;
            for (int y = 0; y < surf->h; ++y) {
                const void *row = (const uint8_t *)surf->pixels + y * surf->pitch;
                if (sceIoWrite(fd, row, (SceSize)rowBytes) != (int)rowBytes) {
                    ok = false;
                    break;
                }
            }
        }
        sceIoClose(fd);
    }
#else
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (f) {
        if (std::fwrite(&hdr, 1, sizeof(hdr), f) == sizeof(hdr)) {
            ok = true;
            for (int y = 0; y < surf->h; ++y) {
                const void *row = (const uint8_t *)surf->pixels + y * surf->pitch;
                if (std::fwrite(row, 1, rowBytes, f) != rowBytes) {
                    ok = false;
                    break;
                }
            }
        }
        std::fclose(f);
    }
#endif
    if (SDL_MUSTLOCK(surf))
        SDL_UnlockSurface(surf);

    if (!ok) {
        std::remove(tmp.c_str());
        return false;
    }
    return replaceWithBackup(path, tmp);
}

// Масштабирует изображение и формирует прозрачные скругленные углы.
static SDL_Surface *makeRoundedSurface(SDL_Surface *source, int targetSize) {
    if (!source)
        return nullptr;
    SDL_Surface *converted = SDL_ConvertSurfaceFormat(source, SDL_PIXELFORMAT_RGBA32, 0);
    if (!converted)
        return nullptr;

    SDL_Surface *surface = converted;
    if (targetSize > 0 && (converted->w != targetSize || converted->h != targetSize)) {
        surface =
            SDL_CreateRGBSurfaceWithFormat(0, targetSize, targetSize, 32, SDL_PIXELFORMAT_RGBA32);
        if (surface) {
            SDL_BlitScaled(converted, nullptr, surface, nullptr);
            SDL_FreeSurface(converted);
        } else {
            surface = converted;
        }
    }

    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    const float rx = surface->w * 4.f / cardSize, ry = surface->h * 4.f / cardSize;
    for (int y = 0; y < surface->h; y++) {
        auto *row = (uint8_t *)surface->pixels + y * surface->pitch;
        for (int x = 0; x < surface->w; x++) {
            float dx = std::max(0.f, rx - std::min(x + .5f, surface->w - x - .5f));
            float dy = std::max(0.f, ry - std::min(y + .5f, surface->h - y - .5f));
            if (dx > 0.f && dy > 0.f) {
                float distance = std::sqrt((dx / rx) * (dx / rx) + (dy / ry) * (dy / ry));
                float coverage =
                    std::max(0.f, std::min(1.f, (1.f - distance) * std::min(rx, ry) + .5f));
                row[x * 4 + 3] = (uint8_t)std::round(row[x * 4 + 3] * coverage);
            }
        }
    }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    return surface;
}

// Преобразует изображение в RGB565 с дизерингом для компактного кеша.
static SDL_Surface *makeRgb565DitheredSurface(SDL_Surface *source, int targetSize,
                                              SDL_Color bgColor) {
    PerformanceScope perfScope("cover.rgb565");
    if (!source)
        return nullptr;
    SDL_Surface *converted = SDL_ConvertSurfaceFormat(source, SDL_PIXELFORMAT_RGBA32, 0);
    if (!converted)
        return nullptr;

    SDL_Surface *scaled = converted;
    if (targetSize > 0 && (converted->w != targetSize || converted->h != targetSize)) {
        scaled =
            SDL_CreateRGBSurfaceWithFormat(0, targetSize, targetSize, 32, SDL_PIXELFORMAT_RGBA32);
        if (scaled) {
            SDL_BlitScaled(converted, nullptr, scaled, nullptr);
            SDL_FreeSurface(converted);
        } else {
            scaled = converted;
        }
    }

    const int w = scaled->w;
    const int h = scaled->h;
    SDL_Surface *out565 = SDL_CreateRGBSurfaceWithFormat(0, w, h, 16, SDL_PIXELFORMAT_RGB565);
    if (!out565) {
        SDL_FreeSurface(scaled);
        return nullptr;
    }

    if (SDL_MUSTLOCK(scaled))
        SDL_LockSurface(scaled);
    if (SDL_MUSTLOCK(out565))
        SDL_LockSurface(out565);

    std::vector<float> errRow0((size_t)(w + 2) * 3, 0.f);
    std::vector<float> errRow1((size_t)(w + 2) * 3, 0.f);

    auto clamp255 = [](float v) -> float { return v < 0.f ? 0.f : (v > 255.f ? 255.f : v); };

    for (int y = 0; y < h; y++) {
        const auto *srcRow = (const uint8_t *)scaled->pixels + y * scaled->pitch;
        auto *dstRow = (uint16_t *)((uint8_t *)out565->pixels + y * out565->pitch);
        std::fill(errRow1.begin(), errRow1.end(), 0.f);

        for (int x = 0; x < w; x++) {
            const uint8_t *px = srcRow + x * 4;
            float a = px[3] * (1.f / 255.f);
            size_t eIdx = (size_t)(x + 1) * 3;

            float oldR = clamp255(px[0] * a + bgColor.r * (1.f - a) + errRow0[eIdx + 0]);
            float oldG = clamp255(px[1] * a + bgColor.g * (1.f - a) + errRow0[eIdx + 1]);
            float oldB = clamp255(px[2] * a + bgColor.b * (1.f - a) + errRow0[eIdx + 2]);

            uint8_t r5 = (uint8_t)(oldR * (31.f / 255.f) + 0.5f);
            uint8_t g6 = (uint8_t)(oldG * (63.f / 255.f) + 0.5f);
            uint8_t b5 = (uint8_t)(oldB * (31.f / 255.f) + 0.5f);

            dstRow[x] = (uint16_t)((r5 << 11) | (g6 << 5) | b5);

            float errR = oldR - (r5 * (255.f / 31.f));
            float errG = oldG - (g6 * (255.f / 63.f));
            float errB = oldB - (b5 * (255.f / 31.f));

            errRow0[eIdx + 3] += errR * (7.f / 16.f);
            errRow0[eIdx + 4] += errG * (7.f / 16.f);
            errRow0[eIdx + 5] += errB * (7.f / 16.f);

            errRow1[eIdx - 3] += errR * (3.f / 16.f);
            errRow1[eIdx - 2] += errG * (3.f / 16.f);
            errRow1[eIdx - 1] += errB * (3.f / 16.f);

            errRow1[eIdx + 0] += errR * (5.f / 16.f);
            errRow1[eIdx + 1] += errG * (5.f / 16.f);
            errRow1[eIdx + 2] += errB * (5.f / 16.f);

            errRow1[eIdx + 3] += errR * (1.f / 16.f);
            errRow1[eIdx + 4] += errG * (1.f / 16.f);
            errRow1[eIdx + 5] += errB * (1.f / 16.f);
        }
        errRow0.swap(errRow1);
    }

    if (SDL_MUSTLOCK(out565))
        SDL_UnlockSurface(out565);
    if (SDL_MUSTLOCK(scaled))
        SDL_UnlockSurface(scaled);
    SDL_FreeSurface(scaled);
    return out565;
}

// Создает SDL-текстуру из подготовленной поверхности.
static SDL_Texture *imageTexture(SDL_Surface *source, bool rounded) {
    if (!source)
        return nullptr;
    SDL_Surface *surface = rounded ? makeRoundedSurface(source, 0)
                                   : SDL_ConvertSurfaceFormat(source, SDL_PIXELFORMAT_RGBA32, 0);
    if (!surface)
        return nullptr;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}

static SDL_Texture *pngTexture(const std::string &path, bool rounded = false) {
    int w = 0, h = 0, n = 0;
    if (!stbi_info(path.c_str(), &w, &h, &n) || w <= 0 || h <= 0 || (int64_t)w * h > 4096 * 4096)
        return nullptr;
    stbi_uc *pixels = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!pixels)
        return nullptr;
    SDL_Surface *surface =
        SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    SDL_Texture *texture = imageTexture(surface, rounded);
    if (surface)
        SDL_FreeSurface(surface);
    stbi_image_free(pixels);
    return texture;
}

static SDL_Texture *storeTextureFromRgba(const std::vector<Uint8> &rgba, int w, int h) {
    if (rgba.size() != (size_t)w * h * 4)
        return nullptr;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormatFrom((void *)rgba.data(), w, h, 32, w * 4,
                                                              SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}

// Создает плавное затемнение нижней части карточки магазина.
static SDL_Texture *createStoreFadeTexture() {
    SDL_Surface *surface =
        SDL_CreateRGBSurfaceWithFormat(0, storeCardW, storeCardFadeH, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < storeCardFadeH; y++) {
        float t = (float)(y + 1) / storeCardFadeH;
        Uint8 alpha = (Uint8)std::round(255.f * std::pow(t, .75f));
        auto *row = (Uint8 *)surface->pixels + y * surface->pitch;
        int cardY = storeCardH - storeCardFadeH + y;
        for (int x = 0; x < storeCardW; x++) {
            float dx = std::max(0.f, storeCardRadius - std::min(x + .5f, storeCardW - x - .5f));
            float dy =
                std::max(0.f, storeCardRadius - std::min(cardY + .5f, storeCardH - cardY - .5f));
            float coverage = 1.f;
            if (dx > 0 && dy > 0) {
                float d = std::sqrt((dx / storeCardRadius) * (dx / storeCardRadius) +
                                    (dy / storeCardRadius) * (dy / storeCardRadius));
                coverage = std::max(0.f, std::min(1.f, (1.f - d) * storeCardRadius + .5f));
            }
            int i = x * 4;
            row[i] = row[i + 1] = row[i + 2] = 0;
            row[i + 3] = (Uint8)std::round(alpha * coverage);
        }
    }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}
// Создает градиент под нижней панелью управления.
static SDL_Texture *createStoreFooterFadeTexture() {
    SDL_Surface *surface =
        SDL_CreateRGBSurfaceWithFormat(0, 1, storeFooterFadeH, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < storeFooterFadeH; y++) {
        auto *p = (Uint8 *)surface->pixels + y * surface->pitch;
        p[0] = p[1] = p[2] = 0;
        float t = (float)(y + 1) / storeFooterFadeH;
        p[3] = (Uint8)std::round(255.f * std::pow(t, .75f));
    }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}
// Генерирует фон перехода в магазин программно.
static SDL_Texture *createStoreIntroGradient() {
    constexpr int size = 256;
    SDL_Surface *surface =
        SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < size; y++) {
        auto *row = (Uint8 *)surface->pixels + y * surface->pitch;
        float v = (float)y / (size - 1);
        for (int x = 0; x < size; x++) {
            float u = (float)x / (size - 1);
            float dx = (u - .5f) / .50f, dy = (v - .18f) / .62f;
            float glow = std::exp(-2.05f * (dx * dx + dy * dy));
            float r = 2.f + 4.f * glow, g = 10.f + 31.f * (1.f - v) + 65.f * glow,
                  b = 49.f + 35.f * (1.f - v) + 121.f * glow;
            row[x * 4] = (Uint8)std::min(255.f, r);
            row[x * 4 + 1] = (Uint8)std::min(255.f, g);
            row[x * 4 + 2] = (Uint8)std::min(255.f, b);
            row[x * 4 + 3] = 255;
        }
    }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}

// Выделяем белый знак Horizon из плитки магазина. Альфа-канал
// вычисляем по красному каналу, сохраняя сглаженные края.
static SDL_Texture *createStoreIntroLogo(const std::string &path) {
    int w = 0, h = 0, n = 0;
    if (!stbi_info(path.c_str(), &w, &h, &n) || w <= 0 || h <= 0 || (int64_t)w * h > 4096 * 4096)
        return nullptr;
    stbi_uc *src = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!src)
        return nullptr;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface) {
        stbi_image_free(src);
        return nullptr;
    }
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < h; y++) {
        auto *row = (Uint8 *)surface->pixels + y * surface->pitch;
        for (int x = 0; x < w; x++) {
            const stbi_uc *p = src + ((size_t)y * w + x) * 4;
            int backgroundRed = 3;
            int alpha = std::max(
                0, std::min(255, ((int)p[0] - backgroundRed) * 255 / (255 - backgroundRed)));
            int i = x * 4;
            row[i] = row[i + 1] = row[i + 2] = 255;
            row[i + 3] = (Uint8)alpha;
        }
    }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    stbi_image_free(src);
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}

static SDL_Surface *loadPngSurfaceRgb565(const std::string &pngPath, int targetSize,
                                         SDL_Color bgColor) {
    int w = 0, h = 0, n = 0;
    if (!stbi_info(pngPath.c_str(), &w, &h, &n) || w <= 0 || h <= 0 || (int64_t)w * h > 4096 * 4096)
        return nullptr;
    stbi_uc *pixels = stbi_load(pngPath.c_str(), &w, &h, &n, 4);
    if (!pixels)
        return nullptr;
    SDL_Surface *raw =
        SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    SDL_Surface *out565 = makeRgb565DitheredSurface(raw, targetSize, bgColor);
    if (raw)
        SDL_FreeSurface(raw);
    stbi_image_free(pixels);
    return out565;
}
static SDL_Surface *loadPngMemoryRgb565(const std::vector<uint8_t> &png, int targetSize,
                                        SDL_Color bgColor) {
    if (png.empty() || png.size() > INT_MAX)
        return nullptr;
    int w = 0, h = 0, n = 0;
    const stbi_uc *data = png.data();
    int size = (int)png.size();
    if (!stbi_info_from_memory(data, size, &w, &h, &n) || w <= 0 || h <= 0 ||
        (int64_t)w * h > 4096 * 4096)
        return nullptr;
    stbi_uc *pixels = stbi_load_from_memory(data, size, &w, &h, &n, 4);
    if (!pixels)
        return nullptr;
    SDL_Surface *raw =
        SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    SDL_Surface *out = makeRgb565DitheredSurface(raw, targetSize, bgColor);
    if (raw)
        SDL_FreeSurface(raw);
    stbi_image_free(pixels);
    return out;
}

// Выбирает доступный источник обложки и декодирует его.
// Папка с картинками пользователя: <Title ID>.png или .jpg.
// Лежит отдельно от данных Horizon, чтобы полный сброс ее не удалял.
#ifdef __vita__
static const char *const userCoversDirectory = "ux0:data/HorizonCovers";
#else
static const char *const userCoversDirectory = "my_covers";
#endif
// Возвращает путь к картинке пользователя или пустую строку.
// Размер и дата файла в stamp показывают, что картинку заменили.
static std::string customCoverPath(const App &app, std::string *stamp = nullptr) {
    const std::string &id = app.isVpk ? app.packageTitleId : app.id;
    if (id.empty())
        return "";
    for (const char *ext : {".png", ".jpg", ".jpeg"}) {
        const std::string path = std::string(userCoversDirectory) + "/" + id + ext;
#ifdef __vita__
        SceIoStat st{};
        if (sceIoGetstat(path.c_str(), &st) < 0 || SCE_S_ISDIR(st.st_mode))
            continue;
        const SceDateTime &t = st.st_mtime;
        char date[48];
        std::snprintf(date, sizeof date, "%d-%d-%d-%d-%d-%d", t.year, t.month, t.day, t.hour,
                      t.minute, t.second);
        const std::string changed = date;
#else
        struct stat st{};
        if (stat(path.c_str(), &st) != 0 || S_ISDIR(st.st_mode))
            continue;
        const std::string changed = std::to_string((long long)st.st_mtime);
#endif
        if (stamp)
            *stamp = std::string(ext) + " " + std::to_string((long long)st.st_size) + " " + changed;
        return path;
    }
    return "";
}
static SDL_Surface *storeIconSurface(std::vector<Uint8> &rgba, int size, const std::string &titleId);
// Загружает картинку пользователя: обрезает до квадрата по центру и уменьшает.
// Готовый результат хранится в кеше, чтобы не разбирать большой файл при каждом показе.
static SDL_Surface *loadCustomCover(const App &app) {
    std::string stamp;
    const std::string path = customCoverPath(app, &stamp);
    if (path.empty())
        return nullptr;
    const std::string cache = artPath(app, "custom_covers"), stampPath = cache + ".src";
    std::string cachedStamp;
    std::ifstream stampFile(stampPath);
    if (std::getline(stampFile, cachedStamp) && cachedStamp == stamp)
        if (SDL_Surface *cached = loadRawCoverSurface(cache, cardSize))
            return cached;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const auto size = f ? (int64_t)f.tellg() : 0;
    if (size <= 0 || size > 16 * 1024 * 1024)
        return nullptr;
    std::string body((size_t)size, '\0');
    f.seekg(0);
    std::vector<Uint8> rgba;
    if (!f.read(&body[0], size) || !decodeStoreImageBody(body, rgba, cardSize, cardSize, 0))
        return nullptr;
    SDL_Surface *surface = storeIconSurface(rgba, cardSize, app.id);
    // Пометку пишем после кеша: прерванная запись не оставит старую картинку с новой пометкой.
    std::remove(stampPath.c_str());
    if (surface && saveRawCoverSurface(cache, surface))
        std::ofstream(stampPath, std::ios::trunc) << stamp << '\n';
    return surface;
}
static SDL_Surface *decodeCoverSurface(const App &app) {
    PerformanceScope perfScope("cover.decode");
    // Картинка из папки пользователя важнее остальных.
    if (SDL_Surface *custom = loadCustomCover(app))
        return custom;
    SDL_Color c = color(app.accent);
    SDL_Color cardBg{(Uint8)(c.r / 2), (Uint8)(c.g / 2), (Uint8)(c.b / 2), 255};

    if (app.id == storeId) {
#ifdef __vita__
        if (auto *s = loadPngSurfaceRgb565("app0:assets/horizon-store-icon.png", cardSize, cardBg))
            return s;
#else
        if (auto *s = loadPngSurfaceRgb565("assets/horizon-store-icon.png", cardSize, cardBg))
            return s;
#endif
    }

    std::string cachePath = artPath(app, "covers");
    if (app.id != pkgjId)
        if (SDL_Surface *cached = loadRawCoverSurface(cachePath, cardSize)) {
            return cached;
        }
    if (app.demo)
        return nullptr;

    SDL_Surface *out565 = nullptr;
#ifdef __vita__
    if (app.isVpk) {
        std::vector<uint8_t> png;
        if (!zipReadEntry(app.packagePath, "sce_sys/icon0.png", png))
            zipReadEntry(app.packagePath, "icon0.png", png);
        out565 = loadPngMemoryRgb565(png, cardSize, cardBg);
    }
#endif
    if (!out565 && !app.isVpk && !app.imageRoot.empty()) {
        out565 = loadPngSurfaceRgb565(app.imageRoot + "icon0.png", cardSize, cardBg);
    }
#ifdef __vita__
    // У системного appmeta может не быть icon0, хотя иконка есть в установленном пакете.
    if (!out565 && !app.isVpk)
        out565 = loadPngSurfaceRgb565("ux0:app/" + app.id + "/sce_sys/icon0.png", cardSize, cardBg);
    if (!out565 && !app.isVpk)
        out565 = loadPngSurfaceRgb565("ur0:appmeta/" + app.id + "/icon0.png", cardSize, cardBg);
#endif
    if (out565 && !cachePath.empty()) {
        saveRawCoverSurface(cachePath, out565);
    }
    return out565;
}

// Переносит иконку пакета в кеш установленного приложения.
static bool cacheVpkIconForInstalledApp(const App &package) {
    if (!package.isVpk || !validId(package.packageTitleId))
        return false;
    App installed = package;
    installed.id = package.packageTitleId;
    installed.isVpk = false;
    SDL_Color c = color(hashstr(installed.id));
    SDL_Color bg{(Uint8)(c.r / 2), (Uint8)(c.g / 2), (Uint8)(c.b / 2), 255};
    SDL_Surface *icon = nullptr;
#ifdef __vita__
    const std::string appDir = "ux0:app/" + installed.id;
    icon = loadPngSurfaceRgb565(appDir + "/sce_sys/icon0.png", cardSize, bg);
    if (!icon)
        icon = loadPngSurfaceRgb565("ur0:appmeta/" + installed.id + "/icon0.png", cardSize, bg);
#endif
    if (!icon && !package.packagePath.empty()) {
        std::vector<uint8_t> png;
        if (!zipReadEntry(package.packagePath, "sce_sys/icon0.png", png))
            zipReadEntry(package.packagePath, "icon0.png", png);
        icon = loadPngMemoryRgb565(png, cardSize, bg);
    }
    if (!icon) {
        startupMark("install.icon.decode_failed", installed.id.c_str());
        return false;
    }
    bool saved = saveRawCoverSurface(artPath(installed, "covers"), icon);
    SDL_FreeSurface(icon);
    startupMark(saved ? "install.icon.cached" : "install.icon.save_failed", installed.id.c_str());
    return saved;
}
// Переводит иконку магазина в формат обложки приложения.
static SDL_Surface *storeIconSurface(std::vector<Uint8> &rgba, int size, const std::string &titleId) {
    SDL_Surface *raw = SDL_CreateRGBSurfaceWithFormatFrom(rgba.data(), size, size, 32, size * 4,
                                                          SDL_PIXELFORMAT_RGBA32);
    SDL_Color c = color(hashstr(titleId));
    SDL_Color bg{(Uint8)(c.r / 2), (Uint8)(c.g / 2), (Uint8)(c.b / 2), 255};
    SDL_Surface *icon = makeRgb565DitheredSurface(raw, cardSize, bg);
    if (raw)
        SDL_FreeSurface(raw);
    return icon;
}
// Сохраняет иконку магазина как обложку приложения с указанным ID.
// Возвращает false, если на диске нет ни чёткой, ни маленькой иконки.
static bool cacheStoreIconAsCover(const std::string &id, const StoreRelease &release,
                                  const std::string &directory) {
    if (!validId(id) || release.icon.empty())
        return false;
    std::vector<Uint8> rgba;
    int size = cardSize;
    if (!loadStoreCardCache(storeCoverCachePath(directory, release), rgba, size, size)) {
        size = storeTitleIconSize;
        if (!loadStoreCardCache(storeIconCachePath(directory, release), rgba, size, size))
            return false;
    }
    SDL_Surface *icon = storeIconSurface(rgba, size, release.id);
    if (!icon)
        return false;
    App card;
    card.id = id;
    bool saved = saveRawCoverSurface(artPath(card, "covers"), icon);
    SDL_FreeSurface(icon);
    return saved;
}

// Подготавливает дисковый кеш без создания SDL-текстуры.
static void prewarmCoverOnDisk(const App &app) {
    if (app.demo || app.id == storeId)
        return;
    std::string cachePath = artPath(app, "covers");
    if (cachePath.empty() || fileExistsFast(cachePath))
        return;
#ifdef __vita__
    if (app.isVpk) {
        if (SDL_Surface *s = decodeCoverSurface(app))
            SDL_FreeSurface(s);
        return;
    }
#endif

    SDL_Color c = color(app.accent);
    SDL_Color cardBg{(Uint8)(c.r / 2), (Uint8)(c.g / 2), (Uint8)(c.b / 2), 255};
    SDL_Surface *out565 = nullptr;
#ifdef __vita__
    out565 = loadPngSurfaceRgb565("ux0:app/" + app.id + "/sce_sys/icon0.png", cardSize, cardBg);
    if (!out565)
        out565 = loadPngSurfaceRgb565("ur0:appmeta/" + app.id + "/icon0.png", cardSize, cardBg);
#endif
    if (!out565 && !app.imageRoot.empty()) {
        out565 = loadPngSurfaceRgb565(app.imageRoot + "icon0.png", cardSize, cardBg);
    }
    if (out565) {
        saveRawCoverSurface(cachePath, out565);
        SDL_FreeSurface(out565);
    }
}

// Объединяет обложки в текстурный атлас, чтобы уменьшить число переключений текстур при отрисовке.
struct CoverAtlas {
    static constexpr int atlasSize = 1024;
    static constexpr int grid = atlasSize / cardSize;
    static constexpr int slotsPerPage = grid * grid;

    struct Slot {
        int page = -1;
        SDL_Rect src{0, 0, cardSize, cardSize};
    };

    std::vector<SDL_Texture *> pages;
    std::vector<std::vector<int>> pageAppIndex;
    std::vector<Slot> appSlots;

    void init(size_t appCount) {
        clear();
        appSlots.assign(appCount, Slot{});
    }

    void clear() {
        for (auto *tex : pages)
            if (tex)
                SDL_DestroyTexture(tex);
        pages.clear();
        pageAppIndex.clear();
        appSlots.clear();
    }

    bool has(int appIndex) const {
        return appIndex >= 0 && appIndex < (int)appSlots.size() && appSlots[appIndex].page >= 0;
    }

    // Освобождает место обложки, чтобы заменить ее другой.
    void drop(int appIndex) {
        if (!has(appIndex))
            return;
        for (int &occupant : pageAppIndex[appSlots[appIndex].page])
            if (occupant == appIndex)
                occupant = -1;
        appSlots[appIndex] = Slot{};
    }

    // Размещает подготовленную обложку в атласе, учитывая видимые карточки при выборе места.
    bool insert(int appIndex, SDL_Surface *surf565, const std::vector<int> &visible, int firstVis,
                int lastVis) {
        if (!surf565 || appIndex < 0 || appIndex >= (int)appSlots.size())
            return false;
        if (has(appIndex))
            return true;

        int targetPage = -1;
        int targetSlot = -1;

        for (size_t p = 0; p < pages.size(); ++p) {
            for (int s = 0; s < slotsPerPage; ++s) {
                if (pageAppIndex[p][s] == -1) {
                    targetPage = (int)p;
                    targetSlot = s;
                    break;
                }
            }
            if (targetPage >= 0)
                break;
        }

        if (targetPage < 0 && pages.size() < 4) {
            SDL_Texture *tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
                                                 SDL_TEXTUREACCESS_STATIC, atlasSize, atlasSize);
            if (tex) {
                SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
                targetPage = (int)pages.size();
                pages.push_back(tex);
                pageAppIndex.emplace_back(slotsPerPage, -1);
                targetSlot = 0;
            }
        }

        if (targetPage < 0) {
            // Индексы видимых карточек не обязательно отсортированы по ID.
            // Готовим список один раз вместо обхода экрана для каждого слота.
            const int visibleStart = std::min(firstVis, lastVis);
            std::vector<int> visibleIndices(visible.begin() + visibleStart,
                                            visible.begin() + lastVis);
            std::sort(visibleIndices.begin(), visibleIndices.end());
            for (size_t p = 0; p < pages.size(); ++p) {
                for (int s = 0; s < slotsPerPage; ++s) {
                    int occupant = pageAppIndex[p][s];
                    bool isVisible = std::binary_search(visibleIndices.begin(), visibleIndices.end(),
                                                        occupant);
                    if (!isVisible) {
                        if (occupant >= 0 && occupant < (int)appSlots.size())
                            appSlots[occupant] = Slot{};
                        targetPage = (int)p;
                        targetSlot = s;
                        break;
                    }
                }
                if (targetPage >= 0)
                    break;
            }
        }

        if (targetPage < 0 || targetSlot < 0)
            return false;

        SDL_Rect rect{(targetSlot % grid) * cardSize, (targetSlot / grid) * cardSize, cardSize,
                      cardSize};

        if (SDL_MUSTLOCK(surf565))
            SDL_LockSurface(surf565);
        SDL_UpdateTexture(pages[targetPage], &rect, surf565->pixels, surf565->pitch);
        if (SDL_MUSTLOCK(surf565))
            SDL_UnlockSurface(surf565);

        pageAppIndex[targetPage][targetSlot] = appIndex;
        appSlots[appIndex] = Slot{targetPage, rect};
        return true;
    }
};

// Фоновый загрузчик готовит обложки; готовые поверхности передаются в поток интерфейса.
struct CoverLoader {
    struct Job {
        int index;
        App app;
        bool prewarmOnly;
    };
    struct Result {
        int index;
        SDL_Surface *surface;
    };

    SDL_mutex *mutex = nullptr;
    SDL_cond *cond = nullptr;
    SDL_cond *idleCond = nullptr;
    SDL_Thread *thread = nullptr;
    bool stop = false;
    bool paused = false;
    bool working = false;
    bool workingPrewarm = false;
    int workingIndex = -1;
    std::set<int> foregroundWanted;
    std::vector<Job> queue;
    std::vector<Result> done;
    std::set<int> pendingIndices;

    // Рабочий поток декодирует изображения. Создание SDL-текстур остается в основном потоке.
    static int run(void *data) {
        auto *self = (CoverLoader *)data;
        bool firstForegroundDecode = true;
        for (;;) {
            SDL_LockMutex(self->mutex);
            while (!self->stop && (self->paused || self->queue.empty())) {
                if (!self->working)
                    SDL_CondBroadcast(self->idleCond);
                SDL_CondWait(self->cond, self->mutex);
            }
            if (self->stop) {
                SDL_UnlockMutex(self->mutex);
                break;
            }
            Job job = std::move(self->queue.back());
            self->queue.pop_back();
            self->working = true;
            self->workingPrewarm = job.prewarmOnly;
            self->workingIndex = job.index;
            SDL_UnlockMutex(self->mutex);

            if (job.prewarmOnly) {
                prewarmCoverOnDisk(job.app);
                SDL_LockMutex(self->mutex);
                if (self->foregroundWanted.erase(job.index)) {
                    job.prewarmOnly = false;
                    self->queue.push_back(std::move(job));
                    SDL_CondSignal(self->cond);
                } else {
                    self->pendingIndices.erase(job.index);
                }
                self->working = false;
                self->workingPrewarm = false;
                SDL_CondBroadcast(self->idleCond);
                SDL_UnlockMutex(self->mutex);
            } else {
                if (firstForegroundDecode)
                    startupMark("cover.decode.first.begin", job.app.id.c_str());
                SDL_Surface *surf = decodeCoverSurface(job.app);
                if (firstForegroundDecode) {
                    startupMark("cover.decode.first.done", job.app.id.c_str());
                    firstForegroundDecode = false;
                }
                SDL_LockMutex(self->mutex);
                self->pendingIndices.erase(job.index);
                self->working = false;
                self->workingPrewarm = false;
                if (!self->stop) {
                    self->done.push_back({job.index, surf});
                } else if (surf) {
                    SDL_FreeSurface(surf);
                }
                SDL_CondBroadcast(self->idleCond);
                SDL_UnlockMutex(self->mutex);
            }

            SDL_Event event{};
            event.type = SDL_USEREVENT;
            SDL_PushEvent(&event);
        }
        return 0;
    }

    bool start() {
        mutex = SDL_CreateMutex();
        cond = SDL_CreateCond();
        idleCond = SDL_CreateCond();
        if (!mutex || !cond || !idleCond)
            return false;
        thread = SDL_CreateThread(run, "cover-loader", this);
        return thread != nullptr;
    }

    // Приостанавливает обработку и ждет завершения текущей операции с кешем.
    void pauseAndWait() {
        if (!thread)
            return;
        SDL_LockMutex(mutex);
        paused = true;
        while (working)
            SDL_CondWait(idleCond, mutex);
        SDL_UnlockMutex(mutex);
    }

    void resume() {
        if (!thread)
            return;
        SDL_LockMutex(mutex);
        paused = false;
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
    }

    bool isBusy() {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool busy = working || !queue.empty();
        SDL_UnlockMutex(mutex);
        return busy;
    }

    // Проверяет, остались ли задания для видимых карточек.
    bool hasForegroundWork() {
        if (!mutex)
            return false;
        SDL_LockMutex(mutex);
        bool fg = (working && !workingPrewarm);
        if (!fg) {
            for (const auto &j : queue) {
                if (!j.prewarmOnly) {
                    fg = true;
                    break;
                }
            }
        }
        SDL_UnlockMutex(mutex);
        return fg;
    }

    // Добавляет обложку в очередь; предварительный прогрев имеет меньший приоритет.
    void request(int index, const App &app, bool prewarmOnly = false) {
        if (!thread)
            return;
        SDL_LockMutex(mutex);
        if (pendingIndices.count(index)) {
            if (!prewarmOnly) {
                if (working && workingPrewarm && workingIndex == index)
                    foregroundWanted.insert(index);
                // После смены категории уже ожидающая обложка получает приоритет.
                for (size_t i = 0; i < queue.size(); ++i) {
                    if (queue[i].index == index) {
                        Job prioritized = std::move(queue[i]);
                        prioritized.prewarmOnly = false;
                        queue.erase(queue.begin() + i);
                        queue.push_back(std::move(prioritized));
                        SDL_CondSignal(cond);
                        break;
                    }
                }
            }
            SDL_UnlockMutex(mutex);
            return;
        }
        if (queue.size() > 48 && prewarmOnly) {
            // Видимые карточки не вытесняем: для них интерфейс ожидает результат.
            auto old = std::find_if(queue.begin(), queue.end(),
                                    [](const Job &job) { return job.prewarmOnly; });
            if (old != queue.end()) {
                pendingIndices.erase(old->index);
                queue.erase(old);
            } else {
                SDL_UnlockMutex(mutex);
                return;
            }
        }
        pendingIndices.insert(index);
        if (prewarmOnly) {
            queue.insert(queue.begin(), {index, app, true});
        } else {
            queue.push_back({index, app, false});
        }
        SDL_CondSignal(cond);
        SDL_UnlockMutex(mutex);
    }

    std::vector<Result> takeAll() {
        std::vector<Result> out;
        if (!mutex)
            return out;
        SDL_LockMutex(mutex);
        out.swap(done);
        SDL_UnlockMutex(mutex);
        return out;
    }

    // Сбрасывает ожидающие задания и подготовленные поверхности.
    void clear() {
        if (!mutex)
            return;
        SDL_LockMutex(mutex);
        queue.clear();
        pendingIndices.clear();
        foregroundWanted.clear();
        for (auto &r : done)
            if (r.surface)
                SDL_FreeSurface(r.surface);
        done.clear();
        SDL_UnlockMutex(mutex);
    }

    // Завершает поток и освобождает ресурсы очереди.
    void close() {
        if (thread) {
            SDL_LockMutex(mutex);
            stop = true;
            paused = false;
            SDL_CondSignal(cond);
            SDL_UnlockMutex(mutex);
            SDL_WaitThread(thread, nullptr);
        }
        clear();
        if (idleCond)
            SDL_DestroyCond(idleCond);
        if (cond)
            SDL_DestroyCond(cond);
        if (mutex)
            SDL_DestroyMutex(mutex);
    }
};

// Загружает изображение профиля с запасным вариантом.
static SDL_Texture *profileAvatar(const std::string &path) {
    if (path.empty())
        return nullptr;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f)
        return nullptr;
    auto length = f.tellg();
    if (length <= 0 || length > 2 * 1024 * 1024)
        return nullptr;
    f.seekg(0);
    std::vector<unsigned char> data((size_t)length);
    if (!f.read((char *)data.data(), data.size()))
        return nullptr;
    const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    auto start = std::search(data.begin(), data.end(), std::begin(signature), std::end(signature));
    if (start == data.end())
        return nullptr;
    int w = 0, h = 0, n = 0;
    int size = (int)(data.end() - start);
    if (!stbi_info_from_memory(&*start, size, &w, &h, &n) || w <= 0 || h <= 0 || w > 1024 ||
        h > 1024)
        return nullptr;
    auto *pixels = stbi_load_from_memory(&*start, size, &w, &h, &n, 4);
    if (!pixels)
        return nullptr;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float dx = (x + .5f - w * .5f) / (w * .5f), dy = (y + .5f - h * .5f) / (h * .5f);
            float alpha = std::max(
                0.f,
                std::min(1.f, (1.f - std::sqrt(dx * dx + dy * dy)) * std::min(w, h) * .5f + .5f));
            pixels[(y * w + x) * 4 + 3] =
                (unsigned char)std::round(pixels[(y * w + x) * 4 + 3] * alpha);
        }
    SDL_Surface *surface =
        SDL_CreateRGBSurfaceWithFormatFrom(pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    SDL_Texture *texture = imageTexture(surface, false);
    if (surface)
        SDL_FreeSurface(surface);
    stbi_image_free(pixels);
    return texture;
}

static SDL_Texture *createBackgroundGlowMask() {
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, screenWidth / 4, screenHeight / 4, 32,
                                                          SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < surface->h; y++) {
        auto *row = (uint8_t *)surface->pixels + y * surface->pitch;
        for (int x = 0; x < surface->w; x++) {
            float light =
                std::max(0.f, 1.f - std::hypot((x - surface->w * .72f) / (surface->w * .83f),
                                               (y - surface->h * .30f) / (surface->h * .95f)));
            float glow = .17f + .42f * light;
            float edge = 1.f - .40f * std::max(0.f, (float)y / surface->h);
            Uint8 intensity = (Uint8)std::min(255, (int)std::round(255.f * glow * edge));
            row[x * 4 + 0] = intensity;
            row[x * 4 + 1] = intensity;
            row[x * 4 + 2] = intensity;
            row[x * 4 + 3] = 255;
        }
    }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (tex) {
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
    }
    return tex;
}

static SDL_Texture *createPackageBadge() {
    constexpr int N = 28, SS = 4;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    const float lines[][4] = {{8, 10, 14, 8},   {14, 8, 20, 10},  {8, 10, 14, 13},
                              {14, 13, 20, 10}, {8, 10, 8, 18},   {8, 18, 14, 21},
                              {14, 21, 20, 18}, {20, 18, 20, 10}, {14, 13, 14, 21}};
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float pr = 0, pg = 0, pb = 0, pa = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    float px = x + (sx + .5f) / SS, py = y + (sy + .5f) / SS,
                          dx = std::max(std::abs(px - N * .5f) - (N * .5f - 5.f), 0.f),
                          dy = std::max(std::abs(py - N * .5f) - (N * .5f - 5.f), 0.f);
                    bool back = dx * dx + dy * dy <= 25.f;
                    float rr = 248, gg = 250, bb = 252, aa = back ? 232.f : 0.f;
                    for (const auto &line : lines) {
                        float vx = line[2] - line[0], vy = line[3] - line[1],
                              len = vx * vx + vy * vy,
                              t = len > 0 ? std::max(0.f, std::min(1.f, ((px - line[0]) * vx +
                                                                         (py - line[1]) * vy) /
                                                                            len))
                                          : 0.f;
                        float qx = line[0] + t * vx, qy = line[1] + t * vy;
                        if (std::hypot(px - qx, py - qy) <= .92f) {
                            rr = 24;
                            gg = 31;
                            bb = 39;
                            aa = 255;
                            break;
                        }
                    }
                    pr += rr * aa / 255.f;
                    pg += gg * aa / 255.f;
                    pb += bb * aa / 255.f;
                    pa += aa;
                }
            float alpha = pa / (SS * SS);
            auto *out = (Uint8 *)surface->pixels + y * surface->pitch + x * 4;
            out[0] = alpha > 0 ? (Uint8)std::round((pr / (SS * SS)) * 255.f / alpha) : 0;
            out[1] = alpha > 0 ? (Uint8)std::round((pg / (SS * SS)) * 255.f / alpha) : 0;
            out[2] = alpha > 0 ? (Uint8)std::round((pb / (SS * SS)) * 255.f / alpha) : 0;
            out[3] = (Uint8)std::round(alpha);
        }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}

static SDL_Texture *createUpdateBadge() {
    constexpr int N = 28, SS = 4;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    const float lines[][4] = {{14, 21, 14, 8}, {14, 8, 9, 13}, {14, 8, 19, 13}};
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float pr = 0, pg = 0, pb = 0, pa = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    float px = x + (sx + .5f) / SS, py = y + (sy + .5f) / SS,
                          dx = std::max(std::abs(px - N * .5f) - (N * .5f - 5.f), 0.f),
                          dy = std::max(std::abs(py - N * .5f) - (N * .5f - 5.f), 0.f);
                    bool back = dx * dx + dy * dy <= 25.f;
                    float rr = 248, gg = 250, bb = 252, aa = back ? 232.f : 0.f;
                    for (const auto &line : lines) {
                        float vx = line[2] - line[0], vy = line[3] - line[1],
                              len = vx * vx + vy * vy,
                              t = len > 0 ? std::max(0.f, std::min(1.f, ((px - line[0]) * vx +
                                                                         (py - line[1]) * vy) /
                                                                            len))
                                          : 0.f;
                        float qx = line[0] + t * vx, qy = line[1] + t * vy;
                        if (std::hypot(px - qx, py - qy) <= .92f) {
                            rr = 24;
                            gg = 31;
                            bb = 39;
                            aa = 255;
                            break;
                        }
                    }
                    pr += rr * aa / 255.f;
                    pg += gg * aa / 255.f;
                    pb += bb * aa / 255.f;
                    pa += aa;
                }
            float alpha = pa / (SS * SS);
            auto *out = (Uint8 *)surface->pixels + y * surface->pitch + x * 4;
            out[0] = alpha > 0 ? (Uint8)std::round((pr / (SS * SS)) * 255.f / alpha) : 0;
            out[1] = alpha > 0 ? (Uint8)std::round((pg / (SS * SS)) * 255.f / alpha) : 0;
            out[2] = alpha > 0 ? (Uint8)std::round((pb / (SS * SS)) * 255.f / alpha) : 0;
            out[3] = (Uint8)std::round(alpha);
        }
    if (SDL_MUSTLOCK(surface))
        SDL_UnlockSurface(surface);
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture) {
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
    }
    return texture;
}

// Рисует обложку или заменяющую ее заглушку.
static void cover(const App &a, int x, int y, int size, bool active, SDL_Texture *image,
                  const SDL_Rect *srcRect = nullptr) {
    SDL_Color c = color(a.accent);
    SDL_Color frameBg = active
                            ? SDL_Color{10, 17, 26, 255}
                            : SDL_Color{(Uint8)(c.r / 2), (Uint8)(c.g / 2), (Uint8)(c.b / 2), 255};
    if (active) {
        roundRect(x - 4, y - 4, size + 8, size + 8, 6, {72, 130, 255, 255});
        roundRect(x - 2, y - 2, size + 4, size + 4, 5, {10, 17, 26, 255});
    }
    roundRect(x, y, size, size, 4, {(Uint8)(c.r / 2), (Uint8)(c.g / 2), (Uint8)(c.b / 2), 255});
    if (image) {
        SDL_Rect dst{x, y, size, size};
        SDL_RenderCopy(renderer, image, srcRect, &dst);
        int radius = std::max(2, (int)std::round(size * 4.f / cardSize));
        maskRoundedCorners(x, y, size, size, radius, frameBg);
    } else {
        for (int k = 0; k < 5; k++) {
            int side = size - (int)(size * .12f * k);
            int ox = x + (size - side) / 2, oy = y + (size - side) / 2;
            roundRect(ox, oy, side, side, 3,
                      {(Uint8)(c.r * (.3f + .08f * k)), (Uint8)(c.g * (.3f + .08f * k)),
                       (Uint8)(c.b * (.3f + .08f * k)), 255});
        }
        rect(x + 12, y + size - 47, size - 24, 1, {180, 201, 218, 90});
        std::string label;
        const char *start = a.title.c_str();
        const char *end = start;
        for (int n = 0; n < 14 && *end; n++)
            nextChar(end);
        label.assign(start, end - start);
        text(x + 12, y + size - 40, label, 15, {240, 245, 250, 255});
    }
    if (a.isVpk) {
        if (!packageBadgeTexture)
            packageBadgeTexture = createPackageBadge();
        if (packageBadgeTexture) {
            SDL_Rect badge{x + size - 26, y + 4, 22, 22};
            SDL_RenderCopy(renderer, packageBadgeTexture, nullptr, &badge);
        }
    } else if (hasAvailableUpdate(a)) {
        if (!updateBadgeTexture)
            updateBadgeTexture = createUpdateBadge();
        if (updateBadgeTexture) {
            SDL_Rect badge{x + size - 26, y + 4, 22, 22};
            SDL_RenderCopy(renderer, updateBadgeTexture, nullptr, &badge);
        }
    }
}

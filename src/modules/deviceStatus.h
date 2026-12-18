#pragma once

// Чтение состояния устройства, сети и хранилища.

struct StorageInfo {
    uint64_t freeBytes = 0;
    uint64_t totalBytes = 0;
    bool valid = false;
};

// Считывает свободное и занятое место на доступном накопителе.
static StorageInfo readStorageInfo() {
    StorageInfo info;
#ifdef __vita__
    SceIoDevInfo dev{};
    std::memset(&dev, 0, sizeof(dev));
    if (sceIoDevctl("ux0:", 0x3001, nullptr, 0, &dev, sizeof(dev)) >= 0 && dev.max_size > 0) {
        info.freeBytes = dev.free_size;
        info.totalBytes = dev.max_size;
        info.valid = true;
    }
#else
    struct statvfs st{};
    if (statvfs(".", &st) == 0 && st.f_blocks > 0) {
        info.freeBytes = (uint64_t)st.f_bavail * (uint64_t)st.f_frsize;
        info.totalBytes = (uint64_t)st.f_blocks * (uint64_t)st.f_frsize;
        info.valid = true;
    }
#endif
    return info;
}

static std::string formatStorageLabel(const StorageInfo &info) {
    if (!info.valid || info.totalBytes == 0)
        return "-- / --";
    double freeGb = (double)info.freeBytes / (1024.0 * 1024.0 * 1024.0);
    double totalGb = (double)info.totalBytes / (1024.0 * 1024.0 * 1024.0);
    char buf[64];
    snprintf(buf, sizeof(buf), russianUi ? "%.1f / %.1f ГБ" : "%.1f / %.1f GB", freeGb, totalGb);
    return buf;
}

static std::string formatSystemStorageLabel(const StorageInfo &info) {
    if (!info.valid || info.totalBytes == 0)
        return "--";
    double freeGb = (double)info.freeBytes / (1024.0 * 1024.0 * 1024.0);
    double usedGb = (double)(info.totalBytes - std::min(info.totalBytes, info.freeBytes)) /
                    (1024.0 * 1024.0 * 1024.0);
    char buf[96];
    snprintf(buf, sizeof(buf),
             russianUi ? "Занято %.1f / Свободно %.1f ГБ" : "%.1f GB used / %.1f GB free", usedGb,
             freeGb);
    return buf;
}

struct DeviceStatus {
    int battery = -1;
    int network = -1;
    int wifiPercent = -1;
    bool charging = false, powerOnline = false, airplaneMode = false;
    std::string ip;
};
// Преобразует уровень сигнала Wi-Fi в число отображаемых делений.
static int wifiBars(int percent) {
    if (percent < 0 || percent > 100)
        return -1;
    return std::max(1, (percent + 24) / 25);
}
// Собирает состояние батареи, зарядки и сети для верхней панели.
static DeviceStatus readDeviceStatus() {
    DeviceStatus status;
#ifdef __vita__
    int level = scePowerGetBatteryLifePercent();
    if (level >= 0 && level <= 100)
        status.battery = level;
    status.charging = scePowerIsBatteryCharging() > 0;
    status.powerOnline = scePowerIsPowerOnline() > 0;
    int flightMode = 0;
    if (sceRegMgrGetKeyInt("/CONFIG/SYSTEM", "flight_mode", &flightMode) >= 0)
        status.airplaneMode = flightMode != 0;
    int state = 0;
    if (sceNetCtlInetGetState(&state) >= 0) {
        status.network = state == SCE_NETCTL_STATE_CONNECTED ? 1 : 0;
        if (status.network == 1) {
            SceNetCtlInfo info{};
            if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE, &info) >= 0 &&
                info.rssi_percentage <= 100)
                status.wifiPercent = (int)info.rssi_percentage;
            info = {};
            if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &info) >= 0) {
                info.ip_address[sizeof info.ip_address - 1] = 0;
                status.ip = info.ip_address;
            }
        }
    }
#else
    int percent = -1;
    SDL_PowerState power = SDL_GetPowerInfo(nullptr, &percent);
    if (percent >= 0 && percent <= 100)
        status.battery = percent;
    status.charging = power == SDL_POWERSTATE_CHARGING;
    status.powerOnline = power == SDL_POWERSTATE_CHARGING || power == SDL_POWERSTATE_CHARGED;
    ifaddrs *list = nullptr;
    if (getifaddrs(&list) == 0) {
        status.network = 0;
        for (ifaddrs *it = list; it; it = it->ifa_next)
            if (it->ifa_addr && (it->ifa_flags & IFF_UP) && (it->ifa_flags & IFF_RUNNING) &&
                !(it->ifa_flags & IFF_LOOPBACK)) {
                status.network = 1;
                if (it->ifa_addr->sa_family != AF_INET)
                    continue;
                status.ip = inet_ntoa(((sockaddr_in *)it->ifa_addr)->sin_addr);
                break;
            }
        freeifaddrs(list);
    }
#endif
    return status;
}

// Обертка FTP-сервера. Хранит состояние соединения и статистику передачи.
// Пакет, который сейчас принимается по FTP.
struct FtpUpload {
    std::string path;
    uint64_t bytes = 0;
    double bytesPerSecond = 0;
};
struct FtpService {
    std::string address = "Offline", boundIp;
    bool running = false, uploading = false;
    Uint32 retryAt = 0, statsAt = 0, lastBytes = 0;
    double bytesPerSecond = 0;
    // Приём с учётом коротких пауз между файлами: папка с мелкими файлами не должна мигать в плашке.
    bool receiving = false;
    double receiveSpeed = 0;
    Uint32 receiveSeenAt = 0, receiveAt = 0, receiveBytes = 0;
    std::vector<FtpUpload> packages;
    // Пакеты, приём которых закончился: успешно или обрывом.
    std::vector<FtpUpload> finishedPackages;

    static bool isPackage(const std::string &path) {
        return path.size() > 4 && SDL_strcasecmp(path.c_str() + path.size() - 4, ".vpk") == 0;
    }
    // Обновляет список принимаемых пакетов и скорость каждого.
    void setPackages(std::vector<FtpUpload> current, Uint32 elapsed) {
        for (const auto &old : packages) {
            auto it = std::find_if(current.begin(), current.end(),
                                   [&](const FtpUpload &u) { return u.path == old.path; });
            if (it == current.end())
                finishedPackages.push_back(old);
            else if (it->bytes >= old.bytes && elapsed)
                it->bytesPerSecond = (double)(it->bytes - old.bytes) * 1000. / elapsed;
        }
        packages = std::move(current);
    }
    // Обновляет статистику передачи для отображения скорости.
    bool sample() {
#ifdef __vita__
        unsigned int active = 0, bytes = 0;
        ftpvita_get_upload_stats(&active, &bytes);
        Uint32 now = SDL_GetTicks(), elapsed = now - statsAt;
        if (active > 0 || bytes != receiveBytes)
            receiveSeenAt = now;
        if (!receiving && active > 0) {
            receiving = true;
            receiveAt = now;
            receiveBytes = bytes;
            receiveSpeed = 0;
        }
        if (receiving && now - receiveAt >= 1000) {
            receiveSpeed = (double)(Uint32)(bytes - receiveBytes) * 1000. / (now - receiveAt);
            std::array<ftpvita_upload_info_t, FTPVITA_MAX_UPLOADS> files;
            const int count = ftpvita_get_uploads(files.data(), (int)files.size());
            std::vector<FtpUpload> current;
            for (int i = 0; i < count; ++i)
                if (isPackage(files[i].path))
                    current.push_back({files[i].path, files[i].bytes, 0});
            setPackages(std::move(current), now - receiveAt);
            receiveAt = now;
            receiveBytes = bytes;
            if (!active && now - receiveSeenAt >= 2000)
                receiving = false;
        }
        bool changed = (active > 0) != uploading;
        if (elapsed >= 500 || changed) {
            bytesPerSecond = active > 0 && elapsed > 0
                                 ? (double)(Uint32)(bytes - lastBytes) * 1000. / elapsed
                                 : 0;
            lastBytes = bytes;
            statsAt = now;
            uploading = active > 0;
            return true;
        }
#endif
        return false;
    }
#ifdef __vita__
    SDL_Thread *stopThread = nullptr;
    std::atomic<bool> stopDone{false};
    static int runStop(void *raw) {
        ftpvita_fini();
        static_cast<FtpService *>(raw)->stopDone.store(true);
        return 0;
    }
    // Сервер закрывается в отдельном потоке: зависший клиент не должен держать экран.
    // Обычно это занимает миллисекунды, дольше секунды не ждем.
    void stopServer() {
        startupMark("ftp.stop.begin");
        stopDone.store(false);
        stopThread = SDL_CreateThread(runStop, "ftp-stop", this);
        if (!stopThread) {
            ftpvita_fini();
            startupMark("ftp.stop.done");
            return;
        }
        for (int i = 0; i < 100 && !stopDone.load(); ++i)
            SDL_Delay(10);
        if (!stopFinished())
            startupMark("ftp.stop.background");
    }
    // Новый сервер можно запускать только после полной остановки прежнего.
    bool stopFinished() {
        if (!stopThread)
            return true;
        if (!stopDone.load())
            return false;
        SDL_WaitThread(stopThread, nullptr);
        stopThread = nullptr;
        startupMark("ftp.stop.done");
        return true;
    }
#endif
    // Останавливает сервер и сбрасывает состояние подключения.
    void stop() {
#ifdef __vita__
        if (running)
            stopServer();
#endif
        running = false;
        uploading = false;
        bytesPerSecond = 0;
        receiving = false;
        receiveSpeed = 0;
        packages.clear();
        lastBytes = 0;
        statsAt = SDL_GetTicks();
        boundIp.clear();
        address = "Offline";
    }
    // Запускает или останавливает FTP в зависимости от состояния сети.
    void update(const DeviceStatus &status) {
#ifdef __vita__
        if (status.network != 1 || status.ip.empty() || status.ip == "0.0.0.0") {
            stop();
            retryAt = 0;
            return;
        }
        if (running && boundIp == status.ip && ftpvita_server_healthy())
            return;
        if (running) {
            startupMark("ftp.server.restarting");
            stop();
        }
        if (!stopFinished() || !SDL_TICKS_PASSED(SDL_GetTicks(), retryAt))
            return;
        char ip[32]{};
        unsigned short port = 0;
        int result = ftpvita_init(ip, &port);
        if (result >= 0) {
            ftpvita_add_device("ux0:");
            ftpvita_add_device("ur0:");
            ftpvita_add_device("uma0:");
            ftpvita_add_device("imc0:");
            running = true;
            boundIp = status.ip;
            address = ip;
            startupMark("ftp.server.started", ip);
        } else {
            address = "Unavailable";
            retryAt = SDL_GetTicks() + 10000;
        }
#else
        (void)status;
        address = "Vita only";
#endif
    }
};

struct BackgroundTaskStatus {
    bool active = false;
    int done = 0;
    int total = 0;
};

// Форматирует текущую скорость передачи для панели статуса.
static std::string transferRate(double rate) {
    char label[48];
    if (rate >= 1024. * 1024.)
        snprintf(label, sizeof label, russianUi ? "%.1f МБ/с" : "%.1f MB/s",
                 rate / (1024. * 1024.));
    else
        snprintf(label, sizeof label, russianUi ? "%.0f КБ/с" : "%.0f KB/s",
                 std::max(0., rate) / 1024.);
    return label;
}
static int chargePulseIndex(Uint32 ticks, bool animate) {
    return animate ? (int)((ticks / 400) % 4) : 2;
}
static SDL_Texture *createSyncIcon() {
    constexpr int N = 32, SS = 4;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    std::vector<std::array<float, 4>> segments;
    const float cx = 16.f, cy = 16.f, r = 11.f;
    auto arc = [&](float start, float end) {
        float prevX = cx + r * std::cos(start), prevY = cy + r * std::sin(start);
        for (int i = 1; i <= 16; i++) {
            float a = start + (end - start) * i / 16.f, x = cx + r * std::cos(a),
                  y = cy + r * std::sin(a);
            segments.push_back({prevX, prevY, x, y});
            prevX = x;
            prevY = y;
        }
        float tangentX = -std::sin(end), tangentY = std::cos(end), baseX = prevX - tangentX * 4.4f,
              baseY = prevY - tangentY * 4.4f, perpX = -tangentY * 2.6f, perpY = tangentX * 2.6f;
        segments.push_back({prevX, prevY, baseX + perpX, baseY + perpY});
        segments.push_back({prevX, prevY, baseX - perpX, baseY - perpY});
    };
    arc(-2.62f, -0.52f);
    arc(0.52f, 2.62f);
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float coverage = 0.f;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    float px = x + (sx + .5f) / SS, py = y + (sy + .5f) / SS;
                    bool hit = false;
                    for (const auto &s : segments) {
                        float vx = s[2] - s[0], vy = s[3] - s[1], len = vx * vx + vy * vy,
                              t = len > 0 ? std::max(0.f, std::min(1.f, ((px - s[0]) * vx +
                                                                         (py - s[1]) * vy) /
                                                                            len))
                                          : 0.f,
                              dx = px - (s[0] + t * vx), dy = py - (s[1] + t * vy);
                        if (dx * dx + dy * dy <= 1.45f * 1.45f) {
                            hit = true;
                            break;
                        }
                    }
                    if (hit)
                        coverage += 1.f;
                }
            Uint8 alpha = (Uint8)std::round(255.f * coverage / (SS * SS));
            auto *out = (Uint8 *)surface->pixels + y * surface->pitch + x * 4;
            out[0] = 255;
            out[1] = 255;
            out[2] = 255;
            out[3] = alpha;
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
static SDL_Texture *createSearchIcon() {
    constexpr int N = 32, SS = 4;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    auto distance = [](float px, float py, float ax, float ay, float bx, float by) {
        float vx = bx - ax, vy = by - ay, len = vx * vx + vy * vy,
              t = len > 0 ? std::max(0.f, std::min(1.f, ((px - ax) * vx + (py - ay) * vy) / len))
                          : 0.f,
              dx = px - (ax + t * vx), dy = py - (ay + t * vy);
        return std::sqrt(dx * dx + dy * dy);
    };
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int hits = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++) {
                    float px = x + (sx + .5f) / SS, py = y + (sy + .5f) / SS,
                          r = std::sqrt((px - 11) * (px - 11) + (py - 11) * (py - 11));
                    if (std::fabs(r - 7.2f) < 1.45f || distance(px, py, 16, 16, 23, 23) < 1.65f)
                        hits++;
                }
            auto *out = (Uint8 *)surface->pixels + y * surface->pitch + x * 4;
            out[0] = 255;
            out[1] = 255;
            out[2] = 255;
            out[3] = (Uint8)(hits * 255 / (SS * SS));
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
static SDL_Texture *createTagIcon(bool trophy) {
    constexpr int N = 32, SS = 4;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, N, N, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface)
        return nullptr;
    auto segmentDistance = [](float px, float py, float ax, float ay, float bx, float by) {
        float vx = bx - ax, vy = by - ay, len = vx * vx + vy * vy,
              t = len > 0 ? std::max(0.f, std::min(1.f, ((px - ax) * vx + (py - ay) * vy) / len))
                          : 0.f,
              dx = px - (ax + t * vx), dy = py - (ay + t * vy);
        return std::sqrt(dx * dx + dy * dy);
    };
    auto insideCup = [](float x, float y) {
        const float p[][2] = {{9, 5}, {23, 5}, {21, 15}, {19, 18}, {13, 18}, {11, 15}};
        bool inside = false;
        for (int i = 0, j = 5; i < 6; j = i++) {
            if (((p[i][1] > y) != (p[j][1] > y)) &&
                (x < (p[j][0] - p[i][0]) * (y - p[i][1]) / (p[j][1] - p[i][1]) + p[i][0]))
                inside = !inside;
        }
        return inside;
    };
    auto pixelOn = [&](float x, float y) {
        if (!trophy) {
            float d = std::sqrt((x - 16) * (x - 16) + (y - 16) * (y - 16));
            if (std::fabs(d - 12.f) < 2.f)
                return true;
            return segmentDistance(x, y, 16, 16, 16, 7) < 1.35f ||
                   segmentDistance(x, y, 16, 16, 22, 19) < 1.35f ||
                   std::sqrt((x - 16) * (x - 16) + (y - 16) * (y - 16)) < 1.6f;
        }
        if (insideCup(x, y))
            return true;
        const float lines[][4] = {{8, 7, 8, 13},    {8, 7, 10, 7},    {8, 13, 11, 15},
                                  {24, 7, 24, 13},  {24, 7, 22, 7},   {24, 13, 21, 15},
                                  {16, 18, 16, 23}, {12, 23, 20, 23}, {10, 26, 22, 26},
                                  {12, 23, 10, 26}, {20, 23, 22, 26}};
        for (const auto &l : lines)
            if (segmentDistance(x, y, l[0], l[1], l[2], l[3]) < 1.55f)
                return true;
        return false;
    };
    if (SDL_MUSTLOCK(surface))
        SDL_LockSurface(surface);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int hits = 0;
            for (int sy = 0; sy < SS; sy++)
                for (int sx = 0; sx < SS; sx++)
                    if (pixelOn(x + (sx + .5f) / SS, y + (sy + .5f) / SS))
                        hits++;
            auto *out = (Uint8 *)surface->pixels + y * surface->pitch + x * 4;
            out[0] = 255;
            out[1] = 255;
            out[2] = 255;
            out[3] = (Uint8)(hits * 255 / (SS * SS));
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

static SDL_Texture *planeTexture() {
    const int size = PlaneIcon::size;
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
                                             SDL_TEXTUREACCESS_STATIC, size, size);
    if (!texture)
        return nullptr;
    std::vector<uint32_t> pixels;
    for (const uint8_t alpha : PlaneIcon::alpha())
        pixels.push_back((uint32_t)alpha << 24 | 0xFFFFFFu);
    SDL_UpdateTexture(texture, nullptr, pixels.data(), size * 4);
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    return texture;
}

// Рисует сетевой статус, часы и батарею с учетом текущего состояния.
static void drawStatus(const DeviceStatus &status, bool animateCharging) {
    const SDL_Color white = {242, 246, 250, 230}, dim = {220, 230, 238, 110};
    const int bx = 863, by = 29, bw = 44, bh = 21;
    SDL_Color outline = white;
    if (status.charging) {
        static const Uint8 pulse[] = {155, 190, 230, 190};
        outline.a = pulse[chargePulseIndex(SDL_GetTicks(), animateCharging)];
    }
    SDL_SetTextureColorMod(fontTex, outline.r, outline.g, outline.b);
    SDL_SetTextureAlphaMod(fontTex, outline.a);
    SDL_Rect batterySrc{800, 1040, 47, 21}, batteryDst{bx, by, 47, 21};
    SDL_RenderCopy(renderer, fontTex, &batterySrc, &batteryDst);
    std::string percent = status.battery < 0 ? "--" : std::to_string(status.battery);
    boldText(bx + (bw - boldWidth(percent, 11)) / 2,
             by + bh / 2 - (int)std::round(32.f * 11 / 58.f), percent, 11, white);

    const int nx = 847 - textWidth("00:00", 20) - 34, ny = 33;
    int bars = wifiBars(status.wifiPercent);

    if (status.airplaneMode) {
        static SDL_Texture *plane = planeTexture();
        const SDL_Rect place{nx - 1, ny - 4, PlaneIcon::size, PlaneIcon::size};
        SDL_SetTextureColorMod(plane, white.r, white.g, white.b);
        SDL_SetTextureAlphaMod(plane, white.a);
        SDL_RenderCopy(renderer, plane, nullptr, &place);
    } else if (status.network == 1 && bars >= 0) {
        for (int i = 0; i < 4; i++)
            roundRect(nx + i * 5, ny + 16 - (i + 1) * 4, 3, (i + 1) * 4, 1,
                      i < bars ? white : SDL_Color{220, 230, 238, 55});
    }

    time_t now = time(nullptr);
    struct tm *local = localtime(&now);
    char clock[8];
    if (local) {
        strftime(clock, sizeof clock, "%H:%M", local);
        text(847 - textWidth(clock, 20), 29, clock, 20, white);
    }
}

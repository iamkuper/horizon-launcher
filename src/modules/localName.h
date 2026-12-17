#pragma once

// Имя horizon.local в домашней сети (mDNS, RFC 6762). Компьютер или телефон спрашивает
// «кто такой horizon.local», Horizon отвечает своим текущим IP.

namespace mdns {
static constexpr uint16_t typeA = 1, typeNsec = 47, typeAny = 255, port = 5353;
static constexpr const char *group = "224.0.0.251";

static void put16(std::string &out, unsigned value) {
    out.push_back((char)(value >> 8));
    out.push_back((char)value);
}
static unsigned get16(const std::string &in, size_t pos) {
    return ((unsigned char)in[pos] << 8) | (unsigned char)in[pos + 1];
}
static void putName(std::string &out, const std::string &name) {
    for (size_t pos = 0; pos < name.size();) {
        const size_t dot = std::min(name.find('.', pos), name.size());
        out.push_back((char)(dot - pos));
        out.append(name, pos, dot - pos);
        pos = dot + 1;
    }
    out.push_back(0);
}
// Читает имя, в том числе сжатое ссылками. Регистр букв в именах не важен.
static bool readName(const std::string &in, size_t &pos, std::string &name) {
    name.clear();
    size_t at = pos;
    bool jumped = false;
    for (int step = 0; step < 64; ++step) {
        if (at >= in.size())
            return false;
        const unsigned length = (unsigned char)in[at];
        if ((length & 0xC0) == 0xC0) {
            if (at + 1 >= in.size())
                return false;
            if (!jumped)
                pos = at + 2;
            jumped = true;
            at = ((length & 0x3F) << 8) | (unsigned char)in[at + 1];
            continue;
        }
        if (length > 63 || at + 1 + length > in.size() || name.size() > 255)
            return false;
        if (!length) {
            if (!jumped)
                pos = at + 1;
            return true;
        }
        if (!name.empty())
            name.push_back('.');
        for (size_t i = at + 1; i <= at + length; ++i)
            name.push_back((char)std::tolower((unsigned char)in[i]));
        at += 1 + length;
    }
    return false;
}
static std::string query(const std::string &name) {
    std::string out;
    for (unsigned value : {0, 0, 1, 0, 0, 0})
        put16(out, value);
    putName(out, name);
    put16(out, typeA);
    put16(out, 1);
    return out;
}
static void putRecord(std::string &out, const std::string &name, unsigned type, unsigned ttl,
                      const std::string &data, bool legacy) {
    putName(out, name);
    put16(out, type);
    put16(out, legacy ? 1 : 0x8001);
    put16(out, 0);
    put16(out, ttl);
    put16(out, (unsigned)data.size());
    out += data;
}
// Ответ с адресом. Запись NSEC сообщает, что IPv6 нет: иначе браузер ждет его несколько секунд.
static std::string answer(const std::string &name, const std::string &address, unsigned ttl,
                          bool onlyA = true, const std::string *legacyQuery = nullptr,
                          unsigned questionType = typeA) {
    const bool legacy = legacyQuery != nullptr;
    std::string none;
    putName(none, name);
    none += std::string("\0\1\x40", 3); // Из первых восьми типов есть только A.
    std::string out;
    put16(out, legacy ? get16(*legacyQuery, 0) : 0);
    for (unsigned value : {0x8400u, legacy ? 1u : 0u, 1u, 0u, 1u})
        put16(out, value);
    if (legacy) {
        putName(out, name);
        put16(out, questionType);
        put16(out, 1);
    }
    if (onlyA) {
        putRecord(out, name, typeA, ttl, address, legacy);
        putRecord(out, name, typeNsec, ttl, none, legacy);
    } else {
        putRecord(out, name, typeNsec, ttl, none, legacy);
        putRecord(out, name, typeA, ttl, address, legacy);
    }
    return out;
}
struct Question {
    unsigned type = 0;
    bool unicast = false;
};
static bool asks(const std::string &packet, const std::string &name, Question &found) {
    if (packet.size() < 12 || (get16(packet, 2) & 0x8000))
        return false;
    size_t pos = 12;
    std::string asked;
    for (unsigned i = 0, count = get16(packet, 4); i < count; ++i) {
        if (!readName(packet, pos, asked) || pos + 4 > packet.size())
            return false;
        const unsigned type = get16(packet, pos), kind = get16(packet, pos + 2);
        pos += 4;
        // 28 - адрес IPv6.
        if (asked == name && (kind & 0x7FFF) == 1 && (type == typeA || type == typeAny || type == 28)) {
            found = {type, (kind & 0x8000) != 0};
            return true;
        }
    }
    return false;
}
// Имя уже занято другим устройством.
static bool claimedByOther(const std::string &packet, const std::string &name,
                           const std::string &address) {
    if (packet.size() < 12 || !(get16(packet, 2) & 0x8000))
        return false;
    size_t pos = 12;
    std::string owner;
    for (unsigned i = 0, count = get16(packet, 4); i < count; ++i) {
        if (!readName(packet, pos, owner))
            return false;
        pos += 4;
    }
    const unsigned records = get16(packet, 6) + get16(packet, 8) + get16(packet, 10);
    for (unsigned i = 0; i < records; ++i) {
        if (!readName(packet, pos, owner) || pos + 10 > packet.size())
            return false;
        const unsigned type = get16(packet, pos), size = get16(packet, pos + 8);
        const bool alive = get16(packet, pos + 4) || get16(packet, pos + 6);
        pos += 10;
        if (pos + size > packet.size())
            return false;
        if (alive && owner == name && type == typeA && packet.compare(pos, size, address) != 0)
            return true;
        pos += size;
    }
    return false;
}
} // namespace mdns

static bool socketReady(int fd, bool write, int milliseconds) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    timeval wait{milliseconds / 1000, (milliseconds % 1000) * 1000};
    return select(fd + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &wait) > 0;
}

struct LocalName {
    SDL_Thread *thread = nullptr;
    std::atomic<bool> stopping{false}, ready{false}, done{false};
    bool openFailed = false;
    std::string ip;
    std::mutex mutex;
    std::string published; // Имя без точки в конце, например horizon.local.

    std::string name() {
        if (!ready.load())
            return {};
        std::lock_guard<std::mutex> lock(mutex);
        return published;
    }
    int open() {
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0)
            return -1;
        int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#ifndef __vita__
        setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof on);
#endif
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_port = htons(mdns::port);
        local.sin_addr.s_addr = htonl(INADDR_ANY);
        ip_mreq member{};
        member.imr_multiaddr.s_addr = inet_addr(mdns::group);
        member.imr_interface.s_addr = inet_addr(ip.c_str());
        // Ядро Vita ждет для TTL то же целое, что и для остальных параметров.
        int ttl = 255;
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &member.imr_interface,
                   sizeof member.imr_interface);
        setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
        if (bind(fd, (sockaddr *)&local, sizeof local) < 0 ||
            setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &member, sizeof member) < 0) {
            char detail[48];
            std::snprintf(detail, sizeof detail, "errno=%d", errno);
            if (!openFailed)
                startupMark("local_name.open.failed", detail);
            openFailed = true;
            close(fd);
            return -1;
        }
        return fd;
    }
    static bool send(int fd, const std::string &packet, const sockaddr_in *to = nullptr) {
        sockaddr_in target{};
        target.sin_family = AF_INET;
        target.sin_port = htons(mdns::port);
        target.sin_addr.s_addr = inet_addr(mdns::group);
        return sendto(fd, packet.data(), packet.size(), 0, (const sockaddr *)(to ? to : &target),
                      sizeof target) == (ssize_t)packet.size();
    }
    // false: пакета нет. Ошибка сокета возвращается через failed.
    static bool receive(int fd, int wait, std::string &packet, sockaddr_in &from, bool &failed) {
        if (!socketReady(fd, false, wait))
            return false;
        char buffer[1500];
        socklen_t size = sizeof from;
        const ssize_t count = recvfrom(fd, buffer, sizeof buffer, 0, (sockaddr *)&from, &size);
        failed = count < 0;
        if (count <= 0)
            return false;
        packet.assign(buffer, (size_t)count);
        return true;
    }
    void serve(int fd) {
        const in_addr_t raw = inet_addr(ip.c_str());
        const std::string address((const char *)&raw, 4);
        std::string packet, chosen;
        sockaddr_in from{};
        bool failed = false;
        // Вторая приставка в той же сети назовется horizon-2.local.
        for (int number = 1; number <= 9 && !stopping && chosen.empty(); ++number) {
            const std::string name =
                number == 1 ? "horizon.local" : "horizon-" + std::to_string(number) + ".local";
            bool taken = false;
            for (int probe = 0; probe < 3 && !taken && !stopping; ++probe) {
                send(fd, mdns::query(name));
                const Uint32 until = SDL_GetTicks() + 250;
                while (!taken && !stopping && !SDL_TICKS_PASSED(SDL_GetTicks(), until))
                    if (receive(fd, 50, packet, from, failed))
                        taken = mdns::claimedByOther(packet, name, address);
                    else if (failed)
                        return;
            }
            if (!taken)
                chosen = name;
        }
        if (stopping || chosen.empty())
            return;
        if (!send(fd, mdns::answer(chosen, address, 120))) {
            startupMark("local_name.send.failed");
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            published = chosen;
        }
        ready = true;
        startupMark("local_name.ready", chosen.c_str());
        Uint32 repeatAt = SDL_GetTicks() + 1000;
        bool repeated = false, answered = false;
        while (!stopping) {
            if (!repeated && SDL_TICKS_PASSED(SDL_GetTicks(), repeatAt)) {
                repeated = true;
                send(fd, mdns::answer(chosen, address, 120));
            }
            mdns::Question question;
            if (!receive(fd, 250, packet, from, failed)) {
                if (failed)
                    break;
                continue;
            }
            if (!mdns::asks(packet, chosen, question))
                continue;
            if (!answered)
                startupMark("local_name.first_answer");
            answered = true;
            const bool wantsA = question.type != 28;
            if (ntohs(from.sin_port) != mdns::port)
                // Простой клиент ждет обычный ответ DNS на свой порт.
                send(fd, mdns::answer(chosen, address, 10, wantsA, &packet, question.type), &from);
            else {
                if (question.unicast)
                    send(fd, mdns::answer(chosen, address, 120, wantsA), &from);
                send(fd, mdns::answer(chosen, address, 120, wantsA));
            }
        }
        ready = false;
        if (stopping)
            send(fd, mdns::answer(chosen, address, 0)); // Сообщаем, что имя свободно.
    }
    static int run(void *raw) {
        auto &self = *static_cast<LocalName *>(raw);
        while (!self.stopping) {
            const int fd = self.open();
            if (fd >= 0) {
                self.serve(fd);
                close(fd);
            }
            self.ready = false;
            for (int i = 0; i < 50 && !self.stopping; ++i)
                SDL_Delay(100);
        }
        self.done = true;
        return 0;
    }
    void update(const DeviceStatus &status, bool wanted) {
        wanted = wanted && status.network == 1 && !status.ip.empty() && status.ip != "0.0.0.0";
        if (thread && done)
            stop();
        // Поток завершится сам, кадр его не ждет.
        if (thread && (!wanted || ip != status.ip))
            stopping = true;
        if (wanted && !thread) {
            ip = status.ip;
            stopping = done = false;
            thread = SDL_CreateThread(run, "local-name", this);
        }
    }
    void stop() {
        if (!thread)
            return;
        stopping = true;
        SDL_WaitThread(thread, nullptr);
        thread = nullptr;
        ready = false;
    }
    ~LocalName() { stop(); }
};

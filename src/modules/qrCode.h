#pragma once

// QR-код версии 3 с уровнем коррекции L: 29x29 точек, до 53 байт. Для адреса страницы этого хватает.
struct QrCode {
    static constexpr int size = 29;
    bool valid = false;
    std::array<std::array<bool, size>, size> dark{};

    explicit QrCode(const std::string &value = {}) {
        static constexpr int dataBytes = 55, eccBytes = 15;
        if (value.empty() || value.size() > 53)
            return;
        std::vector<bool> bits;
        auto put = [&](unsigned number, int count) {
            while (count--)
                bits.push_back((number >> count) & 1);
        };
        put(4, 4); // Байтовый режим.
        put((unsigned)value.size(), 8);
        for (unsigned char c : value)
            put(c, 8);
        put(0, std::min<int>(4, dataBytes * 8 - (int)bits.size()));
        while (bits.size() % 8)
            bits.push_back(false);
        for (unsigned pad = 0xEC; bits.size() < dataBytes * 8; pad ^= 0xEC ^ 0x11)
            put(pad, 8);
        // Коды Рида-Соломона над полем GF(256).
        std::array<int, 512> power{};
        std::array<int, 256> log{};
        for (int i = 0, x = 1; i < 255; ++i) {
            power[i] = power[i + 255] = x;
            log[x] = i;
            x = x << 1 ^ (x & 0x80 ? 0x11D : 0);
        }
        auto multiply = [&](int a, int b) { return a && b ? power[log[a] + log[b]] : 0; };
        std::vector<int> generator{1};
        for (int i = 0; i < eccBytes; ++i) {
            generator.push_back(0);
            for (int j = (int)generator.size() - 1; j > 0; --j)
                generator[j] ^= multiply(generator[j - 1], power[i]);
        }
        std::vector<int> rest(dataBytes + eccBytes);
        for (int i = 0; i < dataBytes * 8; ++i)
            rest[i / 8] |= (int)bits[i] << (7 - i % 8);
        for (int i = 0; i < dataBytes; ++i)
            for (int j = eccBytes, factor = rest[i]; j >= 0; --j)
                rest[i + j] ^= multiply(generator[j], factor);
        for (int i = 0; i < eccBytes; ++i)
            put((unsigned)rest[dataBytes + i], 8);

        std::array<std::array<bool, size>, size> used{};
        auto set = [&](int row, int column, bool value) {
            if (row < 0 || column < 0 || row >= size || column >= size)
                return;
            dark[row][column] = value;
            used[row][column] = true;
        };
        for (int i = 0; i < size; ++i)
            set(6, i, i % 2 == 0), set(i, 6, i % 2 == 0);
        for (auto corner : {std::pair<int, int>{3, 3}, {3, size - 4}, {size - 4, 3}})
            for (int y = -4; y <= 4; ++y)
                for (int x = -4; x <= 4; ++x) {
                    const int ring = std::max(std::abs(x), std::abs(y));
                    set(corner.first + y, corner.second + x, ring != 2 && ring != 4);
                }
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x)
                set(22 + y, 22 + x, std::max(std::abs(x), std::abs(y)) != 1);
        const int format = 0x77C4; // Уровень L, маска 0.
        for (int i = 0; i < 15; ++i) {
            const bool on = (format >> i) & 1;
            set(i < 6 ? i : i < 8 ? i + 1 : size - 15 + i, 8, on);
            set(8, i < 8 ? size - 1 - i : i == 8 ? 7 : 14 - i, on);
        }
        set(size - 8, 8, true);
        size_t next = 0;
        for (int right = size - 1; right > 0; right -= 2) {
            if (right == 6)
                --right;
            const bool up = ((right + 1) & 2) == 0;
            for (int step = 0; step < size; ++step)
                for (int column : {right, right - 1}) {
                    const int row = up ? size - 1 - step : step;
                    if (used[row][column])
                        continue;
                    const bool bit = next < bits.size() && bits[next];
                    ++next;
                    dark[row][column] = bit != ((row + column) % 2 == 0);
                }
        }
        valid = true;
    }
};

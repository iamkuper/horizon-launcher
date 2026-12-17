#pragma once

#include <algorithm>
#include <cstdint>

// Подбирает наименьшую частоту, на которой интерфейс успевает выводить кадры. Без системных вызовов,
// проверяется на Mac: tests/frame_clock.cpp.
struct FrameClock {
    struct Level {
        int arm, bus, gpu, xbar;
    };
    static constexpr int count = 5;
    static const Level &at(int level) {
        static const Level levels[count] = {{111, 111, 111, 111},
                                            {222, 111, 111, 111},
                                            {266, 166, 166, 166},
                                            {333, 222, 166, 166},
                                            {444, 222, 222, 166}};
        return levels[level];
    }
    static constexpr int64_t calmUs = 2000000, holdUs = 15000000, holdMaxUs = 240000000;

    int level = 2;
    int misses = 0, frames = 0, loweredFrom = -1;
    int64_t calmSince = 0, loweredAt = 0, blockedUntil[count] = {}, hold[count] = {};
    int64_t workSum = 0;
    int workCount = 0;

    // Анимация прервалась: промежуток до следующего кадра ничего не говорит о нагрузке.
    void pause() {
        misses = frames = workCount = 0;
        workSum = calmSince = 0;
    }

    // Кадр анимации. interval - время от прошлого вывода, work - работа процессора без ожидания экрана,
    // budget - сколько длится кадр при нужной частоте. Возвращает true, если уровень изменился.
    bool frame(int64_t now, int64_t interval, int64_t work, int64_t budget) {
        if (!calmSince)
            calmSince = now;
        workSum += work;
        ++workCount;
        if (++frames > 10) {
            frames = 1;
            misses = 0;
        }
        // Колебания до 15%, около 2,5 мс, не замечаем: столько дает точность ожидания.
        if (interval * 100 > budget * 115) {
            calmSince = now;
            // Отдельные долгие кадры бывают при загрузке обложек. Частоту меняют четыре из десяти.
            if (++misses < 4 || level == count - 1)
                return false;
            // Уровень только что понизили, и кадры пропали: долго к нему не возвращаемся.
            if (loweredFrom > level && now - loweredAt < calmUs * 2) {
                hold[level] = std::min(holdMaxUs, hold[level] ? hold[level] * 2 : holdUs);
                blockedUntil[level] = now + hold[level];
            }
            loweredFrom = -1;
            ++level;
            pause();
            return true;
        }
        if (now - calmSince < calmUs)
            return false;
        const int64_t average = workSum / workCount;
        workSum = 0;
        workCount = 0;
        calmSince = now;
        // На нижнем уровне та же работа займет больше времени: оставляем четверть кадра в запасе.
        if (level == 0 || now < blockedUntil[level - 1] ||
            average * at(level).arm / at(level - 1).arm * 4 > budget * 3)
            return false;
        loweredFrom = level;
        loweredAt = now;
        --level;
        pause();
        return true;
    }
};

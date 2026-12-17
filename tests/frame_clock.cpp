// Проверка подбора частоты: c++ -std=c++17 tests/frame_clock.cpp -o build/frame_clock && build/frame_clock
#include "../src/modules/frameClock.h"
#include <cassert>
#include <cstdio>

// Модель: кадр стоит cycles тысяч тактов процессора, дальше ждем до 17 мс.
static int64_t now = 1000000;
static int changes;
static int run(FrameClock &c, int64_t cycles, double seconds) {
    int late = 0;
    const int64_t end = now + (int64_t)(seconds * 1e6);
    while (now < end) {
        const int64_t work = cycles * 1000 / FrameClock::at(c.level).arm;
        const int64_t interval = std::max<int64_t>(17000, work);
        now += interval;
        late += interval > 17000;
        changes += c.frame(now, interval, work, 17000);
    }
    return late;
}

int main() {
    FrameClock c;
    run(c, 1000, 20); // 9 мс на 111 МГц.
    assert(c.level == 0);
    // Тяжелый экран: быстро поднимаемся и держимся там, где успеваем.
    const int late = run(c, 4500, 1); // 16,9 мс на 266 МГц.
    assert(late < 12 && c.level == 2);
    changes = 0;
    run(c, 4500, 60);
    assert(c.level == 2 && changes == 0);
    // Нагрузка пропала: спускаемся обратно.
    run(c, 1000, 20);
    assert(c.level == 0);
    // Непосильная нагрузка: остаемся на максимуме.
    run(c, 20000, 5);
    assert(c.level == FrameClock::count - 1);
    // Одиночный долгий кадр частоту не меняет.
    FrameClock d;
    d.level = 1;
    for (int i = 0; i < 300; ++i) {
        const bool slow = i % 20 == 5;
        now += slow ? 60000 : 17000;
        assert(!d.frame(now, slow ? 60000 : 17000, 14000, 17000));
    }
    // Ограничивает графика: процессор свободен, но внизу кадры опаздывают. Попытки становятся все реже.
    FrameClock g;
    int tries = 0, first = 0;
    const int64_t start = now;
    while (now - start < 600000000) {
        const int64_t interval = g.level < 2 ? 30000 : 17000;
        now += interval;
        const int before = g.level;
        if (g.frame(now, interval, 2000, 17000) && g.level < before) {
            ++tries;
            first += now - start < 300000000;
        }
    }
    assert(tries <= 8 && tries - first <= 2);
    std::puts("frame clock: PASS");
}

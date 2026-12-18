#pragma once

// Значок авиарежима: силуэт самолета носом вправо вверх. Один для шапки и меню поверх игры.
struct PlaneIcon {
    static constexpr int size = 20;

    // Прозрачность size x size со сглаженными краями.
    static const std::vector<uint8_t> &alpha() {
        static const std::vector<uint8_t> pixels = [] {
            constexpr int parts = 8;
            std::vector<uint8_t> result(size * size);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x) {
                    int hits = 0;
                    for (int j = 0; j < parts; ++j)
                        for (int i = 0; i < parts; ++i) {
                            const float px = (x + (i + .5f) / parts) * 2 / size - 1;
                            const float py = (y + (j + .5f) / parts) * 2 / size - 1;
                            // Поворот на 45 градусов: силуэт описан носом вверх.
                            hits += inside((px + py) * .66f, (py - px) * .66f - .04f);
                        }
                    result[(size_t)(y * size + x)] = (uint8_t)(hits * 255 / (parts * parts));
                }
            return result;
        }();
        return pixels;
    }

private:
    static bool inside(float x, float y) {
        x = std::fabs(x); // Правая и левая половины одинаковы.
        // Фюзеляж: круглый нос и сужение к хвосту.
        const float half = y < -.72f ? .15f * std::sqrt(std::max(0.f, 1 - (y + .72f) * (y + .72f) / .0784f))
                           : y < .3f ? .15f
                                     : .15f - (y - .3f) * .12f;
        if (y > -1 && y < .88f && x <= half)
            return true;
        // Крыло и стабилизатор: передняя и задняя кромки отведены назад.
        if (x < .98f && y > -.30f + x * .62f && y < .14f + x * .34f)
            return true;
        return x < .42f && y > .50f + x * .62f && y < .80f + x * .30f;
    }
};

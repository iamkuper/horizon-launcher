// Проверяет совпадение геометрии и сравнивает стоимость ее пересчета.
#define main horizonOriginalMain
#include "../src/main.cpp"
#undef main

struct ReferenceLayout {
    std::vector<float> scales;
    std::vector<int> positions, sides;

    explicit ReferenceLayout(size_t count) : scales(count, .85f) {
    }

    bool update(const std::vector<int> &visible, int selected, bool animate) {
        int current = visible.empty() ? -1 : visible[selected];
        bool redraw = false;
        for (size_t i = 0; i < scales.size(); ++i) {
            float target = (int)i == current ? 1.f : .85f;
            if (!animate) {
                if (scales[i] != target)
                    redraw = true;
                scales[i] = target;
            } else if (std::fabs(target - scales[i]) > .001f) {
                scales[i] += (target - scales[i]) * .39f;
                redraw = true;
            } else {
                scales[i] = target;
            }
        }
        positions.resize(visible.size());
        sides.resize(visible.size());
        int cursor = 0;
        for (size_t j = 0; j < visible.size(); ++j) {
            positions[j] = cursor;
            sides[j] = (int)std::round(cardSize * scales[visible[j]]);
            cursor += sides[j] + ((int)j == selected ? 8 : 0) + 16;
        }
        return redraw;
    }
};

static long long measureLayout(bool optimized, uint64_t &digest) {
    std::vector<int> visible(1000), positions, sides;
    for (int i = 0; i < 1000; ++i)
        visible[i] = i;
    ReferenceLayout reference(1000);
    CardLayoutState state;
    auto start = std::chrono::steady_clock::now();
    digest = 0;
    for (int frame = 0; frame < 10000; ++frame) {
        int selected = frame / 100;
        bool redraw;
        if (optimized) {
            redraw = state.update(visible, selected, true, reference.scales, positions, sides);
            digest += positions[selected] + sides[selected] + redraw;
        } else {
            redraw = reference.update(visible, selected, true);
            digest += reference.positions[selected] + reference.sides[selected] + redraw;
        }
    }
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                                 start)
        .count();
}

int main() {
    // Проверяем также быстрые переключения, смену порядка и отключение анимации.
    std::vector<int> visible(100);
    for (int i = 0; i < 100; ++i)
        visible[i] = i;
    ReferenceLayout reference(100);
    std::vector<float> scales(100, .85f);
    std::vector<int> positions, sides;
    CardLayoutState state;
    for (int frame = 0; frame < 500; ++frame) {
        if (frame == 250) {
            std::reverse(visible.begin(), visible.end());
            state.invalidate();
        }
        int selected = (frame / 7) % 100;
        bool animate = frame % 90 < 70;
        bool expected = reference.update(visible, selected, animate);
        bool actual = state.update(visible, selected, animate, scales, positions, sides);
        if (expected != actual || scales != reference.scales || positions != reference.positions ||
            sides != reference.sides) {
            std::fprintf(stderr, "Layout mismatch at frame %d\n", frame);
            return 2;
        }
    }
    std::vector<long long> before, after;
    uint64_t beforeDigest = 0, afterDigest = 0;
    for (int i = 0; i < 8; ++i) {
        auto a = measureLayout(false, beforeDigest);
        auto b = measureLayout(true, afterDigest);
        if (i) {
            before.push_back(a);
            after.push_back(b);
        }
    }
    std::sort(before.begin(), before.end());
    std::sort(after.begin(), after.end());
    std::printf("before_us=%lld after_us=%lld digest=%llu/%llu\n", before[3], after[3],
                (unsigned long long)beforeDigest, (unsigned long long)afterDigest);
    return beforeDigest == afterDigest ? 0 : 2;
}

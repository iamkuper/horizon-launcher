#pragma once

// Пересчитывает размеры и позиции карточек, пока идет анимация или меняется выбор.
// После завершения анимации геометрия остается неизменной до следующего события.
struct CardLayoutState {
    int lastCurrent = -2;
    int lastSelected = -1;
    bool lastAnimate = false;
    bool dirty = true;
    bool animating = true;

    void invalidate() {
        dirty = true;
    }

    bool update(const std::vector<int> &visible, int selected, bool animate,
                std::vector<float> &scales, std::vector<int> &positions, std::vector<int> &sides) {
        int current = visible.empty() ? -1 : visible[selected];
        if (!dirty && !animating && current == lastCurrent && selected == lastSelected &&
            animate == lastAnimate)
            return false;

        bool redraw = false;
        animating = false;
        for (size_t i = 0; i < scales.size(); ++i) {
            float target = (int)i == current ? 1.f : .85f;
            if (!animate) {
                if (scales[i] != target)
                    redraw = true;
                scales[i] = target;
            } else if (std::fabs(target - scales[i]) > .001f) {
                scales[i] += (target - scales[i]) * .39f;
                redraw = true;
                animating = true;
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
        lastCurrent = current;
        lastSelected = selected;
        lastAnimate = animate;
        dirty = false;
        return redraw;
    }
};

// Проверка логики возврата: cc tests/return_logic.c -o build/return_logic && build/return_logic
#include "../plugin/return/logic.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static ReturnLogic r;
static unsigned now;

static ReturnAction step(int horizon, int game, int other, int cancel) {
    ReturnInput in = {horizon, game, other, cancel};
    now += 100;
    return returnStep(&r, &in, now);
}

static void play(void) {
    memset(&r, 0, sizeof r);
    assert(step(1, 0, 0, 0) == returnNothing);
    assert(step(0, 0, 0, 0) == returnReadMark);
    returnBegin(&r, now);
    assert(step(0, 0, 0, 0) == returnNothing);
    assert(step(0, 1, 0, 0) == returnNothing && r.state == returnPlaying);
}

int main(void) {
    for (int pass = 0; pass < 2; pass++) {
        now = pass ? 0xFFFFFF00u : 0; // Второй проход идет через переполнение счетчика.
        // Обычный возврат без паузы.
        play();
        assert(step(0, 0, 0, 0) == returnOpen);
        // Отказ системы: повторы с перерывом, затем остановка.
        int opens = 1;
        for (int i = 0; i < 200; i++)
            opens += step(0, 0, 0, 0) == returnOpen;
        assert(opens == returnTries && r.state == returnIdle);
        // Кнопка отмены и другое приложение.
        play();
        assert(step(0, 0, 0, 1) == returnNothing && r.state == returnIdle);
        assert(step(0, 0, 0, 0) == returnNothing);
        play();
        assert(step(0, 0, 1, 0) == returnNothing && r.state == returnIdle);
        // Игра появилась снова между попытками: продолжаем следить.
        play();
        assert(step(0, 0, 0, 0) == returnOpen);
        assert(step(0, 1, 0, 0) == returnNothing && r.state == returnPlaying);
        assert(step(0, 0, 0, 0) == returnOpen);
        // Игра перезапустила себя, хотя запрос на Horizon уже принят: следим дальше.
        play();
        assert(step(0, 0, 0, 0) == returnOpen);
        returnAccepted(&r, now);
        for (int i = 0; i < 10; i++)
            assert(step(0, 0, 0, 0) == returnNothing && r.state == returnOpened);
        assert(step(0, 1, 0, 0) == returnNothing && r.state == returnPlaying);
        assert(step(0, 0, 0, 0) == returnOpen);
        returnAccepted(&r, now);
        assert(step(1, 0, 0, 0) == returnNothing && r.state == returnIdle && r.horizonSeen);
        // Запрос принят, но Horizon не появился.
        play();
        step(0, 0, 0, 0);
        returnAccepted(&r, now);
        int again = 0;
        for (int i = 0; i < 400; i++)
            if (step(0, 0, 0, 0) == returnOpen) {
                again++;
                returnAccepted(&r, now);
            }
        assert(again == returnAsks - 1 && r.state == returnIdle);
        // Повторный запрос помог, дальше не просим.
        play();
        step(0, 0, 0, 0);
        returnAccepted(&r, now);
        while (step(0, 0, 0, 0) != returnOpen)
            assert(r.state == returnOpened);
        returnAccepted(&r, now);
        assert(step(1, 0, 0, 0) == returnNothing && r.state == returnIdle);
        // Кнопка отмены останавливает повторы.
        play();
        step(0, 0, 0, 0);
        returnAccepted(&r, now);
        assert(step(0, 0, 0, 1) == returnNothing && r.state == returnIdle);
        // Horizon открылся сам.
        play();
        assert(step(1, 0, 0, 0) == returnNothing && r.state == returnIdle);
        // Игра так и не запустилась.
        memset(&r, 0, sizeof r);
        step(1, 0, 0, 0);
        assert(step(0, 0, 0, 0) == returnReadMark);
        returnBegin(&r, now);
        for (int i = 0; i < 400; i++)
            assert(step(0, 0, 0, 0) == returnNothing);
        assert(r.state == returnIdle);
        // Без Horizon чужая игра ничего не вызывает.
        memset(&r, 0, sizeof r);
        for (int i = 0; i < 20; i++)
            assert(step(0, 0, i % 2, 0) == returnNothing);
    }
    puts("return logic: PASS");
}

// Проверка логики возврата: cc tests/return_logic.c -o build/return_logic && build/return_logic
#include "../plugin/return/logic.h"
#include "../plugin/return/load.h"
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

// Игра закрылась: запрос приходит после паузы и не раньше.
static int closeGame(void) {
    const unsigned from = now;
    for (int i = 0; i < 40; i++)
        if (step(0, 0, 0, 0) == returnOpen)
            return now - from >= returnDelay;
    return 0;
}

int main(void) {
    for (int pass = 0; pass < 2; pass++) {
        now = pass ? 0xFFFFFF00u : 0; // Второй проход идет через переполнение счетчика.
        // Обычный возврат без паузы.
        play();
        assert(closeGame());
        // Отказ системы: повторы с перерывом, затем остановка.
        int opens = 1;
        for (int i = 0; i < 200; i++)
            opens += step(0, 0, 0, 0) == returnOpen;
        assert(opens == returnTries && r.state == returnIdle);
        // Сон во время игры: пропажа из списка сразу после пробуждения не считается закрытием.
        play();
        step(0, 0, 0, 0);
        now += 3600000;
        ReturnInput wake = {0};
        wake.woke = 1;
        assert(returnStep(&r, &wake, now) == returnNothing);
        for (int i = 0; i < 40; i++)
            assert(step(0, 0, 0, 0) == returnNothing);
        assert(step(0, 1, 0, 0) == returnNothing && r.state == returnPlaying);
        // Игра действительно закрылась во сне: Horizon откроется чуть позже.
        wake.woke = 1;
        assert(returnStep(&r, &wake, now) == returnNothing);
        const unsigned woken = now;
        while (step(0, 0, 0, 0) != returnOpen)
            assert(now - woken <= returnWakeWait);
        assert(now - woken >= returnWakeWait);
        // Кнопка отмены и другое приложение.
        play();
        assert(step(0, 0, 0, 1) == returnNothing && r.state == returnIdle);
        assert(step(0, 0, 0, 0) == returnNothing);
        play();
        assert(step(0, 0, 1, 0) == returnNothing && r.state == returnIdle);
        // Игра появилась снова между попытками: продолжаем следить.
        play();
        assert(closeGame());
        assert(step(0, 1, 0, 0) == returnNothing && r.state == returnPlaying);
        assert(closeGame());
        // Игра перезапустила себя, хотя запрос на Horizon уже принят: следим дальше.
        play();
        assert(closeGame());
        returnAccepted(&r, now);
        for (int i = 0; i < 10; i++)
            assert(step(0, 0, 0, 0) == returnNothing && r.state == returnOpened);
        assert(step(0, 1, 0, 0) == returnNothing && r.state == returnPlaying);
        assert(closeGame());
        returnAccepted(&r, now);
        assert(step(1, 0, 0, 0) == returnNothing && r.state == returnIdle && r.horizonSeen);
        // Запрос принят, но Horizon не появился.
        play();
        closeGame();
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
        closeGame();
        returnAccepted(&r, now);
        while (step(0, 0, 0, 0) != returnOpen)
            assert(r.state == returnOpened);
        returnAccepted(&r, now);
        assert(step(1, 0, 0, 0) == returnNothing && r.state == returnIdle);
        // Кнопка отмены останавливает повторы.
        play();
        closeGame();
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
        // Запуск вместе с приставкой: только после загрузки оболочки и один раз.
        ReturnInput none = {0}, ready = {0}, horizon = {0}, other = {0};
        ready.ready = horizon.horizon = other.other = 1;
        BootLogic boot = {0};
        for (unsigned t = 0; t < 59000; t += 100)
            assert(!bootStep(&boot, &none, now + t, t) && !boot.done);
        assert(!bootStep(&boot, &none, now, 60000) && boot.done);
        boot = (BootLogic){0};
        assert(!bootStep(&boot, &none, now, 9000) && bootStep(&boot, &ready, now, 9100));
        assert(bootStep(&boot, &none, now, 9200)); // Система отказала: просим еще.
        bootAccepted(&boot, now);
        assert(!bootStep(&boot, &none, now + 100, 9300) && !boot.done);
        assert(!bootStep(&boot, &horizon, now + 200, 9400) && boot.done);
        boot = (BootLogic){0};
        int asks = 0;
        for (int i = 0; i < 1000; i++)
            asks += bootStep(&boot, &ready, now, 9000);
        assert(asks == bootAsks && boot.done);
        boot = (BootLogic){0};
        assert(!bootStep(&boot, &other, now, 5000) && boot.done && !bootStep(&boot, &ready, now, 9000));
        boot = (BootLogic){0, 1, 0, 0, 0}; // Настройка выключена.
        assert(!bootStep(&boot, &ready, now, 9000));
    }
    {
        CoreLoad l = {0};
        uint64_t idle[loadCores] = {0};
        int64_t at = 5000000;
        assert(loadDue(&l, at) && loadAverage(&l, 0) == -1);
        loadSample(&l, at, idle);
        assert(!l.count && !loadDue(&l, at + 500000));
        // Занято, наполовину, свободно, и простой чуть больше прошедшего времени.
        for (int i = 0; i < 12; i++) {
            at += 1000000;
            idle[1] += 500000, idle[2] += 1000000, idle[3] += 1000400;
            loadSample(&l, at, idle);
        }
        assert(l.count == loadParts && loadAverage(&l, 0) == 100 && loadAverage(&l, 1) == 50);
        assert(!loadAverage(&l, 2) && !loadAverage(&l, 3));
        assert(loadBusy(&l) == 150 && loadPeak(&l) == 100);
        // Время в меню не попадает в среднее.
        loadPause(&l);
        loadSample(&l, at + 60000000, idle);
        assert(loadAverage(&l, 1) == 50 && l.at == at + 60000000);
    }
    puts("return logic: PASS");
}

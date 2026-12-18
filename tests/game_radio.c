// Проверка отключения сети в играх: cc tests/game_radio.c -o build/game_radio && build/game_radio
#include "../plugin/return/radio.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    RadioLogic r = {0};
    RadioInput in = {-1, gameRadioPlane, 0, 0};
    assert(radioStep(&r, &in) == radioNothing);
    in.playing = 1;
    assert(radioStep(&r, &in) == radioCut);
    assert(radioStep(&r, &in) == radioNothing);
    in.woke = 1;
    assert(radioStep(&r, &in) == radioCheck);
    in.woke = 0;
    in.playing = -1; // Игра закрывается или перезапускает себя.
    assert(radioStep(&r, &in) == radioNothing);
    in.playing = 0;
    assert(radioStep(&r, &in) == radioRestore);
    assert(radioStep(&r, &in) == radioNothing);
    // Есть загрузка: сеть не отключаем, пока очередь не закончится.
    in.playing = in.queue = 1;
    for (int i = 0; i < 1000; i++)
        assert(radioStep(&r, &in) == radioNothing);
    in.queue = 0;
    assert(radioStep(&r, &in) == radioCut);
    // Настройка «Включен»: ничего не трогаем, но прежнее отключение возвращаем.
    in.mode = gameRadioOn;
    assert(radioStep(&r, &in) == radioRestore);
    assert(radioStep(&r, &in) == radioNothing);
    puts("game radio: PASS");
}

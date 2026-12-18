// Решает, когда отключать и возвращать сеть вокруг игры. Без системных вызовов, проверяется на Маке.
#ifndef RETURN_RADIO_H
#define RETURN_RADIO_H

// Значения настройки лаунчера «Wi-Fi в играх» и метки запуска.
enum { gameRadioOn, gameRadioOff, gameRadioPlane, gameRadioModes };

typedef enum { radioNothing, radioCut, radioRestore, radioCheck } RadioAction;

typedef struct {
    int cut; // Сеть отключена нами.
} RadioLogic;

typedef struct {
    int playing;  // 1 - игра идет, 0 - закончилась, -1 - закрывается или только открывается.
    int mode;
    int queue;    // Есть незаконченная загрузка, даже если она пока ждет зарядки.
    int woke;     // С прошлого шага приставка спала.
} RadioInput;

static RadioAction radioStep(RadioLogic *r, const RadioInput *in) {
    if (in->playing < 0)
        return radioNothing;
    // Загрузка важнее: пока она есть, сеть не трогаем.
    if (!in->playing || in->mode == gameRadioOn || in->queue) {
        if (!r->cut)
            return radioNothing;
        r->cut = 0;
        return radioRestore;
    }
    if (!r->cut) {
        r->cut = 1;
        return radioCut;
    }
    // После сна система могла включить сеть сама. В остальное время включить ее мог только
    // пользователь, и спорить с ним не нужно.
    return in->woke ? radioCheck : radioNothing;
}
#endif

#pragma once

// Общее для Horizon и Horizon Updater: отказ от плагинов, тексты и перезагрузка приставки.
#ifdef __vita__
static constexpr const char *pluginsDeclinedPath = HORIZON_DATA_DIR "/plugins_declined";
#else
static constexpr const char *pluginsDeclinedPath = "build/plugins_declined";
#endif

static bool pluginsDeclined() { return std::ifstream(pluginsDeclinedPath).good(); }
static void setPluginsDeclined(bool declined) {
    if (declined)
        std::ofstream(pluginsDeclinedPath) << "1\n";
    else
        std::remove(pluginsDeclinedPath);
}
static std::string pluginOfferText(bool rival) {
    std::string s = russianUi
        ? "Меню по кнопке PS в игре, возврат в Horizon после игры и загрузки во время игры. "
          "Приставка перезагрузится."
        : "A PS button menu in games, return to Horizon after a game and downloads while playing. "
          "The console will restart.";
    if (rival)
        s += russianUi ? " Плагин return-to-launcher будет отключён."
                       : " The return-to-launcher plugin will be turned off.";
    return s + (russianUi ? " Если приставка не загрузится, включите её, удерживая L."
                          : " If the console does not start, turn it on while holding L.");
}
static const char *pluginErrorText(PluginSetup::Result result) {
    return result == PluginSetup::noConfig  ? "taiHEN config.txt was not found"
           : result == PluginSetup::noSpace ? "Could not copy the plugins to ur0"
                                            : "Could not change config.txt";
}
// Перезагружает приставку. После нее плагин возврата один раз откроет Horizon сам.
// Вызывать, когда потоки, сеть и графика уже закрыты.
static void restartConsole(bool openHorizon) {
#ifdef __vita__
    if (openHorizon) {
        sceIoMkdir("ux0:data/Horizon", 0777);
        if (FILE *f = std::fopen("ux0:data/Horizon/start_once", "w"))
            std::fclose(f);
    }
    sceIoSync("ur0:", 0);
    sceIoSync("ux0:", 0);
    if (scePowerRequestColdReset() >= 0)
        sceKernelDelayThread(15 * 1000 * 1000);
#else
    (void)openHorizon;
#endif
}

// Проверка установки плагинов: c++ -std=c++17 tests/plugins.cpp -o build/plugins && build/plugins
#include "../src/modules/plugins.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
namespace fs = std::filesystem;

static void put(const fs::path &p, const std::string &s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}
static std::string get(const fs::path &p) {
    std::string s;
    PluginSetup::read(p.string(), s);
    return s;
}

int main() {
    PluginSetup p;
    const std::string usual = "# comment\n*KERNEL\nur0:tai/storagemgr.skprx\n"
                              "ur0:tai/return-to-launcher-hide-livearea.skprx\n\n# note\n*ALL\n"
                              "ur0:tai/a.suprx\n*main\n# main is SceShell\nur0:tai/henkaku.suprx\n"
                              "ux0:tai/Return-To-Launcher.suprx\n*NPXS10016\nur0:tai/henkaku.suprx";
    const std::string expected =
        "# comment\n*KERNEL\nur0:tai/storagemgr.skprx\n"
        "#[Horizon] ur0:tai/return-to-launcher-hide-livearea.skprx\nur0:tai/horizon-cover.skprx\n\n# note\n*ALL\n"
        "ur0:tai/a.suprx\n*main\n# main is SceShell\nur0:tai/henkaku.suprx\n"
        "#[Horizon] ux0:tai/Return-To-Launcher.suprx\nur0:tai/horizon-return.suprx\n"
        "ur0:tai/horizon-download.suprx\n*NPXS10016\nur0:tai/henkaku.suprx\n";
    assert(p.edit(usual, true) == expected);
    assert(p.edit(expected, true) == expected); // Повторная установка ничего не добавляет.
    assert(p.edit(expected, false) == usual + "\n");
    const std::string mixed = "*KERNEL\nur0:tai/horizon-cover.skprx\nur0:tai/b.skprx\n*main\n"
                              "ur0:tai/horizon-return.suprx\nur0:tai/horizon-download.suprx\nur0:tai/w.suprx\n";
    assert(p.edit(mixed, true) == mixed); // Порядок уже записанных плагинов не меняется.
    // Самые разные конфиги: чужие плагины остаются на месте, свои записаны по одному разу.
    const std::string cases[] = {
        "", "\n\n", "*main\n", "*KERNEL", "*main\nur0:tai/henkaku.suprx\n*KERNEL\nur0:tai/x.skprx\n",
        "*KERNEL\r\nur0:tai/x.skprx\r\n*main\r\nur0:tai/henkaku.suprx\r\n",
        "\xEF\xBB\xBF*KERNEL\nur0:tai/x.skprx\n", "*KERNEL\nur0:tai/horizon-cover.skprx\nux0:tai/horizon-return.suprx\n",
        "*main\nur0:tai/horizon-return.suprx\n*main\nur0:tai/second.suprx\n",
        "*KERNEL\nur0:tai/a.skprx\n*KERNEL\nur0:tai/b.skprx\n", "# ur0:tai/return-to-launcher.suprx\n*TITLE0001\nux0:tai/z.suprx"};
    for (const std::string &text : cases) {
        const std::string next = p.edit(text, true);
        assert(PluginSetup::entries(next) == PluginSetup::count);
        assert(!PluginSetup::hasRival(next) && PluginSetup::others(next) == PluginSetup::others(text));
        int own = 0;
        for (const auto &line : PluginSetup::split(next))
            own += PluginSetup::own(line) >= 0;
        assert(own == PluginSetup::count && p.edit(next, true) == next);
        assert(PluginSetup::entries(p.edit(next, false)) == 0);
        if (text.find('\r') != std::string::npos)
            for (const auto &line : PluginSetup::split(next))
                assert(line.back() == '\r');
    }
    // Файлы.
    const fs::path root = fs::temp_directory_path() / "horizon-plugins-test";
    fs::remove_all(root);
    p.source = (root / "app/").string();
    p.target = (root / "ur0/").string();
    p.configs[0] = (root / "ux0/config.txt").string();
    p.configs[1] = (root / "ur0/config.txt").string();
    for (int i = 0; i < p.count; ++i)
        put(p.source + p.at(i).file, "v1 " + std::string(p.at(i).file));
    assert(p.available() && p.state() == p.absent && p.install() == p.noConfig);
    assert(!fs::exists(p.target + p.at(0).file));
    put(p.configs[1], usual);
    assert(p.state() == p.absent && p.rivalActive());
    assert(p.install() == p.done && p.state() == p.current && !p.rivalActive());
    assert(get(root / "ur0/config.before-horizon.txt") == usual);
    put(p.source + p.at(1).file, "v2");
    assert(p.state() == p.outdated && p.install() == p.done && p.state() == p.current);
    assert(get(p.target + p.at(1).file) == "v2");
    assert(get(root / "ur0/config.before-horizon.txt") == usual); // Конфиг не менялся.
    assert(p.remove() == p.done && p.state() == p.absent && p.rivalActive());
    assert(!fs::exists(p.target + p.at(0).file) && get(p.configs[1]) == usual + "\n");
    // Действует конфиг на ux0, второй не трогаем.
    put(p.configs[0], "*main\nur0:tai/henkaku.suprx\n");
    const std::string second = get(p.configs[1]);
    assert(p.install() == p.done && p.state() == p.current && get(p.configs[1]) == second);
    // Нет места или папка недоступна: конфиг остается прежним.
    assert(p.remove() == p.done);
    const std::string before = get(p.configs[0]);
    p.target = (root / "missing/").string();
    assert(p.install() == p.noSpace && get(p.configs[0]) == before);
    for (const auto &e : fs::recursive_directory_iterator(root))
        assert(e.path().extension() != ".hzn" && e.path().extension() != ".old");
    fs::remove_all(root);
    std::puts("plugins: PASS");
}

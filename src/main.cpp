#ifdef HORIZON_SDL2_TEST
#define HORIZON_DATA_DIR "ux0:data/horizon_sdl2"
#define HORIZON_APP_NAME "Horizon SDL2"
#else
#define HORIZON_DATA_DIR "ux0:data/vitalaun"
#define HORIZON_APP_NAME "Horizon"
#endif
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zlib.h>
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <ctime>
#include "font_metrics.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_MAX_DIMENSIONS 4096
#include "../third_party/stb_image.h"
#include <dirent.h>
#include <fstream>
#include <iterator>
#ifndef __vita__
#include <filesystem>
#endif
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "localization.h"
#ifdef __vita__
#include <malloc.h>
#include <psp2/appmgr.h>
#include <psp2/shellutil.h>
#include <psp2/promoterutil.h>
#include <psp2/apputil.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/threadmgr/callback.h>
#include <psp2/touch.h>
#include <psp2/system_param.h>
#include <psp2/registrymgr.h>
extern "C" {
#include "../third_party/libftpvita/ftpvita.h"
#include "../plugin/cover/cover.h"
}
#include <psp2/io/devctl.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#ifndef HORIZON_GXM
#include <vitaGL.h>
#endif
#include <psp2/power.h>
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/net/http.h>
#include <psp2/libssl.h>
#include <psp2/sysmodule.h>
#include <psp2/sqlite.h>
#include <curl/curl.h>
extern "C" {
#include "sha1.h"
}
#include "vita_head_template.h"
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#endif

// Внутренние модули подключаются в порядке зависимостей.
#include "modules/common.h"
#include "modules/cardLayout.h"
#include "modules/performanceTrace.h"
#include "modules/storeFormat.h"
#include "modules/appInfo.h"
#include "modules/fileUtils.h"
#include "modules/metadata.h"
#include "modules/updates.h"
#include "modules/selfUpdate.h"
#include "modules/updaterSetup.h"
#include "modules/plugins.h"
#include "modules/pluginTexts.h"
#include "modules/uninstall.h"
#include "modules/appList.h"
#include "modules/library.h"
#include "modules/textRendering.h"
#include "modules/planeIcon.h"
#include "modules/deviceStatus.h"
#include "modules/localName.h"
#include "modules/qrCode.h"
#include "modules/webTransfer.h"
#include "modules/coverRendering.h"
#include "modules/gameMenu.h"
#include "modules/activity.h"
#include "modules/settings.h"
#include "modules/power.h"
#include "modules/startup.h"

#ifdef HORIZON_UPDATER
#include "app/updater.inc"
#else
int main(int argc, char **argv) {
    // Инициализация и обработчики используют общее состояние приложения.
#include "app/bootstrap.inc"
#include "app/actions.inc"
#include "app/input.inc"

    while (!quit) {
#include "app/update.inc"
#include "app/frameSchedule.inc"
#include "app/render.inc"
    }

#include "app/shutdown.inc"
}
#endif

// Состояние загрузки для меню поверх игры. Horizon Return находит эту функцию в Horizon Download.
#pragma once
#define DOWNLOAD_STATUS_NID 0x6D08FDE2
typedef struct {
    int load;    // Номер названия или -1, если ничего не качается.
    int percent; // -1, если размер неизвестен.
    int left;    // Минуты до конца файла, -1 - неизвестно.
} DownloadStatus;
void horizonDownloadStatus(DownloadStatus *status);

/*
 * data.c — SD 卡记录
 *
 * 用 newlib 的 fopen 走 devoptab 写文件；sdmc 需要自己 mount
 * （hbmenu 的挂载只对它自己那个进程有效）。
 */
#include "data.h"

#include <switch.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static int g_mounted = 0;
static const char *CSV_PATH = "sdmc:/switch/pingpong/matches.csv";

const char *data_path(void) { return CSV_PATH; }
int data_sd_ok(void) { return g_mounted; }

int data_mount(void)
{
    if (g_mounted) return 1;

    if (R_FAILED(fsInitialize())) return 0;
    if (R_FAILED(fsdevMountSdmc())) return 0;

    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/pingpong", 0777);

    g_mounted = 1;
    return 1;
}

void data_unmount(void)
{
    if (!g_mounted) return;
    fsdevUnmountDevice("sdmc");
    fsExit();
    g_mounted = 0;
}

int data_timestamp(char *buf, int n)
{
    u64 ts = 0;

    if (R_SUCCEEDED(timeInitialize())) {
        timeGetCurrentTime(TimeType_UserSystemClock, &ts);
        timeExit();
    }
    if (ts == 0) {
        snprintf(buf, (size_t)n, "--");
        return 0;
    }

    /* 直接按东八区格式化，不依赖机器 TZ 设置 */
    time_t t = (time_t)(ts + 8 * 3600);
    struct tm *lt = gmtime(&t);
    if (!lt) { snprintf(buf, (size_t)n, "--"); return 0; }
    strftime(buf, (size_t)n, "%Y-%m-%d %H:%M", lt);
    return 1;
}

int data_append(const char *header, const char *row)
{
    if (!row) return 0;
    if (!data_mount()) return 0;

    int need_header = 1;
    FILE *f = fopen(CSV_PATH, "rb");
    if (f) {
        if (fgetc(f) != EOF) need_header = 0;
        fclose(f);
    }

    f = fopen(CSV_PATH, "ab");
    if (!f) return 0;

    if (need_header && header) {
        fputs("\xEF\xBB\xBF", f);   /* UTF-8 BOM */
        fputs(header, f);
        fputs("\r\n", f);
    }
    fputs(row, f);
    fputs("\r\n", f);
    fclose(f);
    return 1;
}

/*
 * data.c — SD 卡记录
 *
 * 坑比较多，这里刻意写得「能容错」：
 *  · sdmc 需要自己 mount（启动器的挂载只对启动器那个进程有效）；
 *  · fs 服务有可能已经被别的模块（romfs 之类）初始化过，此时再
 *    fsInitialize() 会返回「已经初始化」，这不是错误，必须继续；
 *  · mount 的返回值也不能全信：有的环境里 sdmc 早就可用，只是重复
 *    mount 报了 EEXIST。所以统一用「能不能 stat 到 sdmc:/」来判定；
 *  · 写失败时把 Result 存下来，界面上显示成 0x%08X，便于对症下药。
 */
#include "data.h"

#include <switch.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static int g_mounted = 0;
static unsigned g_err = 0;

static const char *DIR_PATH = "sdmc:/switch/pingpong";
static char g_path[64] = "sdmc:/switch/pingpong/matches.csv";

const char *data_path(void) { return g_path; }
int data_sd_ok(void) { return g_mounted; }
unsigned data_err(void) { return g_err; }

static int fs_ok(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

static void make_dirs(void)
{
    mkdir("sdmc:/switch", 0777);
    mkdir(DIR_PATH, 0777);

    /* 极端情况：switch 目录不可写。退到 sdmc:/ 根目录下，别让记录丢掉 */
    if (!fs_ok(DIR_PATH)) snprintf(g_path, sizeof(g_path), "sdmc:/pingpong_matches.csv");
    else                  snprintf(g_path, sizeof(g_path), "sdmc:/switch/pingpong/matches.csv");
}

int data_mount(void)
{
    if (g_mounted) return 1;
    g_err = 0;

    /* 已初始化不算失败 —— 继续往下走就行 */
    Result rc = fsInitialize();
    (void)rc;

    if (!fs_ok("sdmc:/")) {
        rc = fsdevMountSdmc();
        if (R_FAILED(rc) && !fs_ok("sdmc:/")) {
            g_err = (unsigned)rc;
            return 0;
        }
    }

    make_dirs();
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

/* 写失败时整条链路重来一次（SD 卡偶尔读得到写不了） */
static void remount(void)
{
    fsdevUnmountDevice("sdmc");
    g_mounted = 0;
    data_mount();
}

int data_timestamp(char *buf, int n)
{
    u64 ts = 0;

    timeInitialize();                 /* 已初始化会返回错误，忽略即可 */
    if (R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &ts))) ts = 0;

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

static int write_once(const char *header, const char *row)
{
    int need_header = 1;
    FILE *f = fopen(g_path, "rb");

    if (f) {
        if (fgetc(f) != EOF) need_header = 0;
        fclose(f);
    }

    f = fopen(g_path, "ab");
    if (!f) return 0;

    if (need_header && header) {
        fputs("\xEF\xBB\xBF", f);   /* UTF-8 BOM，Excel 才不会乱码 */
        fputs(header, f);
        fputs("\r\n", f);
    }
    fputs(row, f);
    fputs("\r\n", f);
    fclose(f);
    return 1;
}

int data_append(const char *header, const char *row)
{
    if (!row) return 0;
    if (!data_mount()) return 0;

    if (write_once(header, row)) return 1;

    remount();
    if (write_once(header, row)) return 1;

    if (g_err == 0) g_err = 0xFFFFFFFFu;   /* 能 stat 却写不进去 */
    return 0;
}

/* 逐分明细：文件名带时间戳，避免覆盖往场。整段一次写入。 */
int data_write_detail(const char *content)
{
    char fname[64], path[96];
    u64 ts = 0;
    struct tm *lt;
    time_t t;

    if (!content || !data_mount()) return 0;

    timeInitialize();
    if (R_FAILED(timeGetCurrentTime(TimeType_UserSystemClock, &ts)) || ts == 0)
        ts = (u64)time(NULL) * 1000000000ULL;
    t = (time_t)(ts / 1000000000ULL + 8 * 3600);
    lt = gmtime(&t);
    if (lt)
        snprintf(fname, sizeof(fname), "detail_%04d%02d%02d_%02d%02d%02d.csv",
                 lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday,
                 lt->tm_hour, lt->tm_min, lt->tm_sec);
    else
        snprintf(fname, sizeof(fname), "detail_%llu.csv", (unsigned long long)ts);

    /* g_path 形如 sdmc:/switch/pingpong/matches.csv，取其目录 */
    const char *slash = strrchr(g_path, '/');
    if (slash) {
        int dirlen = (int)(slash - g_path);
        snprintf(path, sizeof(path), "%.*s/%s", dirlen, g_path, fname);
    } else {
        snprintf(path, sizeof(path), "sdmc:/%s", fname);
    }

    FILE *f = fopen(path, "wb");
    if (!f) { remount(); f = fopen(path, "wb"); }
    if (!f) { if (g_err == 0) g_err = 0xFFFFFFFFu; return 0; }

    fputs("\xEF\xBB\xBF", f);   /* UTF-8 BOM */
    fputs(content, f);
    fclose(f);
    return 1;
}

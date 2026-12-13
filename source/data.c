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
#include <stdlib.h>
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

/* ------------------------------------------------------------------ */
/*  安全写入：临时文件 → 替换；失败入队，SD 恢复后重试                  */
/* ------------------------------------------------------------------ */

#define PEND_MAX 6

typedef struct {
    int kind;                 /* 0 原始内容  1 CSV 追加 */
    char *path;
    char *header;
    char *content;
} Pending;

static Pending g_pend[PEND_MAX];
static int g_pend_n = 0;

static char *dupstr(const char *s)
{
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

/* 写临时文件后替换目标：比直接 wb 截断安全，掉电最多留下 .tmp */
static int write_tmp(const char *path, const char *content)
{
    char tmp[160];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) return 0;

    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    size_t n = strlen(content);
    if (fwrite(content, 1, n, f) != n) { fclose(f); remove(tmp); return 0; }
    if (fclose(f) != 0) { remove(tmp); return 0; }

    if (rename(tmp, path) == 0) return 1;
    if (remove(path) != 0) { remove(tmp); return 0; }
    if (rename(tmp, path) != 0) { remove(tmp); return 0; }
    return 1;
}

static char *read_all(const char *path, long *len_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long len = ftell(f);
    if (len < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }

    char *buf = (char *)malloc((size_t)len + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) { free(buf); fclose(f); return NULL; }
    buf[len] = 0;
    fclose(f);
    if (len_out) *len_out = len;
    return buf;
}

static void backup_file(const char *path)
{
    long len = 0;
    char *old = read_all(path, &len);
    if (!old || len <= 0) { free(old); return; }
    char bak[160];
    if (snprintf(bak, sizeof(bak), "%s.bak", path) < (int)sizeof(bak))
        write_tmp(bak, old);
    free(old);
}

static int append_csv_atomic(const char *path, const char *header, const char *row)
{
    long oldlen = 0;
    char *old = read_all(path, &oldlen);
    int need_header = !(old && oldlen > 0);

    size_t cap = (old ? (size_t)oldlen : 0) + (header ? strlen(header) : 0)
               + strlen(row) + 32;
    char *buf = (char *)malloc(cap);
    if (!buf) { free(old); return 0; }
    buf[0] = 0;

    if (need_header) {
        strcat(buf, "\xEF\xBB\xBF");       /* UTF-8 BOM，Excel 直接打开不乱码 */
        if (header) strcat(buf, header);
        strcat(buf, "\r\n");
    }
    if (old && oldlen > 0) {
        strcat(buf, old);
        if (old[oldlen - 1] != '\n') strcat(buf, "\r\n");
    }
    strcat(buf, row);
    strcat(buf, "\r\n");

    backup_file(path);
    int ok = write_tmp(path, buf);
    free(old);
    free(buf);
    return ok;
}

static int enqueue_pending(int kind, const char *path, const char *header, const char *content)
{
    if (g_pend_n >= PEND_MAX) return 0;
    Pending *p = &g_pend[g_pend_n];
    p->kind = kind;
    p->path = dupstr(path);
    p->header = header ? dupstr(header) : NULL;
    p->content = dupstr(content);
    if (!p->path || !p->content || (header && !p->header)) {
        free(p->path); free(p->header); free(p->content);
        memset(p, 0, sizeof(*p));
        return 0;
    }
    g_pend_n++;
    return 1;
}

int data_write_raw(const char *path, const char *content)
{
    if (!path || !content || !data_mount()) return 0;
    if (write_tmp(path, content)) return 1;
    remount();
    return write_tmp(path, content);
}

int data_append(const char *header, const char *row)
{
    if (!row) return 0;
    if (!data_mount()) { enqueue_pending(1, g_path, header, row); return 0; }

    if (append_csv_atomic(g_path, header, row)) return 1;
    remount();
    if (append_csv_atomic(g_path, header, row)) return 1;

    if (g_err == 0) g_err = 0xFFFFFFFFu;   /* 能 stat 却写不进去 */
    enqueue_pending(1, g_path, header, row);
    return 0;
}

/* 明细 / 汇总：文件名带时间戳，避免覆盖往场。整段一次写入。 */
static int write_named_csv(const char *prefix, const char *content)
{
    char fname[80], path[160];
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
        snprintf(fname, sizeof(fname), "%s_%04d%02d%02d_%02d%02d%02d.csv", prefix,
                 lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday,
                 lt->tm_hour, lt->tm_min, lt->tm_sec);
    else
        snprintf(fname, sizeof(fname), "%s_%llu.csv", prefix, (unsigned long long)ts);

    const char *slash = strrchr(g_path, '/');
    if (slash) {
        int dirlen = (int)(slash - g_path);
        snprintf(path, sizeof(path), "%.*s/%s", dirlen, g_path, fname);
    } else {
        snprintf(path, sizeof(path), "sdmc:/%s", fname);
    }

    size_t n = strlen(content);
    char *full = (char *)malloc(n + 8);
    if (!full) return 0;
    full[0] = 0;
    strcat(full, "\xEF\xBB\xBF");
    strcat(full, content);

    int ok = data_write_raw(path, full);
    if (!ok) enqueue_pending(0, path, NULL, full);
    free(full);
    if (!ok && g_err == 0) g_err = 0xFFFFFFFFu;
    return ok;
}

int data_write_detail(const char *content) { return write_named_csv("detail", content); }
int data_write_summary(const char *content) { return write_named_csv("summary", content); }

/* 主循环里定期调用：SD 卡恢复后把刚才没写成的记录补上 */
void data_flush_pending(void)
{
    if (g_pend_n <= 0 || !data_mount()) return;

    for (int i = 0; i < g_pend_n; ) {
        Pending *p = &g_pend[i];
        int ok = (p->kind == 1)
               ? append_csv_atomic(p->path, p->header, p->content)
               : write_tmp(p->path, p->content);
        if (!ok) { i++; continue; }

        free(p->path); free(p->header); free(p->content);
        for (int j = i + 1; j < g_pend_n; j++) g_pend[j - 1] = g_pend[j];
        g_pend_n--;
        memset(&g_pend[g_pend_n], 0, sizeof(Pending));
    }
}

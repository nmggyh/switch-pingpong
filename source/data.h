/*
 * data.h — SD 卡记录（CSV 追加）
 */
#pragma once

int  data_mount(void);
void data_unmount(void);
int  data_sd_ok(void);

/* 最近一次失败的结果码（0 表示没出错），界面直接显示成 0x%08X */
unsigned data_err(void);

/* 追加一行；文件为空时先写表头（带 UTF-8 BOM，Excel 直接打开不乱码） */
int  data_append(const char *header, const char *row);

/* 本机时间字符串 "2026-12-13 23:10"（按东八区） */
int  data_timestamp(char *buf, int n);

/* 写逐分明细 / 赛后摘要，文件名分别带 detail_ / summary_ 时间戳 */
int  data_write_detail(const char *content);
int  data_write_summary(const char *content);

/* 通用原子写入（不带 BOM），用于设置文件 */
int  data_write_raw(const char *path, const char *content);

/* 主循环定期调用：SD 恢复后补写失败队列 */
void data_flush_pending(void);

const char *data_path(void);

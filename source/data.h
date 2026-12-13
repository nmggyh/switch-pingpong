/*
 * data.h — SD 卡记录（CSV 追加）
 */
#pragma once

int  data_mount(void);
void data_unmount(void);
int  data_sd_ok(void);

/* 追加一行；文件为空时先写表头（带 UTF-8 BOM，Excel 直接打开不乱码） */
int  data_append(const char *header, const char *row);

/* 本机时间字符串 "2026-12-13 23:10"（按东八区） */
int  data_timestamp(char *buf, int n);

const char *data_path(void);

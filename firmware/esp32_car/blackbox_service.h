#pragma once
#include <Arduino.h>
#include "blackbox_core.h"

// 必须在 motorInit() 之前调用：分配 PSRAM/DRAM 缓冲并挂载 FFat（含首次格式化与配额巡检）
void blackboxStorageInit();

// 必须在 WiFi.softAP() 之后调用：在 Core 0 启动落盘任务与 HTTP 80 日志控制台
void blackboxHttpStart();

// 独立于 Wi-Fi 启动：在 Core 0 启动原生 USB 串口黑匣子导出任务（BBX PING/STATUS/LIVE/GET/EVENTS/...）
void blackboxSerialStart();

// 返回当前是否正在通过 USB 串口流式导出黑匣子数据（用于抑制 Core 1 异步调试日志交错）
bool blackboxIsSerialExporting();

// Core 1 50Hz 实时控制任务调用：零阻塞写入环形缓冲（< 5us）
void blackboxRecordFromCtrl(const BlackboxRecord& rec);

// 写入离散文本事件或驱动板非 $MTEP 原始回包
void blackboxLogEvent(uint32_t tsMs, const char* tag, const char* msg);

// Core 1 在停稳或故障锁存后唤醒 Core 0 后台任务执行安全落盘
void blackboxNotifyAutoFlush();

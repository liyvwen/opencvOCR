/**
 * @file climode.h
 * @brief 命令行批量识别模式。
 */
#pragma once

#include <QStringList>

/**
 * @brief 命令行模式入口。
 * @param argumentsRef 完整命令行参数（含程序名和 --cli）。
 * @return 进程退出码，0 表示成功。
 */
int RunCli(const QStringList& argumentsRef);
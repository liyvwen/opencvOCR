/**
 * @file main.cpp
 * @brief 程序入口：默认启动 GUI，带 --cli 时批量处理。
 */
#include "climode.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCoreApplication>
#include <QString>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

int main(int argc, char* argv[])
{
    const bool isCli = argc > 1 && QString::fromLocal8Bit(argv[1]) == QLatin1String("--cli");
    if (isCli) {
        QCoreApplication application(argc, argv);
        return RunCli(application.arguments());
    }

#ifdef Q_OS_WIN
    // 控制台子系统仅用于 --cli，GUI 模式下隐藏附带的黑窗口
    if (HWND consolePtr = GetConsoleWindow()) {
        ShowWindow(consolePtr, SW_HIDE);
    }
#endif

    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication application(argc, argv);
    MainWindow window;
    window.show();
    return application.exec();
}
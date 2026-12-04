@echo off
rem 运行 OcrBoxer（GUI 或 --cli）。需要 Qt 5.15.2 mingw81_64 与 OpenCV 4.10.0 的 DLL。
setlocal
set PATH=D:\soft\opencv\install\x64\mingw\bin;D:\soft\Qt\Qt5.12\5.15.2\mingw81_64\bin;D:\soft\Qt\Qt5.12\Tools\mingw810_64\bin;%PATH%
"%~dp0bin\OcrBoxer.exe" %*
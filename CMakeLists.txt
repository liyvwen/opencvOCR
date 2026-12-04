cmake_minimum_required(VERSION 3.16)
project(OcrBoxer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# 第三方依赖路径，可在命令行覆盖：
#   cmake -S . -B build -DQT5_PREFIX=... -DOpenCV_DIR=...
set(QT5_PREFIX "D:/soft/Qt/Qt5.12/5.15.2/mingw81_64" CACHE PATH "Qt 5.15 安装目录")
set(OpenCV_DIR "D:/soft/opencv/install" CACHE PATH "OpenCV 安装目录")
list(APPEND CMAKE_PREFIX_PATH "${QT5_PREFIX}")

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets)
find_package(OpenCV REQUIRED)

# 主程序源文件：新增 .h/.cpp 无需修改 CMakeLists.txt
file(GLOB_RECURSE PROJECT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")

# 不传 WIN32：保留控制台子系统，--cli 模式才能输出到终端；
# GUI 模式在 main.cpp 中隐藏控制台窗口。
add_executable(OcrBoxer ${PROJECT_SOURCES})

target_include_directories(OcrBoxer PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    ${OpenCV_INCLUDE_DIRS})

target_link_libraries(OcrBoxer PRIVATE
    Qt5::Widgets
    Qt5::Gui
    Qt5::Core
    ${OpenCV_LIBS})

if(WIN32)
    target_link_libraries(OcrBoxer PRIVATE user32)
endif()

if(MINGW)
    target_compile_options(OcrBoxer PRIVATE
        -finput-charset=UTF-8
        -fexec-charset=UTF-8)
endif()

set_target_properties(OcrBoxer PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin")
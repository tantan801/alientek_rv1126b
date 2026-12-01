# OpenCV4 使用 知识点与操作笔记

- 文档来源：[【正点原子】基于Buildroot系统\_OpenCV4使用参考手册V1.0](https://alientek.yuque.com/nfzuim/tsl6qb/abocbuzopz1qysm1)
- 适配平台：ATK-DLRV1126B（Buildroot 出厂系统，aarch64）。原文以 ATK-DLRK3568 为例，命令已换算为 RV1126B 工具链路径并标注。
- 手册版本：V1.0（2023.08.05）
- 笔记说明：手册正文命令可提取，但测试程序源码（opencv_test.cpp/.py、Makefile、CMakeLists.txt、.pro 内容）均为代码截图抓取不到，按标准写法补充并逐处标注。

## 一、核心结论

1. 出厂系统（Buildroot）已内置 **OpenCV 4.5.5**，C++ 库在板子 `/usr/lib`，Python 接口也已装好——C++ 要做的只是"交叉编译 + 上板"，Python 甚至免编译直接跑。
2. C++ 程序有四种编译方式：命令行 g++、Makefile、CMakeLists、Qt .pro（pkg-config）。本质上都是同一件事：指定交叉编译器 + opencv4 头文件路径 + 库路径 + 库名，只是工程化程度递增。
3. 编译产物只能在板子的 Buildroot 系统上运行，**不能**在 Ubuntu/Debian 等发行版上跑（glibc、库版本、路径都不匹配）。
4. Qt 版编译用 `CONFIG += link_pkgconfig` + `PKGCONFIG += opencv4`，由 pkg-config 自动展开全部 -I/-L/-l，不用手写链接清单，最省事。
5. 交叉编译器自带 sysroot，里面就是出厂根文件系统的副本，所以 `-I sysroot/usr/include/opencv4`、`-L sysroot/usr/lib` 能直接找到与板上完全一致的 OpenCV 头文件和库。

## 二、知识点解析

### 1. sysroot：为什么编译器"自带"就能链接 OpenCV

交叉编译最大的坑是"头文件/库和目标机不一致"。Buildroot 生成的工具链通过 `--sysroot` 把**目标机根文件系统的完整副本**打包在工具链目录里：

```
/opt/atk-dlrv1126b-toolchain/
├── bin/aarch64-buildroot-linux-gnu-g++      # 交叉编译器
└── aarch64-buildroot-linux-gnu/sysroot/     # = 板子文件系统的镜像
    ├── usr/include/opencv4/opencv2/...      # OpenCV 4.5.5 头文件
    └── usr/lib/libopencv_core.so...         # 与板上 /usr/lib 完全一致
```

编译时所有 `-I`、`-L` 都锚定这个 sysroot，链接出来的二进制依赖的库版本和板上出厂系统严格对应，天然规避"开发机装了 OpenCV 4.9、板子只有 4.5.5"这类 ABI 不匹配问题。这也是"产物只能在 Buildroot 系统上跑"的原因——它链接的就是 Buildroot 那套 so。

### 2. pkg-config 机制

`pkg-config opencv4` 读取 sysroot 下 `usr/lib/pkgconfig/opencv4.pc`（或 lib/pkgconfig），输出该库的编译/链接参数：

```
-I.../sysroot/usr/include/opencv4 -L.../sysroot/usr/lib
-lopencv_core -lopencv_imgproc -lopencv_imgcodecs -lopencv_videoio -lopencv_highgui ... (全部依赖)
```

Qt 的 `PKGCONFIG += opencv4` 就是把这段输出自动注入编译命令。OpenCV 的 .pc 还通过 Requires 传递依赖（libjpeg、zlib 等），所以手动 g++ 只写 5 个核心 `-l` 也能工作，但用 pkg-config 可一劳永逸。

### 3. 动态库依赖：拷贝到板子运行的检查思路

交叉编译产物是动态链接的，上板运行时依赖板上 `/usr/lib` 的 so。出厂系统已带 OpenCV，所以**不需要拷库**，只拷可执行文件即可。若链接了板上没有的库，运行时会报 `error while loading shared libraries`。排查思路：

- 开发机侧：`readelf -d opencv_test | grep NEEDED` 查看依赖列表；
- 板侧：`ldd /userdata/opencv_test` 逐个确认 `=> /usr/lib/...` 都能解析（板上有 ldd 则可直接用）；
- 确有缺失时，从 sysroot `usr/lib` 里 scp 对应 so 到板子（一般出厂系统全齐，不会发生）。

### 4. 四种编译方式的关系

| 方式       | 适用场景          | 本质                      |
| -------- | ------------- | ----------------------- |
| 命令行 g++  | 单文件快速验证       | 直接手写全部参数                |
| Makefile | 少量源码、无第三方配置工具 | 把 g++ 参数写进规则            |
| CMake    | 正式工程、多目录      | cmake 生成 Makefile，指定工具链 |
| Qt .pro  | Qt GUI 项目     | qmake + pkg-config 自动展开 |

## 三、操作步骤

以下命令均在 Ubuntu 开发机执行（工具链已装于 `/opt/atk-dlrv1126b-toolchain/`）；`scp` 步骤在开发机执行，运行步骤 ssh 到 192.168.1.104。

### 批次 0：准备测试源码

目的：准备一个最小的 OpenCV 测试程序。

【补充：手册原文为截图，此处为标准写法】手册用"读一张 logo 图并显示"做示例，代码如下（与手册示例等价的标准写法）：

```cpp
// opencv_test.cpp
#include <opencv2/opencv.hpp>
#include <cstdio>

int main(int argc, char **argv) {
    // 读一张图并显示（对应手册显示 logo 的示例）
    cv::Mat img = cv::imread("test.jpg");
    if (img.empty()) {
        printf("load image failed\n");
        return -1;
    }
    cv::imshow("logo", img);
    cv::waitKey(0);
    return 0;
}
```

Python 版（1.2.2 节，【补充：原文为截图，此处为标准写法】）：

```python
# opencv_test.py
import cv2

img = cv2.imread("test.jpg")
if img is None:
    print("load image failed")
else:
    cv2.imshow("logo", img)
    cv2.waitKey(0)
    cv2.destroyAllWindows()
```

### 批次 1：命令行 g++ 直接编译（1.3.1 节）

目的：最直接地验证"交叉编译器 + sysroot 里的 OpenCV"链路是否通。

```bash
# RV1126B 适配版命令（原文路径为 /opt/atk-dlrk356x-toolchain，已换算）
/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-g++ \
    opencv_test.cpp -o opencv_test \
    -I/opt/atk-dlrv1126b-toolchain/aarch64-buildroot-linux-gnu/sysroot/usr/include/opencv4 \
    -L/opt/atk-dlrv1126b-toolchain/aarch64-buildroot-linux-gnu/sysroot/usr/lib \
    -lopencv_core -lopencv_imgproc -lopencv_imgcodecs -lopencv_videoio -lopencv_highgui
```

参数解释（手册原文）：

| 参数                                | 含义                                    |
| --------------------------------- | ------------------------------------- |
| `aarch64-buildroot-linux-gnu-g++` | 交叉编译器，C 程序用同前缀 gcc                    |
| `-o opencv_test`                  | 输出文件名                                 |
| `-I`                              | 头文件路径（opencv4 头文件在 include/opencv4 下） |
| `-L`                              | 库文件路径（sysroot/usr/lib）                |
| `-l`                              | 库名（如 opencv_core = 核心模块；用哪个模块链哪个）     |

预期结果：无报错生成 `opencv_test`（file 命令确认为 ARM aarch64 ELF）。

上板运行：

```bash
scp opencv_test test.jpg root@192.168.1.104:/userdata/
# ssh 到板子后：
cd /userdata && ./opencv_test
```

预期结果：板子屏幕显示一张图（手册示例为正点原子 logo），可全屏放大。产物只能在 Buildroot 出厂系统上运行。

### 批次 2：Makefile 版编译（1.3.2 节）

目的：工程化第一步，把 g++ 参数固化到 Makefile，`make` 一键编译。

【补充：手册原文为截图，此处为标准写法】

```makefile
# Makefile —— RV1126B 适配版
TOOLCHAIN := /opt/atk-dlrv1126b-toolchain/bin
SYSROOT   := /opt/atk-dlrv1126b-toolchain/aarch64-buildroot-linux-gnu/sysroot

CC      := $(TOOLCHAIN)/aarch64-buildroot-linux-gnu-g++
CFLAGS  := -I$(SYSROOT)/usr/include/opencv4
LDFLAGS := -L$(SYSROOT)/usr/lib -lopencv_core -lopencv_imgproc \
           -lopencv_imgcodecs -lopencv_videoio -lopencv_highgui

opencv_test: opencv_test.cpp
	$(CC) $< -o $@ $(CFLAGS) $(LDFLAGS)

clean:
	rm -f opencv_test
```

```bash
make
```

预期结果：生成 opencv_test，`make clean` 可清除；之后按批次 1 的方式 scp 上板运行。

### 批次 3：CMakeLists 版编译（1.3.3 节）

目的：正式工程推荐方式，CMake 管理编译选项和依赖。

【补充：手册原文为截图，此处为标准写法】

```cmake
# CMakeLists.txt —— RV1126B 适配版
cmake_minimum_required(VERSION 3.10)
project(opencv_test)

set(TOOLCHAIN_ROOT /opt/atk-dlrv1126b-toolchain)
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER   ${TOOLCHAIN_ROOT}/bin/aarch64-buildroot-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN_ROOT}/bin/aarch64-buildroot-linux-gnu-g++)

set(SYSROOT ${TOOLCHAIN_ROOT}/aarch64-buildroot-linux-gnu/sysroot)
include_directories(${SYSROOT}/usr/include/opencv4)
link_directories(${SYSROOT}/usr/lib)

add_executable(opencv_test opencv_test.cpp)
target_link_libraries(opencv_test
    opencv_core opencv_imgproc opencv_imgcodecs
    opencv_videoio opencv_highgui)
```

```bash
mkdir build && cd build
cmake ..
make
```

预期结果：手册特别说明 build 目录用于 CMake 生成新的 Makefile（避免和批次 2 的 Makefile 冲突）；make 后生成 opencv_test，`make clean` 可清除。上板运行方式同前。

### 批次 4：Qt 版编译（1.3.4 节）

目的：在 Qt 项目中集成 OpenCV，用 pkg-config 免手写链接参数。

前提：已按《Qt 交叉编译环境搭建文档》配好 RV1126B 的 Qt 交叉编译环境。

.pro 配置：

```pro
CONFIG += link_pkgconfig
PKGCONFIG += opencv4
```

测试代码（mainwindow.cpp，手册说明仅为连通性测试）：

```cpp
#include <opencv2/opencv.hpp>

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    cv::Mat img = cv::imread("test.jpg");   // 仅验证 OpenCV 可用
    printf("cols=%d rows=%d\n", img.cols, img.rows);
}
```

```bash
# qmake 构建（或用 Qt Creator Ctrl+B）
qmake && make
```

预期结果：Qt 自动识别 opencv4 路径并链接全部库，构建成功（手册原文：构建输出中能看到自动展开的 opencv 链接项）。

### 批次 5：Python 版直接运行（1.4 节）

目的：验证板上 Python 接口，免编译。

```bash
scp opencv_test.py test.jpg root@192.168.1.104:/userdata/
# 板上执行：
python3 /userdata/opencv_test.py
```

预期结果：效果与 C++ 版一致，屏幕显示图片。python 由解释器直接执行，是四种方式里唯一零编译的。

## 四、坑点与注意事项

1. **产物只能在 Buildroot 系统跑**：链接的是 sysroot 里 Buildroot 那套 glibc/OpenCV，放到 Ubuntu/Debian 会因库版本不匹配直接报错，这不是 bug 而是交叉编译的本质。
2. **头文件路径多一层 opencv4**：OpenCV4 的头文件在 `usr/include/opencv4` 下，`-I` 少了 `/opencv4` 会出现 `opencv2/opencv.hpp: No such file`。
3. **-l 只链用到的模块**：用到哪个模块链哪个库（如 imread→opencv_imgcodecs，VideoCapture→opencv_videoio，imshow→opencv_highgui）；漏链会报 undefined reference。
4. **CMake 与 Makefile 共存冲突**：手册特意用 build 目录隔离，否则 cmake 会覆盖/混淆已有的 Makefile。
5. **Qt 版前提是 Qt 交叉编译环境已配好**，且 `CONFIG += link_pkgconfig` 不能漏，否则 PKGCONFIG 不生效。
6. **SSH 无 DISPLAY 时 imshow 无法显示**：先在板子本地屏（或 X 转发）验证显示类程序，纯取帧/算法可用 imwrite 存图替代。
7. **sysroot 是只读参照物**：不要往 sysroot 里塞东西来"修库"，缺库应从 Buildroot 源码侧重新编包。

## 五、与 RV1126B 实战关联

结合你正在做的 RV1126B 摄像头/RTSP/多媒体项目：

1. **取帧后的算法处理**：V4L2/MIPI 直采的 NV12 帧转 BGR 后即可进 OpenCV（检测/跟踪等），编译方式建议 Qt 版或 CMake 版工程化管理，避免手写长命令出错。
2. **与 MPP/GStreamer 的分工**：OpenCV 的 `cv::VideoCapture` 在 RK 上底层走 GStreamer/V4L2，适合应用层快速验证；正式的编码/解码走 MPP（硬编解码）效率更高——"OpenCV 管像素级处理，MPP 管码流编解码"。
3. **sysroot 思路贯穿所有模块**：编译 OpenCV、FFmpeg、MPP demo 都是同一套 `aarch64-buildroot-linux-gnu-g++ + sysroot -I/-L`，可以把 sysroot 路径做成公共变量复用。
4. **ldd/NEEDED 检查习惯**：给 RTSP 推流程序上板部署时，用 `readelf -d` 或板上 `ldd` 预检依赖（libavformat、libopencv_videoio 等），能提前发现缺库，少一次现场排错。
5. **Python 快速原型**：板上 python3 + OpenCV 免编译，适合先验证算法逻辑（如画框、测帧率），跑通后再翻成 C++ 并接 MPP 编码推流。

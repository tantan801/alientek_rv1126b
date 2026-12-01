# Camera 应用开发 知识点与操作笔记

- 文档来源：[【正点原子】基于Buildroot系统Camera应用开发手册V1.2](https://alientek.yuque.com/nfzuim/tsl6qb/yqiesgp6a4kl977q)
- 适配平台：ATK-DLRV1126B（Buildroot 出厂系统，aarch64），亦适用于 RK3568/RK3588
- 手册版本：V1.2（2025.12.09 适配 RV1126B）
- 笔记说明：第 1、2 章来自手册原文；第 3、4、5 章原文为代码截图、抓取不到，按标准写法补充，已逐处标注。

## 一、核心结论

1. RV1126B 支持 MIPI 摄像头 IMX415（800W）、IMX335（500W）；USB 接口支持 UVC 免驱摄像头，插上即可用，无需内核适配。
2. MIPI 摄像头走 rkisp-vir0 虚拟链路，输出多个 `/dev/videoX` 节点：一般是 main_path（主通道，全功能）+ self_path（自采集通道）；USB 摄像头是独立的一个 video 节点。
3. MIPI 摄像头分辨率可在 ISP 支持范围内自定义（增量 8x8，最小 32x32，如 IMX415 可从 3840x2160 自定义到 1920x1080 等），但若取图链路用到 RGA 缩放/转换，分辨率受 RGA 约束；USB 摄像头只能用固件里固定的分辨率（如 640x480、1280x720），且 USB2.0 带宽不足时高分辨率下帧率会掉。
4. QCamera 类（C++）在 RV1126B 上可用，MIPI 与 USB 摄像头都验证过；QML Camera 元素因 RV1126B 无 GPU **不适用**。
5. 在 RV1126B 上做取帧类应用（尤其是要接后续算法/编码的场景），推荐直接用 V4L2 或 OpenCV 读帧，而不是 QML/纯显示类方案。

## 二、知识点解析

### 1. MIPI → CIF/ISP → main_path/self_path：RK 平台多 /dev/video 节点的成因

RK 平台的 MIPI 摄像头不是"一个 sensor 对应一个 video 节点"的简单模型，而是一条完整的图像处理流水线：

```
IMX415 (MIPI CSI-2) → MIPI DPHY → CIF(采集) → ISP(图像信号处理) → rkisp-vir0(虚拟设备) → 多个输出通道
```

- ISP 负责去坏点、3A（AE/AWB/AF）、降噪、缩放等，其结果经虚拟设备 rkisp-vir0 分发到多个 DMA 输出通道：
  - **main_path**：主通道，输出经过完整 ISP 处理的全尺寸图像，通常还可接 RGA 做格式/尺寸转换，是应用取流的首选节点。
  - **self_path**：自采集通道，功能较精简（部分缩放/格式限制），一般用于小分辨率预览或第二路取流。
- 这就是 `v4l2-ctl --list-devices` 里 MIPI 摄像头对应一串 video 节点、而 USB 摄像头只有一个节点的原因：UVC 摄像头没有 ISP 流水线，driver 直接暴露一个 V4L2 设备。
- 对应用的含义：选错节点会导致打不开、取不到帧或帧率/格式受限——**MIPI 摄像头优先用 main_path 节点**。

### 2. MIPI 与 USB 摄像头的本质差异

| 维度 | MIPI（IMX415/IMX335） | USB UVC |
|---|---|---|
| 数据通路 | sensor → CSI → ISP → main/self_path | sensor → UVC 驱动 → video 节点 |
| 分辨率 | 可自定义（8x8 增量，最小 32x32） | 固定几种，必须严格匹配 |
| 格式 | ISP 支持多种输出（NV12 等） | 摄像头固件决定（通常 YUYV/MJPEG） |
| 帧率限制 | ISP 处理能力 | USB2.0 带宽（高分辨率明显掉帧） |
| 画质调优 | 有 ISP IQ 文件（出厂已调优） | 无 |
| RGA 约束 | 用到 RGA 转换时分辨率有限制 | 一般不涉及 |

### 3. QCamera 与 V4L2 的关系

QCamera 是 Qt Multimedia 对底层媒体后端（Linux 上是 GStreamer/gstreamer 插件，最终落到 V4L2）的封装：

```
QCamera → Qt Multimedia 后端(GStreamer) → V4L2 (/dev/videoX)
```

- 优点：跨平台、API 简单，`new QCamera("/dev/video0")` 直接指定节点，MIPI/USB 通吃。
- 缺点：多一层封装，分辨率/像素格式的协商不如直接 V4L2 精细；异常时排查链路更长。
- QML Camera 走的是 Qt Quick 渲染路径（依赖 GPU 合成），RV1126B 无 GPU，所以不适用——这是"平台能力决定技术选型"的典型案例。

### 4. 为什么 RV1126B 上推荐 V4L2 直采

- 无 GPU：QML/Qt Quick 视频渲染路径不可用，QVideoWidget 类的显示也走软渲染，性能有限。
- 要接算法（OpenCV）、编码（MPP）、推流（RTSP）时，直接 V4L2 mmap 取 NV12 帧是零拷贝潜力最大、依赖最少的方式。
- 手册第 5 章"MIPI 摄像头使用 v4l2"正是为这种场景准备的。

## 三、操作步骤

### 批次 1：在板子上确认摄像头节点

目的：确认 MIPI/USB 摄像头各对应哪个 /dev/videoX 节点。

```bash
# 在开发板上执行（ssh root@172.18.152.155）
v4l2-ctl --list-devices

# 备用方法：按节点名查找
grep '' /sys/class/video4linux/video*/name | grep mainpath   # MIPI 主通道
grep '' /sys/class/video4linux/video*/name | grep selfpath   # MIPI 自采集通道
grep '' /sys/class/video4linux/video*/name | grep USB        # USB 摄像头
grep '' /sys/class/video4linux/video*/name                   # 全部节点一览
```

预期结果：MIPI 摄像头显示为 rkisp-vir0 下的一组节点（第一个 main_path、第二个 self_path）；USB 摄像头单独列出（如 USB Camera → videoX）。

**本板实测（2026-12-01）**：sensor 是 **IMX415，插在 CSI0**（dmesg `imx415_0@1a` 接 `csi2-dphy0`；CSI1 的 `imx415_1` 也注册了但未接）。有效取流节点是 **`rkisp_mainpath` 下的 `video23`**，已有软链 `/dev/video-camera0 → video23`。完整节点分组：

| 平台设备 | video 节点 | 说明 |
|---|---|---|
| rkaiisp | video0 | AI ISP 节点 |
| rkcif-mipi-lvds | video1~11 | CIF 采集原始通道（stream_cif_mipi_id0-3 / scale / tools） |
| **rkisp-vir0 (CSI0)** | **video23(mainpath) / video24(selfpath)** / 25~27 / 30 | **本板取流用这组**，video23 是主通道 |
| rkisp-vir1 (CSI1) | video31(mainpath) / 32(selfpath) / 33~35 / 38 | 未接 sensor |
| rkisp-statistics | video28/29/36/37 | 3A 统计、输入参数 |
| rkvpss-scale | video40~51 | 后处理缩放 |

关键：`/dev/video-camera0` 软链已经指向 video23，应用里直接用这个软链最稳妥，避免节点号漂移。

### 批次 2：查询支持的分辨率与格式

目的：确认目标节点支持的格式、分辨率、帧率，避免设置非法参数。

```bash
# MIPI 主通道（本板实测 = /dev/video-camera0 → video23，rkisp_mainpath）
v4l2-ctl -d /dev/video-camera0 --list-formats-ext

# 等价写法：直接用数字节点
v4l2-ctl -d /dev/video23 --list-formats-ext
```

实测结果（2026-12-01，IMX415@CSI0）：Type 是 **Video Capture Multiplanar**，支持 10 种格式——`UYVY / NV16 / NV61 / NV21 / NV12 / NM21 / NM12 / GREY / TIL2 / TIL0`，尺寸均 `Stepwise 32x32 - 3840x2160 with step 8/8`（即 8x8 增量、最小 32x32，印证核心结论 3）。当前默认 `3840x2160 / NV12 / bytesperline 3840`。

> **`rkcif ... get remote terminal sensor failed! -19` 噪声日志解读（2026-12-01 实测）**：执行 `v4l2-ctl --list-devices` 时内核会刷一串 `rkcif-mipi-lvds2: rkcif_update_sensor_info: stream[N] get remote terminal sensor failed!` / `update sensor info failed -19`。`rkcif` 是 Rockchip 的 MIPI 原始采集（CIF）驱动，它的 stream 子设备（`stream_cif_mipi_id0-3` / `scale` / `tools`）经 media 框架找远端 sensor 失败，`-19 = -ENODEV`。根因：本板 IMX415 在 **CSI0**，数据进的是 **`rkisp` ISP 链路**（rkisp-vir0 → video23），`rkcif-mipi-lvds2` 这一路没有接 sensor（对应 DTS 里 CSI1 的 `imx415_1` 注册了但未接），所以拿不到 remote sensor 信息。**这是预期噪声，不影响从 rkisp_mainpath(video23) 取流**。判断摄像头是否正常只看两点：`/dev/video-camera0 → video23` 软链在、`--list-formats-ext` 能列出格式，即可忽略这些 `-19`。

> 注：手册原文这里还举例 USB 摄像头 video9。本板当前**未插 USB 摄像头**，`v4l2-ctl --list-devices` 里没有任何 USB 节点，所以 USB 那步跳过；将来插 UVC 摄像头后再按 `grep USB /sys/class/video4linux/video*/name` 实测节点。

### 批次 3：QCamera 快速验证（第 2.1 节）

目的：用最小 Qt 代码验证摄像头通路。

.pro 配置：

```pro
QT += core gui multimedia multimediawidgets
```

Widget 构造函数关键代码（手册原文）：

```cpp
this->resize(640, 480);
// 请根据各自的摄像头节点填写
m_qcamera = new QCamera("/dev/video0", this);

if (!m_qcamera) {
    qDebug() << "摄像头初始化失败！";
}

QCameraViewfinderSettings settings;
// 设置分辨率
settings.setResolution(640, 480);
m_qcamera->setViewfinderSettings(settings);

m_videoWidget = new QVideoWidget(this);
m_videoWidget->resize(this->size());

// 设置视频输出
m_qcamera->setViewfinder(m_videoWidget);
m_qcamera->start();
m_videoWidget->show();
```

预期结果：编译后拷到板子（scp opencv 风格：`scp 可执行文件 root@172.18.152.155:/userdata/`），运行显示摄像头画面。注意节点按批次 1 的结果填写，不能照抄 video0/video9。

### 批次 4：OpenCV 读摄像头（第 3 章）

【补充：手册原文为截图，此处为标准写法】

Python 版（板上直接跑，免编译）：

```python
# opencv_cam.py
import cv2

cap = cv2.VideoCapture(0)  # 按实际节点改为 /dev/videoX 对应的索引或路径
if not cap.isOpened():
    print("open camera failed")
    exit(1)

# USB 摄像头必须设置为其支持的固定分辨率
cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)

while True:
    ret, frame = cap.read()
    if not ret:
        break
    cv2.imshow("cam", frame)
    if cv2.waitKey(1) == 27:  # ESC
        break
cap.release()
cv2.destroyAllWindows()
```

C++ 版（交叉编译后上板运行）：

```cpp
// opencv_cam.cpp
#include <opencv2/opencv.hpp>
#include <cstdio>

int main() {
    cv::VideoCapture cap(0);          // 或 cv::VideoCapture("/dev/video11")
    if (!cap.isOpened()) {
        printf("open camera failed\n");
        return -1;
    }
    cap.set(cv::CAP_PROP_FRAME_WIDTH, 640);
    cap.set(cv::CAP_PROP_FRAME_HEIGHT, 480);
    cv::Mat frame;
    while (true) {
        if (!cap.read(frame)) break;
        cv::imshow("cam", frame);
        if (cv::waitKey(1) == 27) break;
    }
    return 0;
}
```

交叉编译命令（RV1126B 适配版，详见 OpenCV4 笔记）：

```bash
# 在 Ubuntu 开发机执行
/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-g++ \
    opencv_cam.cpp -o opencv_cam \
    -I/opt/atk-dlrv1126b-toolchain/aarch64-buildroot-linux-gnu/sysroot/usr/include/opencv4 \
    -L/opt/atk-dlrv1126b-toolchain/aarch64-buildroot-linux-gnu/sysroot/usr/lib \
    -lopencv_core -lopencv_imgproc -lopencv_imgcodecs -lopencv_videoio -lopencv_highgui

scp opencv_cam root@172.18.152.155:/userdata/
# 板上执行：DISPLAY 环境依赖 Qt 库时用 Qt 版编译更省事，纯 g++ 版需确保板上有 GUI 支持库
```

预期结果：板上弹出预览窗口显示摄像头画面；无显示环境时改用 `imwrite` 存图验证取帧是否成功。

### 批次 5：Qt + OpenCV（第 4 章）

【补充：手册原文为截图，此处为标准写法】

.pro 配置（pkg-config 自动找头文件和库，不用手写 -I/-L）：

```pro
CONFIG += link_pkgconfig
PKGCONFIG += opencv4
```

读摄像头示例（在 QWidget 里用 QLabel 显示）：

```cpp
// mainwindow.cpp 关键部分
#include <opencv2/opencv.hpp>
#include <QTimer>

// 成员：QTimer *m_timer; cv::VideoCapture m_cap; QImage m_img;
m_cap.open(0);
m_timer = new QTimer(this);
connect(m_timer, &QTimer::timeout, this, [this]() {
    cv::Mat frame;
    if (!m_cap.read(frame)) return;
    cv::cvtColor(frame, frame, cv::COLOR_BGR2RGB);   // OpenCV 是 BGR，Qt 显示要转 RGB
    QImage img(frame.data, frame.cols, frame.rows,
               static_cast<int>(frame.step), QImage::Format_RGB888);
    ui->label->setPixmap(QPixmap::fromImage(img).scaled(ui->label->size()));
});
m_timer->start(33);   // ~30fps
```

预期结果：Qt 构建时自动识别 opencv4 路径并链接全部库；板上运行 QLabel 持续刷新画面。

### 批次 6：Qt + V4L2 直采 MIPI 摄像头（第 5 章）

【补充：手册原文为截图，此处为标准写法】

MIPI 摄像头用 V4L2 直接取帧的核心流程（open → 查能力 → 设置格式 → mmap 缓冲 → STREAMON → DQBUF/QBUF 循环）：

```cpp
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/videodev2.h>
#include <opencv2/opencv.hpp>

int fd = open("/dev/video0", O_RDWR);            // main_path 节点
v4l2_capability cap; ioctl(fd, VIDIOC_QUERYCAP, &cap);

v4l2_format fmt{};
fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
fmt.fmt.pix.width = 1920;
fmt.fmt.pix.height = 1080;
fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;     // MIPI/ISP 常用输出
ioctl(fd, VIDIOC_S_FMT, &fmt);

v4l2_requestbuffers req{};
req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
req.memory = V4L2_MEMORY_MMAP;
req.count = 4;
ioctl(fd, VIDIOC_REQBUFS, &req);

// mmap 4 个缓冲并 QBUF 入队（略），然后：
int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
ioctl(fd, VIDIOC_STREAMON, &type);

// 取帧循环：DQBUF → 用 frame.data(size) 构造 cv::Mat/做 NV12→BGR → QBUF 还回
v4l2_buffer buf{}; buf.type = type; buf.memory = V4L2_MEMORY_MMAP;
ioctl(fd, VIDIOC_DQBUF, &buf);
// ...处理 buf 中的 NV12 数据（可用 RGA 或 cv::cvtColor 的 YUV 变体转换）...
ioctl(fd, VIDIOC_QBUF, &buf);
```

预期结果：不经 QCamera/GStreamer 中间层直接拿到 ISP 输出的原始帧，适合接算法、编码、推流链路。

> **本板实测关键修正（2026-12-01）**：`v4l2-ctl -d /dev/video23 --list-formats-ext` 显示 Type 是 **`Video Capture Multiplanar`**。所以上面手册的**单平面**写法（`V4L2_BUF_TYPE_VIDEO_CAPTURE` + `v4l2_format.fmt.pix`）在本板 video23 上会失败，必须改用**多平面** API：
> - `fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE`
> - 用 `fmt.fmt.pix_mp.width/height/pixelformat/num_planes`（NV12 通常 `num_planes=1`，size = w*h*3/2）
> - `v4l2_buffer` 要带 `struct v4l2_plane planes[VIDEO_MAX_PLANES]`、`buf.m.planes = planes`、`buf.length = 1`，mmap 用 `buf.m.planes[0].m.mem_offset` / `.length`
> - REQBUFS/QUERYBUF/QBUF/DQBUF/STREAMON 的 `type` 全部用 `*_MPLANE`
>
> 第六节 6.5 给出了可直接编译的 Mplane 版完整代码。

## 四、坑点与注意事项

1. **节点号不固定**：video0/video9 只是手册示例（RK3568），RV1126B 上必须用 `v4l2-ctl --list-devices` 实测确认。
2. **MIPI 选错通道**：main_path 与 self_path 能力不同，取不到预期格式/分辨率时先确认是不是用了 self_path。
3. **USB 分辨率必须严格匹配**：设置 `--list-formats-ext` 列表之外的分辨率会 open 成功但 read 失败或帧率异常；USB2.0 带宽有限，720p 以上留意帧率。
4. **MIPI 自定义分辨率的约束**：增量 8x8、最小 32x32；若后续用 RGA 做缩放/格式转换，分辨率还要满足 RGA 的对齐要求，两套限制取交集。
5. **QML Camera 在 RV1126B 上不可用**：板子无 GPU，不要在 QML 方案上浪费时间，直接用 QCamera(C++) 或 V4L2。
6. **OpenCV 显示依赖 GUI**：纯 `cv::imshow` 需要板上有显示支持（出厂系统已带），SSH 下没有 DISPLAY 时用存图替代验证。
7. **BGR/RGB 与 NV12**：OpenCV 内存布局是 BGR；MIPI 直采出来通常是 NV12，接 OpenCV 前需要 YUV→BGR 转换（RGA 硬件转换效率最高）。
8. **`v4l2-ctl --list-devices` 刷 `-19`（ENODEV）不是故障**：rkcif-mipi-lvds2 那一路未接 sensor 导致的噪声日志，与 rkisp-vir0(video23) 取流无关，可忽略（详见批次 2 解读）。
9. **板载 numpy 损坏，`frame.mean()` 崩溃（2026-12-01 实测）**：`/usr/lib/python3.11/site-packages/numpy/core/umath.py` 是纯 python 桩文件而非编译的 `.so`，`numpy.core._methods` 里 `from numpy.core.umath import ERR_IGNORE` 失败 → `ImportError: cannot import name 'ERR_IGNORE'`。注意崩溃点在 `print` 里的 `frame.mean()`，`cv2.imwrite()` 在它之前，**图已存下**。绕开：改用 `cv2.mean()` 或只用 `frame.shape`，不碰 `numpy.mean`；彻底修用 `pip install --force-reinstall "numpy<2"`（需网络）。
10. **OpenCV 打开时的 GStreamer 警告与 `nonsupport pixelformat` 是探测噪音**：`Could not read from resource` / `unable to start pipeline` 是 GStreamer 后端先试失败、回退到 V4L2 后端的正常过程；`rkisp_mainpath nonsupport pixelformat:BGR3/RGB3/YV12/...` 是逐个尝试像素格式被 ISP 拒绝、最终回退到 NV12 的探测日志。只要走到 `cap.read()` 且 `ret=True` 就是成功，别被这些日志吓到。

## 五、与 RV1126B 实战关联

结合你正在做的 RV1126B 摄像头/RTSP/多媒体项目：

1. **取流路线选择**：RTSP 推流链路的取流端建议走 MIPI main_path 的 V4L2 直采（NV12/NV16），帧数据可直接喂 MPP 编码器（H.264/H.265），避免 QCamera→GStreamer→V4L2 的多层封装带来的格式协商不确定性。
2. **分辨率策略**：MIPI 可自定义分辨率正好配合 RTSP 场景——取流 1920x1080 或 1280x720，MPP 编码后推流；注意 RGA 做缩放时的对齐约束。
3. **算法预览并行**：self_path 可以作为第二路小分辨率取流通道（比如 640x480 给 OpenCV 算法），main_path 大分辨率编码推流，两路互不抢占 main 通道的编码链路。
4. **USB 摄像头做备选**：UVC 免驱适合快速验证和低成本方案，但固定分辨率 + USB2.0 带宽限制使其不适合高帧率推流。
5. **调试习惯**：上板第一步永远是 `v4l2-ctl --list-devices` + `--list-formats-ext` 确认节点与能力，再写应用；这与 MPP 测试手册里先用 GStreamer 录原始数据的思路一致（先确认数据源，再接处理链）。

## 六、本板实测环境速查（2026-12-01）

### 6.1 环境底数（已 SSH 实测，非纸面）

| 项 | 实测值 |
|---|---|
| 板子 | ATK-DLRV1126B / aarch64 / `Welcome to RV1126B Buildroot` / 内核 6.1.141 |
| SSH | `172.18.152.155` / root / root |
| sensor | IMX415 @ **CSI0**（csi2-dphy0）；CSI1 的 imx415_1 未接 |
| 取流节点 | `/dev/video-camera0 → video23`（rkisp-vir0 mainpath） |
| 支持格式 | UYVY/NV16/NV61/NV21/**NV12**/NM21/NM12/GREY/TIL2/TIL0，32x32~3840x2160 step 8/8 |
| 默认格式 | 3840x2160 / NV12 / bytesperline 3840（**应用需主动设成 640x480 等目标分辨率**） |
| USB 摄像头 | 未插，无 USB 节点 |

### 6.2 板上已装工具（实测）

| 工具 | 状态 | 用途 |
|---|---|---|
| `v4l2-ctl` | ✅ /usr/bin | 探查/设置节点 |
| `python3` + `cv2 4.9.0` | ✅ | **最快验证**：Python 版读帧存图，免编译 |
| `gst-launch-1.0` / `gst-inspect-1.0` | ✅ | GStreamer 管线验证 |
| `ffmpeg` / `ffprobe` | ✅ | 转码/查流 |
| `libQt5Multimedia.so.5.15.11` | ✅ | QCamera 运行库（板上有） |
| 显示 | weston 运行中，`/dev/dri/card0` 存在，但**无物理屏**、DISPLAY 空 | 走"存图验证"，不依赖弹窗 |

### 6.3 Ubuntu 侧交叉编译环境（实测）

| 项 | 路径 / 版本 |
|---|---|
| 交叉 g++ | `/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-g++`（**GCC 13.4.0**，驱动实验已验证必须用这个，arm-10.3 编不过） |
| 交叉 qmake | `/opt/atk-dlrv1126b-toolchain/bin/qmake` |
| OpenCV4 sysroot | 头文件 `/opt/atk-dlrv1126b-toolchain/aarch64-buildroot-linux-gnu/sysroot/usr/include/opencv4`，库 `.../sysroot/usr/lib/libopencv_*.so.4.9.0` |
| Ubuntu SSH | `172.18.30.212` / alientek / 1234 |
| 手册配套 Qt 例程源码 | 本地 SDK 无（在网盘），用本笔记第 3~6 批次的"标准写法"代码替代 |

### 6.4 推荐板测顺序（无屏也能验）

1. **批次1/2 探查** → 已由 AI SSH 实测完成（见 6.1），你可自己敲一遍核对。
2. **批次4 Python OpenCV（最先做）** → 板上 `python3` 直接跑，用 `imwrite` 存图，不依赖屏，最快确认取流成功。
3. **批次6 V4L2 直采** → Ubuntu 交叉编译 C++ 版，板上存 NV12 raw，验证 mmap 取帧链路（接 MPP 编码的入口）。
4. **批次4 C++ / 批次3 QCamera / 批次5 Qt+OpenCV** → 需显示时再接屏；无屏阶段用存图替代 imshow。

### 6.5 无屏可跑的两份现成代码

**（A）Python 版存图验证（板上直接跑，免编译，最先做）** — `cam_cap.py`：

```python
import cv2
# 本板 MIPI 主通道 = /dev/video-camera0 → video23；也可用整数 23
cap = cv2.VideoCapture("/dev/video-camera0")
if not cap.isOpened():
    cap = cv2.VideoCapture(23)   # 软链失败时退回数字节点
if not cap.isOpened():
    print("OPEN FAIL"); exit(1)
cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)
cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
ret, frame = cap.read()
if ret:
    cv2.imwrite("/userdata/cam_test.jpg", frame)
    print("OK size=%dx%d" % (frame.shape[1], frame.shape[0]))
else:
    print("READ FAIL")
cap.release()
```

> **实测修正（2026-12-01）**：原脚本用 `frame.mean()` 打印均值，但本板 numpy 损坏（`umath.py` 是桩文件，无 `ERR_IGNORE`）会抛 `ImportError`，虽然图已存下但脚本崩了。故去掉 `mean`，只打印尺寸，改用 `ls -l` + 拉回看图来判断是否真出图。若想修 numpy：`python3 -m pip install --force-reinstall "numpy<2"`。

板上跑：`python3 /userdata/cam_cap.py`，预期输出 `OK size=640x480`（配合 `ls -l /userdata/cam_test.jpg` 文件大小非 0 拉回看图判断真出图）。拉回 Ubuntu 看：`scp root@172.18.152.155:/userdata/cam_test.jpg ./`。

**板测结果（2026-12-01，✅ 通过）**：去掉 `frame.mean()` 后干净输出 `OK size=640x480`，无 Traceback；`ls -l /userdata/cam_test.jpg` = **98K**，`/dev/video-camera0` 取流成功。日志里 `imx415 3-001a: s_stream: 1. 3864x2192, hdr: 0, bpp: 10` 是 sensor 侧全分辨率启动（10bit RAW），ISP 内部处理后由 mainpath 输出 640x480，属正常；`rkcif ... Warning: vblank need >= 1000us ... cur 859 us` 是 ISP online 模式的时序告警，不影响出图。结论：**批次4 Python 存图验证通过，MIPI mainpath 取流链路确认可用**。

**（B）V4L2 Mplane 直采存 NV12 raw（Ubuntu 交叉编译 → 板上跑）** — `v4l2_mplane_cap.c`：

```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/videodev2.h>

#define W 640
#define H 480
#define NBUF 4
static void *bufs[NBUF];
static size_t blen[NBUF];

int main(int argc, char **argv) {
    const char *dev = argc > 1 ? argv[1] : "/dev/video-camera0";
    int fd = open(dev, O_RDWR);
    if (fd < 0) { perror("open"); return 1; }
    struct v4l2_capability cap;
    ioctl(fd, VIDIOC_QUERYCAP, &cap);
    printf("driver=%s card=%s\n", cap.driver, cap.card);

    struct v4l2_format fmt; memset(&fmt, 0, sizeof fmt);
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = W;
    fmt.fmt.pix_mp.height = H;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    fmt.fmt.pix_mp.num_planes = 1;
    if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0) { perror("S_FMT"); return 1; }
    printf("fmt %ux%u\n", fmt.fmt.pix_mp.width, fmt.fmt.pix_mp.height);

    struct v4l2_requestbuffers req; memset(&req, 0, sizeof req);
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    req.count = NBUF;
    if (ioctl(fd, VIDIOC_REQBUFS, &req) < 0) { perror("REQBUFS"); return 1; }

    int i;
    for (i = 0; i < NBUF; i++) {
        struct v4l2_buffer b; memset(&b, 0, sizeof b);
        struct v4l2_plane planes[VIDEO_MAX_PLANES]; memset(planes, 0, sizeof planes);
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = i; b.m.planes = planes; b.length = 1;
        ioctl(fd, VIDIOC_QUERYBUF, &b);
        blen[i] = b.m.planes[0].length;
        bufs[i] = mmap(NULL, blen[i], PROT_READ | PROT_WRITE, MAP_SHARED, fd, b.m.planes[0].m.mem_offset);
        ioctl(fd, VIDIOC_QBUF, &b);
    }
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    ioctl(fd, VIDIOC_STREAMON, &type);

    FILE *fp = fopen("/userdata/cap.nv12", "wb");
    int f;
    for (f = 0; f < 30; f++) {
        struct v4l2_buffer b; memset(&b, 0, sizeof b);
        struct v4l2_plane planes[VIDEO_MAX_PLANES]; memset(planes, 0, sizeof planes);
        b.type = type; b.memory = V4L2_MEMORY_MMAP;
        b.m.planes = planes; b.length = 1;
        if (ioctl(fd, VIDIOC_DQBUF, &b) < 0) { perror("DQBUF"); break; }
        fwrite(bufs[b.index], 1, W * H * 3 / 2, fp);   // NV12 = w*h*1.5
        ioctl(fd, VIDIOC_QBUF, &b);
    }
    printf("captured %d frames\n", f);
    fclose(fp);
    ioctl(fd, VIDIOC_STREAMOFF, &type);
    for (i = 0; i < NBUF; i++) munmap(bufs[i], blen[i]);
    close(fd);
    return 0;
}
```

关键点：NV12 多平面单 plane 时每帧 Y+UV 大小 = `W*H*3/2 = 640*480*1.5 = 460800` 字节；30 帧 ≈ 13.2MB。这个文件可直接喂给 MPP 编码测试（注意 MPP 测试的 stride 是 640/384 对齐，必要时用 ffmpeg 转换）。

**板测结果（2026-12-01，✅ 通过）**：交叉编译 `aarch64-buildroot-linux-gnu-gcc` 一次过，板上跑 `captured 30 frames`，`cap.nv12` 拉回 Ubuntu 用 ffmpeg 转图成功。ffmpeg 输出印证三点：
- `Stream #0:0: Video: rawvideo (NV12 / 0x3231564E), nv12, 640x480` → 多平面 Mplane 直采出的裸流能被正确识别为 NV12 640x480（若 S_FMT 用了单平面或格式错，这里会识别失败）。
- `bitrate: 92160 kb/s` + `Duration 00:00:01.20` → 92160 kb/s × 1.2s ÷ 8 ≈ 13.8MB ≈ 640×480×1.5×30 = 13,824,000 字节，**精确印证 NV12 = w×h×1.5 且采满 30 帧**（Duration 1.2s 是 ffmpeg 按裸流默认 25fps 估算，30 帧/25fps=1.2s，非实际采集帧率）。
- 转出 `cap_first.png` 为 640x480 rgb24、564kB → 图像有真实内容（纯色 png 只有几 KB）。
结论：**批次6 V4L2 Mplane 直采通过，mmap 环形缓冲 + NV12 裸流链路打通，可直接对接 MPP 编码**。

## 七、画质/过曝调节（3A 与 V4L2 control）

### 7.1 三层调节模型

```
sensor 层  曝光时间 / 模拟增益 / HDR        ← V4L2 control，最快，即时生效
   ↓
ISP 3A 层  AE 目标亮度 / AWB / 统计权重    ← rkisp params 节点 / subdev control
   ↓
IQ 文件    XML，3A 全参数 + 镜头校正       ← 出厂已调优，最底层，改后需重启 ISP
```

- **先判断是不是真过曝**：全图 mean 接近 255 才是过曝；白墙、强光场景下 mean 高是正常的。用分区域统计或直方图判断更准，别只看单帧均值。
- **一次只改一个参数**，改完存图对比，才知道哪个起作用。

### 7.2 第一层：sensor 曝光/增益（V4L2 control）

诊断（板上执行）：
```bash
v4l2-ctl -d /dev/video-camera0 --list-ctrls          # capture 节点暴露的 control 及 min/max
media-ctl -p                                        # 看 media 拓扑，找 sensor subdev 号
v4l2-ctl -d /dev/v4l-subdev0 --list-ctrls            # 曝光/增益常在 subdev 上（按实际号改）
v4l2-ctl -d /dev/v4l-subdev1 --list-ctrls
```

常见 control 与含义（**以实测 `--list-ctrls` 为准**，不同固件名字可能不同）：

| control | 作用 |
|---|---|
| `exposure_auto` / `ae_enable` | 0=手动，1=自动（V4L2_EXPOSURE_MANUAL=1） |
| `exposure_absolute` | 曝光时间，值越小越暗 |
| `gain` | 模拟增益，值越小越暗 |
| `wide_dynamic` / HDR | 宽动态，强光逆光场景压高光 |

调节示例：
```bash
v4l2-ctl -d /dev/video-camera0 --set-ctrl=exposure_auto=1        # 切手动
v4l2-ctl -d /dev/video-camera0 --set-ctrl=exposure_absolute=100  # 降曝光（先查 min/max，逐步减）
v4l2-ctl -d /dev/video-camera0 --set-ctrl=gain=0                 # 降增益到最低
v4l2-ctl -d /dev/video-camera0 --set-ctrl=wide_dynamic=1         # 开宽动态（若有此 control）
```

验证循环：改一个参数 → 重跑 `cam_cap.py` 存图 → 拉回看亮度变化。

### 7.3 第二层：ISP 3A（AE 目标亮度）

手动曝光能压下来、但自动模式仍过曝 → 说明 AE 目标亮度设高了。RK 平台 AE 目标在 rkisp 的 params 节点（如 video30）或通过 subdev control 配置，具体暴露项随固件而异，需 `v4l2-ctl --list-ctrls` 逐个节点确认。

### 7.4 第三层：IQ 文件

RV1126B 出厂 IQ 文件（XML 格式，路径通常在 `/etc/iqfiles/` 或类似目录，用 `find / -name "*.xml" | grep -i iq` 定位）内含 AE 目标、曝光权重表、直方图统计、AWB、镜头校正等全参数。这是最底层的画质调优，一般配合 Rockchip IQ tuning 工具使用；改后需重启 ISP 或重新加载 IQ 才生效。出厂 IQ 已按 IMX415 调优，通常不必动，除非有确定的画质需求。

## 八、代码逐段解析与流程图

本节把 6.5 节两份实测通过的代码彻底拆开讲：`v4l2_mplane_cap.c`（V4L2 直采）是主线，`cam_cap.py`（OpenCV 存图）作为对照。先建立流程直觉，再逐段看代码，最后给错误排查表。

### 8.1 V4L2 Mplane 采集全景流程（一次 open 到 close）

图中左侧是应用进程调用，右侧是内核 V4L2/rkisp 驱动的动作。所有 `ioctl()` 都是应用与内核的"对话"，箭头方向即请求/返回：

```
应用进程                                    内核 V4L2 / rkisp 驱动
   │                                              │
   │── open("/dev/video-camera0") ────────────────>│  校验设备、拿到 fd（阻塞模式）
   │── ioctl(VIDIOC_QUERYCAP) ────────────────────>│  读能力
   │<──────────── cap.driver / card / caps ───────│  确认是 rkisp、支持 STREAMING
   │                                              │
   │── ioctl(VIDIOC_S_FMT, pix_mp) ───────────────>│  协商格式：640x480 NV12 MPLANE
   │<──────────── 驱动回写实际 fmt ───────────────│  可能改参数，必须回读确认
   │                                              │
   │── ioctl(VIDIOC_REQBUFS, count=4) ────────────>│  申请 4 个内核 DMA 缓冲区
   │                                              │
   │  for i in 0..3:                              │
   │── ioctl(VIDIOC_QUERYBUF, i) ────────────────>│  查第 i 块 buffer 的 offset/length
   │<──────────── buf.m.planes[0] ────────────────│
   │── mmap(NULL, len, ..., fd, offset) ─────────>│  映射到用户空间 → bufs[i]
   │── ioctl(VIDIOC_QBUF, i) ────────────────────>│  空缓冲入"驱动待填队列"
   │                                              │
   │── ioctl(VIDIOC_STREAMON) ────────────────────>│  启动：DMA 开始往队列里的 buffer 写数据
   │                                              │
   │  for f in 0..29:                             │
   │── ioctl(VIDIOC_DQBUF) ──────────────────────>│  取一块"已填好"的 buffer（阻塞等帧）
   │<──────────── buf.index = k ──────────────────│
   │   fwrite(bufs[k], 460800) ───────────────────│  用户空间直接读 mmap 内存（零拷贝）
   │── ioctl(VIDIOC_QBUF, k) ────────────────────>│  把 buffer 还回队列，循环复用
   │                                              │
   │── ioctl(VIDIOC_STREAMOFF) ───────────────────>│  停止采集，DMA 停
   │── munmap() x4 ──────────────────────────────>│  解除映射
   │── close(fd) ────────────────────────────────>│  释放设备
```

**一句话记住**：`open → QUERYCAP → S_FMT → REQBUFS → (QUERYBUF + mmap + QBUF)×4 → STREAMON → (DQBUF + 处理 + QBUF)×N → STREAMOFF → munmap → close`。

### 8.2 缓冲队列状态机：为什么要有 4 个 buffer

V4L2 采集是典型的**生产者-消费者模型**：驱动是生产者（DMA 往 buffer 写帧），应用是消费者（读 buffer 并处理）。两者各管一个队列，buffer 在两队列间循环，永不反复分配内存：

```
  驱动待填队列 (QBUF 入)                         应用就绪队列 (DQBUF 出)
  ┌────────────────────┐                        ┌────────────────────┐
  │ buf0 │ buf1 │ buf2 │ buf3 │  ── DMA 填充 ──>  │ buf3 │ buf2 │ buf1 │ buf0 │
  └────────────────────┘                        └────────────────────┘
          ▲                                              │
          │                                              │ 应用 fwrite(bufs[k])
          └──────── QBUF 还回 ──────────────────────────┘
```

- **只申请 1 个 buffer**：应用处理这帧时（fwrite 几 ms），DMA 没地方写下一帧 → 丢帧。
- **申请 4 个**：应用处理 buf0 时，DMA 可以写 buf1/buf2/buf3，流水线并行，不丢帧。
- `NUM=4` 是经验值，直播/低延迟场景常用 3~4 个，再多只是增加延迟和内存。

### 8.3 NV12 内存布局：为什么一帧是 w×h×1.5

NV12 是 **YUV 4:2:0 semi-planar** 格式：亮度 Y 全分辨率，色度 U/V 在 2×2 像素块上共享，且 U/V 交错存放在同一平面：

```
NV12 一帧，w=640 h=480，总大小 = w*h*3/2 = 640*480*1.5 = 460800 字节
┌──────────────────────────────────────────────┐
│ Y 平面   640*480 = 307200 字节   offset 0    │  每个像素 1 字节亮度
│ 00 11 22 33 ...                              │
├──────────────────────────────────────────────┤
│ UV 平面  640*480/2 = 153600 字节  offset 307200│  每 2x2 共享一组 U,V，交错存
│ U0 V0 U1 V1 ...                              │
└──────────────────────────────────────────────┘
```

- 本板 rkisp 虽报 `num_planes`，但 NV12 常用**单 plane**（Y 和 UV 连续放在一块 buffer 里），所以代码里 `num_planes=1`、`fwrite` 写 `w*h*3/2` 一次写完。
- 30 帧 = 460800 × 30 = 13,824,000 字节 ≈ 13.2MB，与 ffmpeg 读出的 `bitrate 92160 kb/s × 1.2s ÷ 8 ≈ 13.8MB` 精确吻合。
- 对接 MPP 编码时注意 stride：MPP 常要求 256/384 对齐，而这里 stride 就是 640（640 恰好是 128 的倍数，一般没问题）；若换非对齐分辨率需按编码器的 stride 重新排布。

### 8.4 `v4l2_mplane_cap.c` 逐段解析

**（1）头文件与全局状态**

```c
#include <linux/videodev2.h>   // V4L2 _ioctl 命令、v4l2_format/buffer/plane 等结构体
#define W 640
#define H 480
#define NBUF 4
static void *bufs[NBUF];       // 4 个 buffer 的 mmap 用户态地址
static size_t blen[NBUF];      // 4 个 buffer 的映射长度
```

`videodev2.h` 是核心，所有 V4L2 结构体和 `VIDIOC_*` 命令宏都在这里。`bufs[]`/`blen[]` 用 static 全局是为 DQBUF 后按 `buf.index` 快速索引到对应映射地址。

**（2）打开设备 + 查询能力**

```c
const char *dev = argc > 1 ? argv[1] : "/dev/video-camera0";
int fd = open(dev, O_RDWR);    // 阻塞打开；O_NONBLOCK 会让 DQBUF 无帧时立即返回 EAGAIN
struct v4l2_capability cap;
ioctl(fd, VIDIOC_QUERYCAP, &cap);
printf("driver=%s card=%s\n", cap.driver, cap.card);
```

支持命令行传节点路径，默认 `/dev/video-camera0`。`QUERYCAP` 拿驱动名/card 名，用来核实打开的是不是 rkisp（这一步实测输出 `driver=rkisp card=rkisp-vir0` 之类）。生产代码还应检查 `cap.device_caps & V4L2_CAP_VIDEO_CAPTURE_MPLANE`，确认支持多平面采集。

**（3）设置格式（本板最关键的修正点）**

```c
struct v4l2_format fmt; memset(&fmt, 0, sizeof fmt);
fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;   // ← 单平面版这里是 VIDEO_CAPTURE，本板会失败
fmt.fmt.pix_mp.width = W;
fmt.fmt.pix_mp.height = H;
fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
fmt.fmt.pix_mp.num_planes = 1;                    // NV12 常用单 plane
if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0) { perror("S_FMT"); return 1; }
printf("fmt %ux%u\n", fmt.fmt.pix_mp.width, fmt.fmt.pix_mp.height);
```

- `memset` 清零是必须的好习惯，避免结构体里的保留字段有随机值导致驱动拒绝。
- **多平面三处不同于单平面**：`fmt.type` 用 `*_MPLANE`、格式联合体用 `fmt.pix_mp`（不是 `fmt.pix`）、buffer 里要带 `planes[]`。这正是笔记批次 6 强调的本板修正。
- `S_FMT` 是"协商"不是"命令"——驱动可能把 640x480 改成它实际支持的值，所以紧接着 `printf` 回读实际宽高（实测回读仍是 640x480，说明设置成功）。

**（4）申请缓冲 + mmap 映射 + 入队**

```c
struct v4l2_requestbuffers req; memset(&req, 0, sizeof req);
req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
req.memory = V4L2_MEMORY_MMAP;    // 内核分配、mmap 到用户态；另有 USERPTR/DMABUF
req.count = NBUF;                 // 申请 4 个
ioctl(fd, VIDIOC_REQBUFS, &req);

for (i = 0; i < NBUF; i++) {
    struct v4l2_buffer b; memset(&b, 0, sizeof b);
    struct v4l2_plane planes[VIDEO_MAX_PLANES]; memset(planes, 0, sizeof planes);
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    b.memory = V4L2_MEMORY_MMAP;
    b.index = i;                  // 查第 i 块
    b.m.planes = planes;          // 多平面必须给 planes 数组
    b.length = 1;                 // 数组元素数 = 1（单 plane）
    ioctl(fd, VIDIOC_QUERYBUF, &b);
    blen[i] = b.m.planes[0].length;
    bufs[i] = mmap(NULL, blen[i], PROT_READ|PROT_WRITE, MAP_SHARED,
                   fd, b.m.planes[0].m.mem_offset);   // 用 mem_offset 做映射偏移
    ioctl(fd, VIDIOC_QBUF, &b);   // 映射后立即入队，让驱动有 buffer 可写
}
```

- `V4L2_MEMORY_MMAP`：由驱动在内核态分配 DMA 缓冲，`mmap` 映射到用户态。这是零拷贝的基础——帧数据由 DMA 直接写进这块内存，应用读它不需要再 `read()` 拷贝一次。
- `QUERYBUF` 返回每块 buffer 在设备内存中的 `m.mem_offset` 和 `length`，`mmap` 的第五个参数必须用 `mem_offset`（不是普通文件的 offset）。
- **每块 buffer 映射后马上 `QBUF` 入队**，4 块都入队后才 `STREAMON`，否则开流时队列是空的会立即报错。

**（5）开流 + 取帧循环**

```c
enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
ioctl(fd, VIDIOC_STREAMON, &type);    // 开流：DMA 开始工作

FILE *fp = fopen("/userdata/cap.nv12", "wb");
for (f = 0; f < 30; f++) {
    struct v4l2_buffer b; memset(&b, 0, sizeof b);
    struct v4l2_plane planes[VIDEO_MAX_PLANES]; memset(planes, 0, sizeof planes);
    b.type = type; b.memory = V4L2_MEMORY_MMAP;
    b.m.planes = planes; b.length = 1;
    if (ioctl(fd, VIDIOC_DQBUF, &b) < 0) { perror("DQBUF"); break; }  // 阻塞等一帧
    fwrite(bufs[b.index], 1, W*H*3/2, fp);    // b.index 告诉是哪块 buffer
    ioctl(fd, VIDIOC_QBUF, &b);               // 必须还回，否则队列耗尽
}
printf("captured %d frames\n", f);
```

- `STREAMON`/`STREAMOFF` 的参数是 `enum v4l2_buf_type` 变量的地址，且所有 step 的 `type` 必须一致（全 MPLANE）。
- `DQBUF` 在阻塞模式下会一直等到有帧就绪；返回的 `b.index` 是关键——它指明"驱动填好了第几块"，据此用 `bufs[b.index]` 取到对应的用户态地址。
- **`DQBUF` 后必须 `QBUF` 还回**，这是循环的前提。忘了还回，4 块 buffer 很快全部"借给应用"，驱动无 buffer 可写，采集卡死。
- 这里 `fwrite` 只是把裸帧存盘；实际项目里这一步就是"把 NV12 帧指针喂给 OpenCV/MPP/RGA"的位置，因为是 mmap 地址，可以直接传给下游处理，零拷贝。

**（6）收尾**

```c
ioctl(fd, VIDIOC_STREAMOFF, &type);
for (i = 0; i < NBUF; i++) munmap(bufs[i], blen[i]);
close(fd);
```

先停流再解除映射再关 fd，顺序不能乱——流还在跑时 munmap 会导致 DMA 写已解除映射的内存（段错误或内核 oops）。

### 8.5 `cam_cap.py` 逐段解析（OpenCV 路线对照）

```python
cap = cv2.VideoCapture("/dev/video-camera0")   # 构造即尝试 open
if not cap.isOpened():
    cap = cv2.VideoCapture(23)                 # 软链失败退回数字节点
if not cap.isOpened():
    print("OPEN FAIL"); exit(1)
cap.set(cv2.CAP_PROP_FRAME_WIDTH, 640)         # 对应底层 VIDIOC_S_FMT
cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 480)
ret, frame = cap.read()                        # 内部封装了 REQBUFS/QBUF/STREAMON/DQBUF
if ret:
    cv2.imwrite("/userdata/cam_test.jpg", frame)  # frame 已是 BGR（OpenCV 内部做了 NV12→BGR）
    print("OK size=%dx%d" % (frame.shape[1], frame.shape[0]))
else:
    print("READ FAIL")
cap.release()                                  # 对应 STREAMOFF + munmap + close
```

| OpenCV 表层调用 | 底层 V4L2 动作 | 差异点 |
|---|---|---|
| `VideoCapture(path)` | `open` + `QUERYCAP` | 先试 GStreamer 后端，失败再回退 V4L2（这就是那堆警告的来源） |
| `cap.set(W/H)` | `VIDIOC_S_FMT` | 分辨率协商被封装，不能精细指定 pixelformat |
| `cap.read()` | `DQBUF` + `QBUF` | 返回的是 **BGR Mat**，已做 YUV→BGR 转换，不再是裸 NV12 |
| `cap.release()` | `STREAMOFF` + `munmap` + `close` | 自动完成 |

**两条路线取舍**：Python+OpenCV 三行搞定、适合快速验证算法；V4L2 直采拿到的是原始 NV12、零拷贝、能直接喂 MPP 编码——这就是为什么推流链路选 V4L2 而不是 OpenCV。

### 8.6 单平面 vs 多平面 API 对照表

| 环节 | 单平面（手册/RK3568 示例） | 多平面（本板 RV1126B 必须用） |
|---|---|---|
| buffer type | `V4L2_BUF_TYPE_VIDEO_CAPTURE` | `V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE` |
| 格式字段 | `fmt.fmt.pix.width/height/pixelformat` | `fmt.fmt.pix_mp.width/height/pixelformat/num_planes` |
| buffer 平面 | `buf.m.offset` / `buf.length` | `buf.m.planes[i].m.mem_offset` / `.length`，`buf.length=平面数` |
| planes 数组 | 无 | `struct v4l2_plane planes[VIDEO_MAX_PLANES]` |
| 每帧大小 | `pix.bytesperline × height` | `plane_fmt[0].sizeimage`（NV12 单 plane = w×h×1.5） |
| 适用 | UVC 摄像头、老平台 | MIPI+ISP（rkisp）、本板 video23 |

判断用哪种的最终依据：`v4l2-ctl -d 节点 --list-formats-ext` 输出的 `Type:` 是 `Video Capture` 还是 `Video Capture Multiplanar`。

### 8.7 ioctl 错误排查表

| perror 输出 | 含义 | 排查方向 |
|---|---|---|
| `open: No such file` | 节点不存在 | `--list-devices` 重查节点号；软链 `video-camera0` 是否被删 |
| `open: Device or resource busy` | 设备被占用 | 是否有别的进程（QCamera/gst-launch）开着同一个节点；`fuser /dev/video23` |
| `S_FMT: Invalid argument` | 格式/type 非法 | 八成是用了单平面 type；或宽高/格式不在 `--list-formats-ext` 列表内 |
| `REQBUFS: Invalid argument` | 缓冲参数非法 | `req.type` 是否与 S_FMT 一致；`memory` 是否合法 |
| `mmap: Invalid argument` | 映射参数错 | `mem_offset` 是否来自多平面 `m.planes[0]`；`length` 是否为 0 |
| `DQBUF: Resource temporarily unavailable` | 非阻塞无帧 | 打开时带了 `O_NONBLOCK` 但无帧；改回阻塞或轮询 |
| `DQBUF` 之后卡死 | 队列耗尽 | 检查是否每次 DQBUF 后都 QBUF 还回 |

### 8.8 两份代码的关系一图收尾

```
cam_cap.py (Python)                v4l2_mplane_cap.c (C)
VideoCapture ─────────────────────> open + QUERYCAP
cap.set(W/H) ─────────────────────> S_FMT (MPLANE)
cap.read() ───────────────────────> REQBUFS + mmap + QBUF + STREAMON + DQBUF/QBUF
frame 是 BGR Mat                   bufs[k] 是裸 NV12
  │                                      │
  └─ imwrite 存 JPG                      └─ fwrite 存 NV12 raw
  快速验证算法/取流是否通                零拷贝、接 MPP 编码的入口
```



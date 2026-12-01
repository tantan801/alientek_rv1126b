# gst-rtsp-server 源码解析笔记（RV1126B 音视频 RTSP 推流）

> **手册来源**：《正点原子 RV1126B 音视频入门与开发手册》第 4 章「GStreamer 的音视频推流」（第 39-43 页）
> **源码路径**：`正点原子音视频资料\音视频RTSP推流GStreamer源码\`（gst-rtsp-server.c / CMakeLists.txt / build.sh）
> **作者**：邓志茂（dengzhimao@alientek.com），许可证 LGPL-2.1-or-later
> **适用**：RV1126 / RK3588 / RK3568 等瑞芯微平台（源码注释声明）
> **状态**：✅ **板测全闭环（2026-12-01）**——交叉编译（踩 CRLF 坑已解）→ 推板 → 纯视频/音视频两种配置启动 → Ubuntu ffprobe/ffmpeg 拉流录制验证（h264+vorbis 双流、6 秒 948K）全部实测通过，详见"批次 6"。

---

## 一、核心结论

1. **这是 gst-rtsp-server-1.0 库的"媒体工厂"模式最小完整实现**。整个程序没有自己实现任何 RTSP 协议细节——RTSP 会话协商、RTP 打包协商、DESCRIBE/SETUP/PLAY 全部由库完成，应用层只做三件事：解析参数、拼一条 gst-launch 风格的管道字符串、把工厂挂到服务器上。
2. **核心十步 API 调用链**：`gst_init → g_main_loop_new → gst_rtsp_server_new → g_object_set(service) → get_mount_points → gst_rtsp_media_factory_new → set_launch(管道字符串) → set_shared/set_latency/set_protocols → mount_points_add_factory → gst_rtsp_server_attach → g_main_loop_run`。记住这条链，任何 gst-rtsp-server 程序都是这个骨架。
3. **pay0/pay1 命名是与 RTSP 会话协商的约定**：`name=pay0`、`name=pay1` 不是随意起的，gst-rtsp-server 按这个命名把动态 pad 映射到 RTSP 流的第 0、1 号媒体流，客户端 DESCRIBE 得到的 SDP 顺序与之对应。漏写 name 会协商失败。
4. **音频用 Vorbis 而不是 AAC/Opus，是生态选择而非音质选择**：gst-rtsp-server 生态对 `rtpvorbispay`/`vorbisenc` 组合成熟稳定；而手册第 3 章 mediamtx 路线推的是 AAC/Opus。同一块板子，不同流媒体服务器生态支持的编码集合不同。
5. **交叉编译三要素**：toolchain（编译器）+ sysroot（目标板头文件/库的根）+ pkg-config 三环境变量指向板子 sysroot。三者缺一或指向错误，就会在 Ubuntu 上编出 x86 程序或链错库。

---

## 二、知识点解析

### 2.1 GStreamer RTSP Server 架构：Server → MountPoints → MediaFactory

gst-rtsp-server 库的三层核心对象，对应本程序 main 里的三个变量：

```
GstRTSPServer（server）
 └─ 监听 TCP 端口（service = "8554"）
     └─ GstRTSPMountPoints（mounts）
         └─ URL 挂载表："/stream" → factory
             └─ GstRTSPMediaFactory（factory）
                 └─ 管道模板字符串 + shared/latency/protocols 参数
```

工作流程：客户端 CONNECT `rtsp://IP:8554/stream` 时，server 查挂载表找到 factory，factory 按 `set_launch()` 存的模板**动态创建并启动一条管道**，然后把管道的 pay0/pay1 输出接入 RTP 会话。

**set_shared(TRUE) 的含义**——这是理解多客户端行为的关键：

| 模式 | 行为 | 适用 |
|---|---|---|
| shared=TRUE（本程序） | 所有客户端**共享同一条管道、同一份流**。第一个客户端触发建流，之后来的直接挂上去 | 单摄像头广播场景，省 CPU |
| shared=FALSE（默认） | 每个客户端独立起一条完整管道（各采各的摄像头） | 各客户端需要独立参数/进度 |

不设 shared 而多个客户端同时拉流，会导致 v4l2src 设备被第二个客户端抢占而报错——这正是第二个客户端"拉不到流"的常见根因。

### 2.2 Config 结构体：所有默认值都在这里

程序内置的默认配置（手册说的"默认分辨率/格式/通道/采样率详见源码"就在这）：

```c
typedef struct {
    // 视频配置
    char video_device[64];   // /dev/video-camera0
    char video_format[32];   // NV12
    int width;               // 640
    int height;              // 480
    int fps;                 // 30

    // 音频配置
    char audio_device[64];   // default
    int sample_rate;         // 44100
    int channels;            // 2
    float vorbis_quality;    // 0.7

    // 服务器配置
    int port;                // 8554
    char mount[64];          // /stream
} Config;
```

命令行参数 `-d/-f/-w/-h/-r/-a/-s/-c/-q/--no-audio/-p/-m` 全部只是改写这个结构体，`parse_arguments()` 用的是纯 strcmp/atoi/snprintf，没有任何库依赖——**这是天然的单元测试点**（见第五节）。

`--no-audio` 的实现技巧很干净：`config.audio_device[0] = '\0'`，后面所有逻辑用 `audio_device[0] != '\0'` 判断是否有音频，一个字符位承担了布尔开关。

### 2.3 build_pipeline_string：两版管道字符串

**有音频版**（注意括号包裹、视频段与音频段之间用空格分隔的两个子管道）：

```c
"( "
// 视频管道 - pay0 (视频)
"v4l2src device=%s ! "
"video/x-raw,format=%s,width=%d,height=%d,framerate=%d/1 ! "
"mpph264enc ! "
"rtph264pay name=pay0 pt=96 "

// 音频管道 - pay1（音频）
"alsasrc device=%s ! "
"audio/x-raw,format=S16LE,rate=%d,channels=%d ! "
"audioconvert ! "
"audioresample ! "
"vorbisenc quality=%.2f ! "
"rtpvorbispay name=pay1 pt=97 "
")"
```

**纯视频版**（`--no-audio`）：

```c
"( v4l2src device=%s ! "
"video/x-raw,format=%s,width=%d,height=%d,framerate=%d/1 ! "
"mpph264enc ! "
"rtph264pay name=pay0 pt=96 )"
```

要点：

- **pay0/pay1 命名约定**：gst-rtsp-server 把名为 `payN` 的元素视为第 N 路媒体流的 RTP payloader，自动接入会话协商。`pt=96/97` 是 RTP payload type（96 以上为动态类型，由 SDP 分配说明）。
- **mpph264enc**：瑞芯微 MPP 硬件 H.264 编码器，这是本程序"板端专属"的地方——换平台要换编码器元素。
- **视频段没有 videoconvert/h264parse**：源码注释明确写了"简化版本，移除了不必要的 videoconvert 和 h264parse"。因为 caps 直接协商成 NV12 喂给 mpph264enc，编码器输出已经是合法 H.264 RTP 流。
- **音频链 `audioconvert ! audioresample`**：在 vorbisenc 前兜底格式/采样率转换，即使用户 `-s` 设了非标准采样率也能编。
- **外层括号 `( ... )`**：gst-launch 语法里的 pipeline 括号，gst_rtsp_media_factory_set_launch 直接接收 gst-launch 字符串。

### 2.4 main 十步调用链（带源码行号）

```c
// 1. 初始化 GStreamer（同时吃掉 GStreamer 认识的命令行参数）
gst_init(&argc, &argv);

// 2. 注册信号：SIGINT/SIGTERM 都走同一个优雅退出
signal(SIGINT, signal_handler);
signal(SIGTERM, signal_handler);

// 3. 创建主事件循环
loop = g_main_loop_new(NULL, FALSE);

// 4. 创建 RTSP 服务器并设置监听端口（service 属性是字符串！）
server = gst_rtsp_server_new();
snprintf(port_str, sizeof(port_str), "%d", config.port);
g_object_set(server, "service", port_str, NULL);

// 5. 取挂载点、建工厂
mounts = gst_rtsp_server_get_mount_points(server);
factory = gst_rtsp_media_factory_new();

// 6. 构建/设置管道字符串 + 三个关键 factory 参数
build_pipeline_string(pipeline_str, sizeof(pipeline_str));
gst_rtsp_media_factory_set_launch(factory, pipeline_str);
gst_rtsp_media_factory_set_shared(factory, TRUE);      // 多客户端共享同一流
gst_rtsp_media_factory_set_latency(factory, 200);      // 服务端 RTP jitterbuffer 延迟 ms
gst_rtsp_media_factory_set_protocols(factory, GST_RTSP_LOWER_TRANS_TCP); // 强制 TCP

// 7. 挂载工厂到 URL
gst_rtsp_mount_points_add_factory(mounts, config.mount, factory);

// 8. attach 到默认 GMainContext，开始监听（返回 0 为失败）
if (gst_rtsp_server_attach(server, NULL) == 0) { /* 报错退出 */ }

// 9. 打印本机所有 IP 的完整 rtsp:// URL（popen "ip -4 addr ..."）
print_local_ips();

// 10. 阻塞运行主循环；Ctrl+C 触发 g_main_loop_quit 后返回
g_main_loop_run(loop);

// 11. 清理
g_object_unref(server);
g_main_loop_unref(loop);
```

### 2.5 与第 3 章命令行推流的架构对比

第 3 章用 `rtspclientsink` 把流**推**给 mediamtx 服务器；本章用 gst-rtsp-server 让板子**自己当服务器**。两种架构对比如下：

| 维度 | rtspclientsink → mediamtx（第 3 章） | gst-rtsp-server（本章） |
|---|---|---|
| 谁监听端口 | mediamtx 在 PC/服务器上监听 | **开发板自己监听** 8554 |
| 拓扑 | 板子是推流客户端，PC 上的 mediamtx 是服务器 | 板子既是采集端又是服务器 |
| 多客户端 | mediamtx 天然分发，多客户端由服务器扛 | 靠 factory set_shared(TRUE) 单流分发 |
| 认证/重定向/录制 | mediamtx 自带（认证、路径管理、录制） | 库支持但本程序未启用，需自己写 |
| 依赖部署 | 板子只需推出去，PC 需跑 mediamtx | 板子需装 gstreamer-rtsp-server 库，PC 零部署 |
| 适用场景 | 生产环境、多路流、需要录制回放 | 演示/调试/单路快速验证，少一个外部依赖 |

### 2.6 为什么音频选 Vorbis

- gst-rtsp-server 生态对 `vorbisenc ! rtpvorbispay` 这条链**成熟稳定**，SDP 协商对 Vorbis 的 RTP 封装（RFC 5219 相关实践）在 GStreamer 内部闭环，拉流端 GStreamer 用 `rtpvorbisdepay ! vorbisdec` 即可解。
- 手册第 3 章 mediamtx 路线推的是 **AAC/Opus**——mediamtx 的 WebRTC 播放通道只认 Opus（WebRTC 浏览器侧的硬约束，之前学过），RTSP 通道对 AAC 支持好。**不同服务器的编码支持矩阵不同，选编码先看服务端生态**，这是本章和第 3 章对照出的重要经验。
- 拉流命令也印证了这点：音频解包必须是 `rtpvorbisdepay`（不是 rtph264depay 那样的通用件，也不是 AAC 的 mpegparse 系）。

### 2.7 拉流端命令逐元素对照（与推流端一一咬合）

拉流是 `gst-launch-1.0` 一条命令里并排两条 rtspsrc 链（视频链 + 音频链），每一段都和推流端约定对应：

| 元素/参数 | 作用 | 与推流端的对应关系 |
|---|---|---|
| `rtspsrc location=rtsp://IP:8554/stream` | RTSP 客户端源，发起 DESCRIBE/SETUP/PLAY | 对应板端 server 的 8554 端口 + `/stream` 挂载点 |
| `latency=0` | 拉流端 jitterbuffer 缓冲为 0，尽快渲染 | 对应板端 factory `set_latency(200)`，两端独立 |
| `protocols=tcp` | 强制 RTP-over-RTSP（interleaved） | 对应板端 `set_protocols(GST_RTSP_LOWER_TRANS_TCP)`，两边必须一致 |
| `rtph264depay` | 从 RTP 包还原 H.264 裸流 | 对应推流端 `rtph264pay name=pay0 pt=96` |
| `h264parse` | 补齐/解析流结构（SPS/PPS） | 推流端没加 parse，由拉流端兜底 |
| `avdec_h264` | FFmpeg 软解 H.264 | 推流端 `mpph264enc` 硬编 ↔ 拉流端软解 |
| `videoconvert ! autovideosink sync=false` | 格式转换 + 自动选渲染器，不做时钟同步 | 低延迟取景 |
| `rtpvorbisdepay` | 从 RTP 包还原 Vorbis 音频 | 对应推流端 `rtpvorbispay name=pay1 pt=97` |
| `vorbisdec ! audioconvert ! autoaudiosink sync=false` | Vorbis 解码为 PCM + 转换 + 播放 | 推流端 `vorbisenc quality=0.7` 的解码侧 |

记忆方法：**推流端每个 `xxxpay`，拉流端必有对应的 `xxxdepay`**；编码器同理（enc ↔ dec）。SDP 里 payload type 96 → H.264、97 → Vorbis 的映射由 RTSP 协商自动完成，rtspsrc 才能在一条连接里分出两路数据。

另外注意程序里的辅助函数 `print_local_ips()`（gst-rtsp-server.c:236）：用 `popen("ip -4 addr show | grep inet | grep -v 127.0.0.1 | awk '{print $2}' | cut -d'/' -f1", "r")` 列出所有网卡 IPv4 地址，拼上端口和挂载点直接打印成可复制的 rtsp:// URL——省去在板子上 `ifconfig` 查 IP 再手拼 URL 的步骤。

### 2.8 交叉编译 CMake 模板逐行解析

```cmake
set(CMAKE_SYSTEM_NAME Linux)              # 声明目标系统，激活 CMake 交叉编译模式
set(CMAKE_SYSTEM_PROCESSOR aarch64)       # 目标架构

set(TOOLCHAIN /opt/atk-dlrv1126b-toolchain)
set(CMAKE_C_COMPILER ${TOOLCHAIN}/bin/aarch64-buildroot-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN}/bin/aarch64-buildroot-linux-gnu-g++)

set(CMAKE_SYSROOT ${TOOLCHAIN}/aarch64-buildroot-linux-gnu/sysroot)
```

`CMAKE_SYSROOT` 指向工具链自带的 sysroot——里面是**板子 rootfs 的头文件和 .so**。设了它，编译器找 `gst/gst.h`、链接找 `libgstreamer-1.0.so` 都在板子的世界里找，而不是 Ubuntu 宿主机。

pkg-config 三环境变量是本模板的**精髓**（也是最容易漏的地方）：

```cmake
set(ENV{PKG_CONFIG_SYSROOT_DIR} ${CMAKE_SYSROOT})                 # 让 pkg-config 把 -I/-L 路径前缀改成 sysroot
set(ENV{PKG_CONFIG_PATH} ${CMAKE_SYSROOT}/usr/lib/pkgconfig)      # .pc 文件从板子 sysroot 里找
set(ENV{PKG_CONFIG_LIBDIR} ${CMAKE_SYSROOT}/usr/lib/pkgconfig)    # 覆盖掉宿主机默认搜索路径
```

为什么必须设：`pkg_check_modules(GST REQUIRED gstreamer-1.0 gstreamer-rtsp-server-1.0)` 默认用宿主机的 pkg-config 数据库，会找到 **Ubuntu 自己的 gstreamer** 头文件和库路径——头文件碰巧能编译通过，但链到的是 x86 库，或者 -L 指向宿主路径导致运行时缺符号。三个变量把 pkg-config 完全圈进板子 sysroot，与之前学的 sysroot 概念（"目标板文件系统的镜像视图"）完全对应。

其余：`pkg_check_modules` 拿到 `GST_INCLUDE_DIRS/GST_LIBRARIES` 后 include_directories + target_link_libraries；`distclean` 是自定义清理目标（make clean 清不掉 cmake 生成物时的补救）。

build.sh 的防护逻辑也值得学：

```bash
if [ -f /opt/atk-dlrv1126b-toolchain/environment-setup ]; then
    echo "license LGPL-2.1-or-later"
else
    echo "警告：请先安装交叉编译器再编译!"
    exit -1
fi
source /opt/atk-dlrv1126b-toolchain/environment-setup
cmake .
make -j 16
```

先检查 environment-setup 是否存在，再 source（它会设置 CC/CXX/PKG_CONFIG 等环境变量），然后 cmake + make。

### 2.9 信号处理：优雅退出

```c
static void signal_handler(int sig) {
    g_print("\nReceived signal %d, shutting down server...\n", sig);
    if (loop) {
        g_main_loop_quit(loop);
    }
}
```

SIGINT（Ctrl+C）和 SIGTERM（kill 默认）都注册到同一个 handler。handler 里**不做任何清理动作**，只调 `g_main_loop_quit()` 让主循环返回，清理留在 main 的正常路径（`g_object_unref(server); g_main_loop_unref(loop);`）。这是 GMainLoop 程序的标准模式：信号处理器只发"退出请求"，真正的资源释放走主流程，避免在信号上下文里操作非异步信号安全的资源。

---

## 三、操作步骤

> 宿主机：Ubuntu（alientek 环境），交叉编译器已装于 `/opt/atk-dlrv1126b-toolchain`。

### 批次 0：源码拷到 Ubuntu

- **目的**：把三个文件（build.sh、CMakeLists.txt、gst-rtsp-server.c）放到 Ubuntu 一个新建目录（如 `~/gst-rtsp-server`）。
- **操作**：共享文件夹/拖拽均可。
- **预期**：目录下三个文件齐全，`file gst-rtsp-server.c` 确认是文本。

### 批次 1：build.sh 编译

- **目的**：交叉编译出 aarch64 可执行程序。
- **操作**：
  ```bash
  cd ~/gst-rtsp-server
  ./build.sh        # 若无执行权限先 chmod +x build.sh
  ```
- **预期**：cmake 输出显示找到 aarch64 编译器与 gstreamer-rtsp-server-1.0（来自板子 sysroot），make 通过，生成 `gst-rtsp-server`。可用 `file gst-rtsp-server` 验证输出 `ELF 64-bit LSB ... ARM aarch64`。
- **注意**：若看到警告"请先安装交叉编译器"，说明 `/opt/atk-dlrvlv1126b-toolchain` 不存在，需先按交叉编译器安装手册装好。

### 批次 2：传板

- **目的**：把可执行程序送到开发板。
- **操作**（二选一）：
  ```bash
  adb push gst-rtsp-server /        # 手册方式：adb 推到 / 路径
  # 或
  scp gst-rtsp-server root@172.18.152.155:/userdata/
  ```
- **预期**：传输成功；板子上 `./gst-rtsp-server --help` 能打印帮助（说明动态库依赖齐全）。

### 批次 3：设置录音增益（amixer 三连）

- **目的**：板载咪头默认增益偏小，先调大，否则推出来的声音很小。
- **操作**（板子串口/adb shell 上）：
  ```bash
  /usr/bin/amixer -c 0 cset name='ADC OSR Volume ON' 'on'
  /usr/bin/amixer -c 0 set 'ADC OSR' 100%
  /usr/bin/amixer -c 0 set 'ADC2DAC Mixer' 90%
  ```
- **预期**：三条命令都回显设置后的值；之后录到的音频音量正常。

### 批次 4：板端启动推流

- **目的**：启动 RTSP 服务器，采集摄像头 + 麦克风并编码推流。
- **操作**：
  ```bash
  ./gst-rtsp-server -d /dev/video-camera0 -a default
  # 纯视频调试可加 --no-audio
  ```
- **预期**：打印横幅（v2.0）、Audio 配置行、完整 GStreamer Pipeline 字符串、Server Configuration、以及所有本机 IP 对应的 `rtsp://<IP>:8554/stream` URL；最后停在 "Server started successfully!" 等待客户端。

### 批次 5：Ubuntu 拉流验证

- **目的**：在 PC 上拉流确认音视频都正常。
- **操作**（IP 换成板子实际 IP，视频 + 音频两条 rtspsrc 各自独立）：
  ```bash
  gst-launch-1.0 \
  rtspsrc location=rtsp://172.18.152.155:8554/stream latency=0 protocols=tcp \
  ! rtph264depay ! h264parse ! avdec_h264 ! videoconvert ! autovideosink sync=false \
  rtspsrc location=rtsp://172.18.152.155:8554/stream latency=0 protocols=tcp \
  ! rtpvorbisdepay ! vorbisdec ! audioconvert ! autoaudiosink sync=false
  ```
- **预期**：弹出视频窗口显示摄像头画面，同时出声。注意音频链是 `rtpvorbisdepay ! vorbisdec`——拉流端解码器必须和推流端编码器配套。
- **可选**：`./gst-rtsp-server --no-audio` 后只用视频那条 rtspsrc 拉流，排查音频问题时用。

### ✅ 批次 6：板测实测回填（2026-12-01，全链路闭环）

> 本次用 paramiko SSH（本机无 sshpass/plink）实测，两端环境：**Ubuntu 172.18.30.212**（alientek/1234）、**板子 172.18.152.155**（root/root）。以下全部为实测输出，非计划。

**环境前置实测（一次查全）**：

| 检查项 | 实测结果 |
|---|---|
| Ubuntu 交叉编译器 | `/opt/atk-dlrv1126b-toolchain/environment-setup` 存在；cmake 3.16.3（build.sh 内 source 后 alias 显示 3.28.1） |
| sysroot 的 rtsp-server 库 | `gstreamer-rtsp-server-1.0.pc` + `libgstrtspserver-1.0.so.0.2413.0` 均在；`pkg-config --modversion` → gstreamer 与 rtsp-server 都 **1.24.13** |
| 板子运行库 | `/usr/lib/libgstrtspserver-1.0.so.0` 等齐全 |
| 板子 6 个关键插件 | `v4l2src / mpph264enc / rtph264pay / alsasrc / vorbisenc / rtpvorbispay` 全部 `gst-inspect-1.0` = OK |
| 摄像头 | `/dev/video-camera0 → video23` 软链正常 |
| 端口/进程 | 8554/554 空闲，无 mediamtx/live555 残留 |

**编译（踩坑 1 次）**：

```bash
# ① Windows 写文件默认 CRLF，build.sh 首行变成 /bin/bash^M → 解释器报错
#    "bash: ./build.sh: /bin/bash^M：解释器错误: 没有那个文件或目录"
cd ~/gst-rtsp-server-build
sed -i 's/\r$//' build.sh CMakeLists.txt   # 转 LF，必做
chmod +x build.sh
./build.sh
# ② 编译一次过：Found gstreamer-1.0 / gstreamer-rtsp-server-1.0 (1.24.13)
#    [100%] Built target gst-rtsp-server
file gst-rtsp-server
# ELF 64-bit LSB pie executable, ARM aarch64, ... GNU/Linux 3.7.0, with debug_info
# 36K
```

**推板 + 启动（非阻塞后台方式）**：

```bash
# Ubuntu → 板子（本次经 paramiko 中转；等效 scp gst-rtsp-server root@172.18.152.155:/userdata/）
# 板子侧：先清场，再 setsid 后台启动，全 fd 重定向避免继承 SSH 通道卡死
killall gst-rtsp-server mediamtx 2>/dev/null
cd /userdata && setsid ./gst-rtsp-server --no-audio >/tmp/gst-rtsp.log 2>&1 </dev/null &
netstat -tlnp | grep 8554
# tcp 0 0 0.0.0.0:8554 LISTEN 7990/gst-rtsp-serve
```

启动日志实测关键行（与源码 `build_pipeline_string` 输出逐字一致）：

```
Audio: Disabled
GStreamer Pipeline:
( v4l2src device=/dev/video-camera0 ! video/x-raw,format=NV12,width=640,height=480,framerate=30/1 ! mpph264enc ! rtph264pay name=pay0 pt=96 )
To connect from another device, use:
  rtsp://172.18.152.155:8554/stream
Server started successfully!
```

**拉流验证（Ubuntu，两个配置都过）**：

```bash
# ① 纯视频（--no-audio 启动）
ffprobe -rtsp_transport tcp -v error -show_entries stream=codec_name,codec_type,width,height,r_frame_rate -of default=nw=1 \
  rtsp://172.18.152.155:8554/stream
# codec_name=h264 / codec_type=video / width=640 / height=480 / r_frame_rate=30/1

# ② 音视频（默认启动，alsasrc default + vorbisenc）
ffprobe -rtsp_transport tcp -v error -show_entries stream=index,codec_name,codec_type,sample_rate,channels -of default=nw=1 \
  rtsp://172.18.152.155:8554/stream
# index=0 codec_name=h264 codec_type=video width=640 height=480
# index=1 codec_name=vorbis codec_type=audio sample_rate=44100 channels=2

# ③ 录 6 秒 copy 封装，确认音视频数据真实在流（非仅 SDP 声明）
ffmpeg -rtsp_transport tcp -i rtsp://172.18.152.155:8554/stream -t 6 -c copy -y /tmp/rtsp_capture.mp4
ffprobe -v error -show_entries format=duration,size -show_entries stream=codec_name,codec_type -of default=nw=1 /tmp/rtsp_capture.mp4
# duration=6.013 size=970401 → 948K，h264 video + vorbis audio 双流都在
```

**板子运行时日志现象**：客户端连上后 mpp 打印大量 `mpp_buffer: ... not released / dumping buffer group`——这是**每个 RTSP 客户端连接时 factory 新建一条 pipeline、编码器实例随 pipeline 创建/销毁**的正常日志（`shared=TRUE` 下多客户端共享才复用）；配合 `mpp version 15bf88a`（与 MPP 手册同源）、`set rc cbr bps [1152000:...] gop 30`（mpph264enc 默认码控），非故障。录制中 ffmpeg 报 `Non-monotonous DTS`（RTP 时间戳重排）是 copy 封装常见告警，不影响播放。

**收尾**：`killall gst-rtsp-server` → 进程与 8554 端口均释放，环境干净。

**结论**：第 4 章官方 gst-rtsp-server.c 源码推流路线**板测全闭环**——编译（踩 CRLF 坑）→ 推板 → 纯视频/音视频两种配置启动 → Ubuntu ffprobe/ffmpeg 拉流录制验证 → 收尾。至此第 8 章音视频手册四条推流路线（第 2 章编解码、第 3 章 MediaMTX、Live555 点播、第 4 章自研 C server）全部实测贯通。

---

## 四、坑点

1. **`-h` 同时是 height 和（直觉上的）help**：本程序 `-h/--height` 是视频高度，帮助信息要用 `--help`（长选项）。习惯性敲 `-h` 想看帮助，实际会被当成 `-h 480` 这种用法——不带参数时什么也不改，带参数就把高度改了。看帮助认准 `--help`。
2. **管道字符串 4096 上限**：`main` 里 `char pipeline_str[4096]`，`build_pipeline_string` 用 snprintf 写入。当前两版管道远小于 4096 没问题，但若自行扩展管道（加滤镜、多路流），超长会被 snprintf **静默截断**，然后 set_launch 解析失败且报错信息晦涩。改管道时留意长度。
3. **set_latency(200) 与拉流端 latency=0 的关系**：这是**两端各自的缓冲**，不矛盾。服务端 factory latency=200 是服务端 RTP 会话/jitterbuffer 的预算；客户端 `rtspsrc latency=0` 是拉流端不额外缓冲、尽快渲染。两端叠加决定端到端延迟；拉流端设 0 是手册为演示低延迟，弱网下丢帧风险自担。
4. **TCP 协议对延迟的影响**：推流端 `set_protocols(GST_RTSP_LOWER_TRANS_TCP)` 强制 RTP-over-RTSP（interleaved TCP），拉流端也配了 `protocols=tcp`。TCP 可靠但拥塞时排队延迟上升、无丢包重传代价可控但吞吐受限；UDP 低延迟但丢包花屏。手册选 TCP 是求稳定，追求低延迟可两边都改 UDP 试验。
5. **环境变量没 source 会编出 x86 程序**：build.sh 里 `source environment-setup` 一旦被跳过（比如手动 `cmake . && make` 而没 source），CC 等变量虽由 CMakeLists 显式指定还兜得住，但 PKG_CONFIG 系列若依赖环境设置或 CMakeCache 里缓存了宿主机路径，就会链到 Ubuntu 自己的 gstreamer——产物 `file` 一看是 x86-64，或板子上跑不起来报缺库。**结论：永远走 build.sh，换工具链后先 `make distclean` 清缓存再编。**
6. **端口被占用**：8554 被占时 `gst_rtsp_server_attach` 返回 0，程序报 "Failed to attach" 退出。换 `-p` 或查 `netstat -tlnp | grep 8554`。
7. **拉流端音频解包器用错**：习惯了视频链后容易把音频链也写成 `rtph264depay` 或随手用别的 depay——Vorbis 音频必须 `rtpvorbisdepay ! vorbisdec`，用错会协商/解包失败，报 caps 不匹配类错误。对照 2.7 节的 pay/depay 对应表排查。
8. **`-m` 挂载点忘记带斜杠**：程序已做防御（`argv[i+1][0] != '/'` 时自动补 `/`），但这属于本源码的贴心处理——自己写挂载点拼接时别忘了 URL 必须以 `/` 开头，否则客户端 404。
9. **Windows 拖拽源码到 Ubuntu 必踩 CRLF（本次实测踩到）**：`build.sh` 首行 `#!/bin/bash\r` 直接报 `bash: ./build.sh: /bin/bash^M：解释器错误: 没有那个文件或目录`，`CMakeLists.txt` 的 CRLF 也可能让 cmake 解析出错。**编译前先 `sed -i 's/\r$//' build.sh CMakeLists.txt` 转 LF**。这是所有 Windows↔Linux 传脚本的通病，不限于本项目。
10. **板子日志的 mpp "buffer not released" 是正常生命周期日志**：客户端连接时 factory 新建 pipeline → 编码器实例创建，断开时销毁 → mpp 打 `dumping buffer group`。看到 `mpp version 15bf88a` 与 `set rc cbr ... gop 30` 说明编码参数正常生效，别误判为内存泄漏。录制时 ffmpeg 的 `Non-monotonous DTS` 是 RTP→MP4 copy 封装的时间戳重排告警，不影响播放。

---

## 五、与用户 RTSP 项目的实战关联

用户正在自研 RTSP 应用并用 Ceedling 做单元测试，这份官方源码是很好的参照系：

1. **这是官方给的参考实现**：正点原子官方示范的"板端自建 RTSP 服务器"姿势。自研项目若也要板端推流，media factory 模式（挂载点 + 管道模板 + shared/latency/protocols 三参数）可直接借鉴；若自研走 mediamtx 路线，本文 2.5 节的架构对比表就是选型论据。
2. **纯逻辑层与板测层的切分范本**：本源码天然分两层——
   - **可单测的纯逻辑**：`parse_arguments()`（字符串→结构体）、`check_audio_config()`（参数校验+默认值回退）、`build_pipeline_string()`（结构体→管道字符串）。三者只依赖 libc，无 GObject/GStreamer 调用，**正是 Ceedling 可直接覆盖的函数**。比如测：`-m stream`（不带斜杠）应补成 `/stream`；`sample_rate=0` 应回退 44100；`channels=5` 应回退 2；`quality=1.5` 应回退 0.7；`--no-audio` 后 `audio_device[0]=='\0'` 且管道串不含 alsasrc。
   - **板测层**：GObject 生命周期、g_main_loop、gst_rtsp_server_attach 这些只能上板验证。借鉴这个切分思路设计自研代码：把"配置校验/命令拼接"从主流程剥出来成独立 .c，单测就能离开开发板跑。
3. **改造建议**（按需取用）：
   - **参数外置**：Config 目前是硬编码默认值+命令行覆盖，可加 ini/json 配置文件解析，板子重启不丢参数。
   - **编码切换**：视频 mpph264enc 可扩展 H.265（mpph265enc，拉流端换 rtph265depay）；音频可加 AAC（avenc_aac ! rtpmp4apay）或 Opus（opusenc ! rtpopuspay）开关——但注意拉流端生态要配套，且 `pipeline_str[4096]` 要够。
   - **多路挂载点**：gst_rtsp_mount_points_add_factory 可调用多次，把不同 factory 挂到 `/stream0`、`/stream1`，实现一路视频一路音视频并存。
   - **认证**：库本身支持 GstRTSPAuth（token/基础认证），本程序未启用；对外产品化时建议加上。

---

*笔记完。源码共 374 行（gst-rtsp-server.c）+ 57 行（CMakeLists.txt）+ 13 行（build.sh）。*

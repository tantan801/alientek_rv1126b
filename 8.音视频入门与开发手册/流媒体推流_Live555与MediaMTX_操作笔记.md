# 流媒体推流：Live555 与 MediaMTX

> 来源：《正点原子 RV1126B 音视频入门与开发手册》第 3 章（第 22-38 页），全手册核心章节。
> 手册示例 IP 为 192.168.6.119，本文统一替换为实际开发板 IP **172.18.152.155**，请按你板子的实际 IP 修改。

---

## 一、核心结论

1. **MediaMTX 是协议转换枢纽**：一份输入（RTSP 推流），多协议输出（RTSP / RTMP / HLS / WebRTC），只做封装转换、不转码，延迟毫秒级、CPU 占用小。板端推一次流，PC 端可用 RTSP、ffplay、浏览器 WebRTC 三种方式同时拉。SDK `atk_dlrv1126b_linux6.1_sdk_release_v1.0.1` 已出厂自带 `/usr/bin/mediamtx`。
2. **RTSP 推流核心元素链**：`v4l2src（采集）→ mpph264enc（硬件编码，gop/bps）→ h264parse（config-interval=-1 循环发 SPS/PPS）→ rtspclientsink（推到服务器，protocols=tcp）`。这四环是"板端推流+服务器转发"架构的标准骨架。
3. **WebRTC 不支持 AAC，必须用 Opus**：WebRTC 规范（IETF/W3C 制定）不含 AAC 解码器，且 AAC 有专利授权问题，Opus 开源免专利。推 AAC 音频的流在 http://172.18.152.155:8889/camera/ 网页上只有画面没有声音；想网页有声，音频必须改推 `opusenc`。
4. **GOP/SPS/PPS 决定"秒开"**：`gop=30`（30fps 下约 1 秒一个关键帧）让新观众最迟 1 秒内等到关键帧开始解码；`config-interval=-1` 循环发送 SPS/PPS，解决"中途加入拉流黑屏"的问题。
5. **Live555 是 buildroot 官方标准包，不是手工移植**：SDK 的 `buildroot/package/live555/` + 配置开关 `BR2_PACKAGE_LIVE555=y` 让构建时自动下载源码、交叉编译、装进 rootfs。板子上的 `/usr/bin/live555MediaServer` 和 4 个 `.so` 就是这条链路的产物，无需你手动交叉编译。

---

## 二、知识点解析

### 2.1 推流 vs 点播：两种完全不同的模型

| | Live555（live555MediaServer） | MediaMTX |
|---|---|---|
| 模型 | **点播机**：当前目录下的 `.264/.265/.mkv/.mp3` 等文件，通过 `rtsp://板IP/<文件名>` 拉取播放 | **实时转发**：接收推流并即时分发给多个拉流端 |
| 数据来源 | 已存在的磁盘文件（点播） | 摄像头实时采集推流（直播） |
| 协议 | 仅 RTSP | RTSP/RTMP/HLS/WebRTC 等，且可互相转换 |
| 定位 | 演示、测试、学 RTSP/RTP 协议底层 | 生产可用的轻量流媒体服务器 |

Live555 是历史悠久、偏向底层的 C++ 流媒体库，是 RTSP/RTP/RTCP 的"标准"开源实现，轻量但功能简单，适合学习协议原理；MediaMTX（原 rtsp-simple-server）是单一 Go 二进制文件，YAML 配置驱动，"一推多拉"、协议转换，是本章实战主角。

> 实际生产中，国产 **ZLMediaKit** 使用率和知名度远超两者，是安防监控/大规模直播的首选"重型武器"；MediaMTX 则胜在极致简单。8889 端口的 WebRTC 页面只是单向播放器，双向通信建议学习 ZLMediaKit（https://github.com/ZLMediaKit/ZLMediaKit）。

### 2.1.1 Live555 是怎么进 SDK 的：buildroot 标准包移植链路（实测查证 2026-12-01）

一句话结论：**不是谁手工把 live555 交叉编译后拷进板子的，而是 SDK 的构建系统 buildroot 按官方包配方自动完成的。** SDK 里同时存在 buildroot 与 yocto 两条构建路线，当前 `alientek_rv1126b` 系统走的是 buildroot，下面这条链路就是全部真相：

```
buildroot/package/live555/Config.in   ← 包定义（bool 开关，依赖 C++ 工具链）
buildroot/package/live555/live555.mk  ← 构建配方（版本/源码地址/configure/make/install）
        ↑ 被 buildroot/package/Config.in:1963 source 进来
        ↓ 配置开关 BR2_PACKAGE_LIVE555=y（在 output/alientek_rv1126b/.config 中打开）
buildroot/dl/live555/live.2024.05.15.tar.gz   ← 下载的源码包（694KB，已缓存本地）
        ↓ 解压
buildroot/output/alientek_rv1126b/build/live555-2024.05.15/  ← 源码树 + 交叉编译产物
        ↓ make install
output/alientek_rv1126b/target/usr/bin/   ← 装进目标 rootfs 的可执行文件
output/alientek_rv1126b/target/usr/lib/   ← 装进目标 rootfs 的动态库
output/alientek_rv1126b/host/aarch64-buildroot-linux-gnu/sysroot/  ← staging 头文件+库+pkgconfig（给别人链接用）
```

**关键版本与依赖（读 `live555.mk` 得出）**：

| 项 | 值 | 说明 |
|---|---|---|
| 版本 | `LIVE555_VERSION = 2024.05.15` | live555 按发布日期命名版本，对应库 `libliveMedia.so.112.1.2`（板端实测一致） |
| 源码地址 | `https://download.videolan.org/pub/contrib/live555` | 官方在 videolan 的镜像，`live.2024.05.15.tar.gz` |
| 许可证 | LGPL-3.0+ | 注意是 LGPL 不是 GPL，源码注释已澄清 |
| 编译方式 | `genMakefiles linux-with-shared-libraries` | live555 自带"生成 Makefile"脚本，不走 autotools/cmake |
| 交叉工具链 | `TARGET_CC` / `TARGET_CXX` 注入 config 文件 | 这行就是"移植"的本质——把编译器指向 aarch64 交叉编译器 |
| 依赖 | `BR2_INSTALL_LIBSTDCPP`（C++ 工具链），可选 openssl | 本板 `.config` 是 `BR2_PACKAGE_OPENSSL=y`（且 `FORCE_LIBOPENSSL=y`），所以 mk 走 openssl 分支：拉 `host-pkgconf + openssl` 依赖，给 liveMedia 库与 console 程序链上 openssl（支持 RTSPS over TLS 等）。若没开 openssl，mk 会自动加 `-DNO_OPENSSL` |

**SDK 里相关文件清单（实测）**：

| 位置 | 内容 |
|---|---|
| `buildroot/package/live555/{Config.in,live555.mk,live555.hash}` | 包配方三件套（已拉回本地 `live555_SDK构建文件/` 存档） |
| `buildroot/dl/live555/live.2024.05.15.tar.gz` | 源码包缓存 |
| `buildroot/output/alientek_rv1126b/.config` | `BR2_PACKAGE_LIVE555=y`（**开关在这里**，主系统开） |
| `buildroot/output/alientek_rv1126b_recovery/.config` | `# BR2_PACKAGE_LIVE555 is not set`（recovery 系统没开） |
| `buildroot/output/alientek_rv1126b/build/live555-2024.05.15/` | 编译中间产物（含 `mediaServer/`、`proxyServer/`、`hlsProxy/`、`testProgs/` 源码与 `.o`） |
| `buildroot/output/alientek_rv1126b/target/usr/bin/` | `live555MediaServer`、`live555HLSProxy`、`live555ProxyServer`、`testOnDemandRTSPServer` |
| `buildroot/output/alientek_rv1126b/target/usr/lib/` | `libliveMedia.so.112.1.2`、`libUsageEnvironment.so.3.2.0`、`libBasicUsageEnvironment.so.2.1.0`、`libgroupsock.so.30.2.0` |
| `yocto/meta-openembedded/meta-oe/recipes-multimedia/live555/live555_20210824.bb` | Yocto 路线的旧版配方（2021.08.24），当前不用，别改错地方 |

**板子侧验证**（`/usr/bin/`、`/usr/lib/` 实测存在，与 target 目录一一对应）：`live555MediaServer`、`testOnDemandRTSPServer`、`libliveMedia.so.112` 都在。

**如果你想自己重新构建/改版本**：

```bash
# 在 SDK 根目录，进 buildroot 图形配置
cd /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot
make alientek_rv1126b_defconfig      # 载入板级默认配置（内含 BR2_PACKAGE_LIVE555=y）
make menuconfig
# Target packages ---> Networking applications ---> [*] live555
# 单独重编该包：
make live555
```

改版本只需动 `buildroot/package/live555/live555.mk` 的 `LIVE555_VERSION` 与 `live555.hash` 里的 sha256（改完 `make live555-dirclean && make live555`）。**但注意**：官方镜像和板级 `.config` 已经帮你做好这一切，日常使用根本不需要重新编译——直接用板子上现成的二进制即可。

### 2.2 RTSP 推流元素链逐个解析

```
v4l2src device=/dev/video-camera0
    → video/x-raw,format=NV12,width=640,height=480,framerate=30/1   （原始帧约束）
    → mpph264enc gop=30 bps=6000000                                  （MPP 硬件编码）
    → h264parse config-interval=-1                                   （循环发参数集）
    → rtspclientsink location=rtsp://127.0.0.1:8554/camera protocols=tcp
```

- **v4l2src**：Video4Linux2 采集组件，从 `/dev/video-camera0` 取摄像头原始帧；NV12 是 YUV420 半平面格式，IMX415 最高可推 4K（3840x2160）。
- **mpph264enc**：Rockchip MPP 硬件 H.264 编码器，不吃 CPU。
  - `gop=30`：关键帧间隔 30 帧。**为什么影响秒开**：解码器必须从关键帧（IDR）开始才能解码，H.264 的 P/B 帧依赖前面的帧。观众中途加入时，最快也要等到下一个关键帧才能出画面，GOP 越短，等待越短——30fps + gop=30 意味着最迟约 1 秒出图。GOP 太长则"黑屏等待"时间不可控；太短则码率膨胀、画质下降。
  - `bps=6000000`：6Mbps 视频码率。
- **h264parse config-interval=-1**：**为什么解决中途拉流黑屏**：SPS/PPS 是解码所需的参数集，默认只在流开始时发一次。中途加入的观众错过了 SPS/PPS，即使等到关键帧也无法解码，表现为黑屏。`config-interval=-1` 让参数集随每个关键帧循环发送，任何时刻加入的观众都能立即拿到解码所需的全部信息。
- **rtspclientsink**：RTSP 客户端输出组件，把编码后的流"推"到服务器。`location` 是板子本地回环地址（服务器就跑在板子上）；`protocols=tcp` 强制 TCP 传输，可靠性高于 UDP（局域网内 TCP 开销可接受）；推流方向也可加 `latency=0` 最小化缓冲。

### 2.3 RTSP / RTMP / HLS / WebRTC 四协议对比

| 协议 | 端口 | 典型延迟 | 常用容器/封装 | 适用场景 |
|---|---|---|---|---|
| RTSP | 8554（MediaMTX 配置） | 低（亚秒~1s） | RTP 裸流（无容器） | 安防监控、IPC 标准、低延迟拉流 |
| RTMP | 1935（标准端口） | 1~3s | FLV（flvmux streamable=true） | 直播推流、网页播放、社交媒体，兼容性好 |
| HLS | 8888 | 数秒~10s+ | TS / fMP4（hlsVariant: fmp4 为现代低延迟格式） | 移动端播放、CDN 分发，兼容性最好但延迟高 |
| WebRTC | 8889 | 毫秒级（最低） | 浏览器内（RTP over SCTP/DTLS） | 网页实时播放、监控后台，浏览器免插件 |

本章所有推流地址都指向 `127.0.0.1`（板子本地），因为 MediaMTX 就运行在板子上；拉流地址则换成板子的局域网 IP `172.18.152.155`。

### 2.4 AAC vs Opus 深度对比（WebRTC 为何"偏心"Opus）

WebRTC 标准由 IETF 和 W3C 共同制定，早期就选定了 Opus 作为默认音频编码；AAC 有专利授权问题，Opus 开源免专利。MediaMTX 的 WebRTC 仅支持 **AV1, VP9, VP8, H264, Opus, G722, G711**——AAC 一概不收。

| 指标 | AAC | Opus |
|---|---|---|
| 延迟 | 20~100ms，实时语音会有不同步感 | 5~65ms，满足实时交互 |
| 带宽适应 | 通常固定比特率，不能动态调整 | 6~510kbps 宽范围自适应，按网络状况智能调节 |
| 抗丢包 | 错误恢复弱，丢包易中断/劣化 | 内置 FEC（前向纠错）+ PLC（丢包隐藏），专为不可靠网络设计 |
| 语音优化 | 通用编码，语音优化一般；音乐质量好 | 针对语音深度优化，清晰度/可懂度更佳 |

结论：WebRTC 场景（以语音传输为核心、网络不可靠、要求极低延迟）下 Opus 全面占优；AAC 的音乐编码优势在此场景属于次要因素。

### 2.5 延时优化三板斧

1. **latency=0**：rtspsrc/rtspclientsink 的零延迟模式，最小化 jitterbuffer 缓冲。
2. **protocols=udp**：拉流时改用 UDP，省去 TCP 重传/握手的等待（推流方向手册仍用 TCP 保可靠）。
3. **sync=false**：渲染端禁用时钟同步，视频解码后立即渲染，不等音频时间戳。
4. ffplay 侧加 `-fflags nobuffer -flags low_delay`，效果等价。

三招叠加，实时摄像头流延时可压到肉眼难以察觉的水平。

---

## 三、操作步骤

> 网络约定：开发板 IP = `172.18.152.155`，Ubuntu 与板子同一局域网。板端命令在开发板串口/SSH 执行，拉流命令在 Ubuntu 执行。

### 批次 0：MediaMTX 检测与配置（板端）

目的：确认出厂系统自带 MediaMTX，并写入多协议配置。

```bash
ls /usr/bin/mediamtx
```

预期：能列出 `/usr/bin/mediamtx`。若没有，需更新 SDK 到 `atk_dlrv1126b_linux6.1_sdk_release_v1.0.1`，或从网盘 A 盘 `08、系统镜像\01、Linux_buildroot系统镜像\update.img` 烧写最新镜像。

先备份原配置：

```bash
cp /etc/mediamtx.yml /etc/mediamtx.yml-bak
```

然后将以下内容覆盖到 `/etc/mediamtx.yml`（**YAML 对缩进极其敏感，camera 前面是 2 个空格，sourceOnDemand 前面是 4 个空格**）：

```yaml
rtspAddress: ":8554"       # RTSP 协议，监听 8554 端口
rtmpAddress: ":1935"       # RTMP 协议，监听 1935 端口（标准端口）
hlsVariant: fmp4           # 使用 fMP4 格式（现代 HLS，支持低延迟）
hlsAddress: ":8888"        # HLS 协议，监听 8888 端口
webrtcAddress: ":8889"     # WebRTC 协议，监听 8889 端口
rtsp: yes                  # 启用 RTSP 服务
rtmp: yes                  # 启用 RTMP 服务
webRTC: yes                # 启用 WebRTC 服务（HLS 默认启用，无需单独开关）
paths:
  camera:                  # 流路径名称（前 2 空格）
    sourceOnDemand: no     # 一直保持连接（前 4 空格）
    disablePublisherOverride: yes   # 禁止推流覆盖
    readUser: viewer       # 播放用户名
    readPass: viewer123    # 播放密码
```

更多配置项可查看备份文件 `/etc/mediamtx.yml-bak`。

### 批次 1：启动 MediaMTX 服务（板端）

```bash
mediamtx /etc/mediamtx.yml &
```

目的：后台运行流媒体服务器。
预期：无报错即成功。若报错，检查 `/etc/mediamtx.yml` 缩进格式（最常见就是 camera/sourceOnDemand 的空格数不对）。

**实测输出（2026-12-01，板端）**：
```
[1] 1982
2026/12/01 14:29:23 INF MediaMTX v1.7.0
2026/12/01 14:29:23 INF configuration loaded from /etc/mediamtx.yml
2026/12/01 14:29:23 INF [RTSP] listener opened on :8554 (TCP), :8000 (UDP/RTP), :8001 (UDP/RTCP)
2026/12/01 14:29:23 INF [RTMP] listener opened on :1935
2026/12/01 14:29:23 INF [HLS] listener opened on :8888
2026/12/01 14:29:23 INF [WebRTC] listener opened on :8889 (HTTP), :8189 (ICE/UDP)
2026/12/01 14:29:23 INF [SRT] listener opened on :8890 (UDP)
```
五行 `listener opened` = 五个协议全部起来的铁证，对应源码 `core.createResources` 里 new 的各 server。注意几个**配置里没写但自动开的默认端口**：RTSP 的 UDP/RTP `:8000` + RTCP `:8001`（所以低延时拉流能用 UDP）、WebRTC 的 ICE/UDP `:8189`、SRT `:8890`（我们没写 srtAddress，走默认）。这印证"一推多拉"架构：一份推流进来，五个协议出口同时待命。

> 排错小记：① `cd /usr/bin/mediamtx` 报 `Not a directory`——`/usr/bin/mediamtx` 是**可执行文件不是目录**，别 cd 进去，直接 `ls -l /usr/bin/mediamtx` 看即可。② 若第一次 `cat > file << EOF` 没出现 `>` 续行符而是直接回了命令文本，说明 heredoc 没生效（粘贴时换行丢了），重敲一遍即可。

### 批次 2：视频 RTSP 推流 + 拉流

板端推流（先测 640x480，IMX415 也可推 4K）：

```bash
gst-launch-1.0 v4l2src device=/dev/video-camera0 \
! video/x-raw,format=NV12,width=640,height=480,framerate=30/1 \
! mpph264enc gop=30 bps=6000000 ! h264parse config-interval=-1 \
! rtspclientsink location=rtsp://127.0.0.1:8554/camera protocols=tcp
```

Ubuntu 拉流（未优化延时，带认证；没配播放用户名密码就去掉 `viewer:viewer123@`）：

```bash
gst-play-1.0 rtsp://viewer:viewer123@172.18.152.155:8554/camera
gst-play-1.0 rtsp://172.18.152.155:8554/camera
```

预期：Ubuntu 弹出 640x480 实时画面（约 1 秒内出图）。**不建议用 VLC 拉流**：一是无法调整延时，实时摄像头流延时较大；二是有时打不开流。

**实测（2026-12-01，两种拉流都通过）**：
- `gst-play`：装完 `gstreamer1.0-libav/bad/ugly` 后打印 `正在播放` + `Pipeline is live` + `Redistribute latency...`，画面弹出。最后一行 `ERROR Output window was closed for ...` **是关闭播放窗口触发的正常退出，不是故障**（xvimagesink 检测到窗口关闭）；`到达播放列表结尾` 同属正常收尾。
- `ffplay -rtsp_transport tcp ...`：`Input #0, rtsp ... Video: h264 (High), yuv420p, 640x480, 30 fps` + 运行中 `vq=222KB` 队列稳定 → 画面正常。**ffplay 自带解码，不依赖 GStreamer 插件，是拉流验证首选**。
- 这次印证坑点 8：第一次 gst-play 报 `Missing decoder: H.264 (High Profile)` 时流已经到了 Ubuntu（有 codec_data），装 libav 后立刻能解。

### 批次 3：低延时拉流（Ubuntu）

```bash
gst-launch-1.0 rtspsrc \
location="rtsp://viewer:viewer123@172.18.152.155:8554/camera" \
latency=0 protocols=udp ! rtph264depay ! h264parse \
! avdec_h264 ! videoscale ! videoconvert \
! autovideosink sync=false
```

预期：画面延迟明显下降（挥手几乎同步）。

### 批次 4：WebRTC 网页观看

浏览器输入（按实际板 IP 修改）：

```text
http://172.18.152.155:8889/camera/
```

或直接带认证访问：`http://viewer:viewer123@172.18.152.155:8889/camera/`

预期：弹出认证框，填用户名 `viewer`、密码 `viewer123`，网页显示摄像头画面。**注意：此时推的音频若是 AAC，网页会没有声音**（见批次 8 解决）。

### 批次 5：视频 RTMP 推流 + ffplay 拉流

板端推流（RTMP 在直播场景更常见，兼容性好，适合网页播放和社交媒体平台）：

```bash
gst-launch-1.0 v4l2src device=/dev/video-camera0 \
! video/x-raw,format=NV12,width=640,height=480,framerate=30/1 \
! mpph264enc gop=30 \
! h264parse \
! flvmux streamable=true \
! rtmpsink location='rtmp://127.0.0.1:1935/camera'
```

Ubuntu 用 ffplay 拉流（未优化 / 优化延时）：

```bash
ffplay 'rtmp://172.18.152.155:1935/camera?user=viewer&pass=viewer123'
ffplay 'rtmp://172.18.152.155:1935/camera'   # 无用户名密码时
ffplay -fflags nobuffer -flags low_delay \
'rtmp://172.18.152.155:1935/camera?user=viewer&pass=viewer123'
```

预期：ffplay 播出实时画面；同一份流也可用 RTSP/WebRTC 方式拉（参考批次 3/4），体现 MediaMTX 的协议转换。

**板测实测（2026-12-01，RTMP 视频推流 + ffplay 拉流通过）**：

Ubuntu ffplay 拉流输出（低延时版命令）：
```
Input #0, flv, from 'rtmp://172.18.152.155:1935/camera?user=viewer&pass=viewer123':
  Duration: N/A, start: 13.000000, bitrate: N/A
  Stream #0:0: Video: h264 (High), yuv420p(progressive), 640x480, 30.30 fps, 30 tbr, 1k tbn, 60 tbc
56.05 M-V: -0.015 fd=   1 aq=    0KB vq=    0KB sq=    0B f=0/0
```

解读（三个印证点）：
1. `Input #0, flv` —— RTMP 协议用 **FLV 容器**承载，正对应板端 `flvmux streamable=true`；和 RTSP 拉流显示 `Input #0, rtsp` 是同一份 H.264 码流的不同封装。这是 MediaMTX「只换封装、不转码」的运行时铁证。
2. `Video: h264 (High), yuv420p, 640x480, 30.30 fps` —— 与 RTSP 拉流（30 fps）码流参数完全一致（只是 FLV 时间戳基准 `1k tbn` 算出来是 30.30），说明两种协议拉的是**同一份流**。
3. `?user=viewer&pass=viewer123` 写在 URL **query string** 里 —— RTMP 的认证传参方式，和 RTSP 的 `viewer:viewer123@host` 不同；两种都读我们配置的 readUser/readPass。

结合 RTSP 那次 `gst-play` / `ffplay` 都出画面，本次 RTMP 也出画面 → 第 3 章「一推多拉」的 RTSP、RTMP 两条主路径全部实测打通。

### 批次 6：音视频 RTMP 推流（AAC 版）

先开录音增益（板载咪头默认增益较小，三连执行）：

```bash
/usr/bin/amixer -c 0 cset name='ADC OSR Volume ON' 'on'
/usr/bin/amixer -c 0 set 'ADC OSR' 100%
/usr/bin/amixer -c 0 set 'ADC2DAC Mixer' 90%
```

板端推流（`-e` 在流结束时发 EOS；flvmux 命名为 mux，音视频两路都挂到 mux 上）：

```bash
gst-launch-1.0 -e \
v4l2src device=/dev/video-camera0 ! \
video/x-raw,format=NV12,width=640,height=480,framerate=30/1 ! \
mpph264enc gop=30 ! \
h264parse config-interval=-1 ! flvmux name=mux ! \
rtmpsink location=rtmp://127.0.0.1:1935/camera \
alsasrc device="default" ! \
audio/x-raw,format=S16LE,rate=48000,channels=2 ! \
audioconvert ! audioresample ! \
avenc_aac bitrate=128000 ! \
aacparse ! mux.
```

Ubuntu ffplay 拉流（RTMP / RTSP 均可）：

```bash
ffplay -fflags nobuffer -flags low_delay \
'rtmp://172.18.152.155:1935/camera?user=viewer&pass=viewer123'
ffplay -fflags nobuffer -flags low_delay 'rtsp://viewer:viewer123@172.18.152.155:8554/camera'
```

Ubuntu 用 GST 拉音视频流（视频、音频两条分支同时拉）：

```bash
gst-launch-1.0 rtspsrc \
location="rtsp://viewer:viewer123@172.18.152.155:8554/camera" \
latency=0 \
protocols=udp \
! rtph264depay \
! h264parse \
! queue \
! avdec_h264 \
! videoscale \
! videoconvert \
! autovideosink sync=false \
rtspsrc \
location="rtsp://viewer:viewer123@172.18.152.155:8554/camera" \
latency=0 \
! rtpmp4gdepay \
! aacparse \
! avdec_aac \
! queue \
! audioconvert \
! autoaudiosink sync=false
```

预期：ffplay/GST 都能听到现场声音、看到画面。但 **WebRTC 网页（8889）依旧无声**——AAC 过不了 WebRTC 这一关。

**板测实测（2026-12-01，音视频 RTMP 推流 AAC 版通过）**：

Ubuntu ffplay 拉流输出对比（两次）——第一次是切流前残留的纯视频流，第二次是音视频合流后的流：
```
# 第一次（纯视频，只有一条流）
Input #0, flv, from 'rtmp://172.18.152.155:1935/camera?user=viewer&pass=viewer123':
  Stream #0:0: Video: h264 (High), yuv420p(progressive), 640x480, 30.30 fps, 30 tbr, 1k tbn, 60 tbc
  56.05 M-V: -0.015 fd=   1 aq=    0KB vq=    0KB sq=    0B f=0/0

# 第二次（音视频合流，多出 Audio 流 —— 关键）
Input #0, flv, from 'rtmp://172.18.152.155:1935/camera?user=viewer&pass=viewer123':
  Duration: N/A, start: 8.050000, bitrate: N/A
    Stream #0:0: Video: h264 (High), yuv420p(progressive), 640x480, 30.30 fps, 29.97 tbr, 1k tbn, 60 tbc
    Stream #0:1: Audio: aac (LC), 48000 Hz, stereo, fltp
  24.21 A-V: -0.018 fd=   1 aq=    0KB vq=   14KB sq=    0B f=0/0
```

解读：
1. **`Stream #0:1: Audio: aac (LC), 48000 Hz, stereo`** —— 音频流真的进到了 RTMP 封装里，印证 `alsasrc → audioconvert → avenc_aac → aacparse → mux` 这条音频支路打通，也印证 `flvmux name=mux` 把音视频两路合成了一条 FLV 流（对应 mux 的两个输入 pad）。
2. 两次流对比：第一次只有 Video（是切流前残留的旧纯视频推流），第二次 Video+Audio——正好演示了坑点 10：切流时要注意旧推流是否停掉，否则拉到的是旧流。
3. `A-V: -0.018` 是音视频时钟差（负 18ms），绝对值很小说明音画同步良好；`aq=0KB vq=14KB` 是刚起播瞬时值，不代表无声。

### 批次 7：音视频 RTSP 推流（AAC 版）

管道结构：视频源→视频处理→queue→mux. ；音频源→音频处理→queue→mux. ；rtspclientsink 作为多路复用器收两路。

板端推流：

```bash
gst-launch-1.0 -e \
v4l2src device=/dev/video-camera0 ! \
video/x-raw,format=NV12,width=640,height=480,framerate=30/1 ! \
mpph264enc gop=30 ! \
h264parse config-interval=-1 ! \
queue ! mux. \
alsasrc device="default" ! \
audio/x-raw,format=S16LE,rate=48000,channels=2 ! \
audioconvert ! audioresample ! \
avenc_aac bitrate=128000 ! \
aacparse ! \
queue ! mux. \
rtspclientsink name=mux location=rtsp://127.0.0.1:8554/camera \
protocols=tcp latency=0
```

Ubuntu 拉流同批次 6（ffplay 低延时 / gst-launch 音视频双分支）。预期：RTSP/RTMP 拉流有声有画；WebRTC 网页仍无声（音频是 AAC）。

### 批次 8：Opus 版推流——让 WebRTC 网页有声音

与批次 7 唯一的区别：音频编码从 `avenc_aac` 换成 `opusenc bitrate=64000`（aacparse 一并去掉）。

板端推流：

```bash
gst-launch-1.0 -e \
v4l2src device=/dev/video-camera0 ! \
video/x-raw,format=NV12,width=640,height=480,framerate=30/1 ! \
mpph264enc gop=30 ! \
h264parse config-interval=-1 ! \
queue ! mux. \
alsasrc device="default" ! \
audio/x-raw,format=S16LE,rate=48000,channels=2 ! \
audioconvert ! audioresample ! \
opusenc bitrate=64000 ! \
queue ! mux. \
rtspclientsink name=mux location=rtsp://127.0.0.1:8554/camera \
protocols=tcp latency=0
```

Ubuntu ffplay 拉流：

```bash
ffplay -fflags nobuffer -flags low_delay 'rtsp://viewer:viewer123@172.18.152.155:8554/camera'
```

Ubuntu GST 拉流（音频分支解包器换成 Opus 专用：`rtpopusdepay ! opusdec`）：

```bash
gst-launch-1.0 rtspsrc \
location="rtsp://viewer:viewer123@172.18.152.155:8554/camera" \
latency=0 \
protocols=udp \
! rtph264depay \
! h264parse \
! queue \
! avdec_h264 \
! videoscale \
! videoconvert \
! autovideosink sync=false \
rtspsrc \
location="rtsp://viewer:viewer123@172.18.152.155:8554/camera" \
latency=0 \
! rtpopusdepay \
! opusdec \
! queue \
! audioconvert \
! autoaudiosink sync=false
```

预期：浏览器打开 `http://172.18.152.155:8889/camera/`（viewer/viewer123），网页右下角出现音量标记，网页端能听到板端声音（不同浏览器显示界面略有差异，手册用的是 Chrome）。

**板测实测（2026-12-01，Opus 版推流通过——三协议推流全部闭环）**：

Ubuntu ffplay 拉 RTSP（关键证据）：
```
Input #0, rtsp, from 'rtsp://viewer:viewer123@172.18.152.155:8554/camera':
  Metadata:
    title           : Session streamed with GStreamer
  Duration: N/A, start: 0.000000, bitrate: N/A
    Stream #0:0: Audio: opus, 48000 Hz, stereo, fltp
    Stream #0:1: Video: h264 (High), yuv420p(progressive), 640x480, 30 fps, 29.83 tbr, 90k tbn, 60 tbc
[rtsp] max delay reached. need to consume packet
[rtsp] RTP: missed 3 packets
  10.91 A-V:  0.014 fd=   8 aq=    0KB vq=    2KB sq=    0B f=0/0
```

Ubuntu ffplay 拉 RTMP（同一次 Opus 推流经 MediaMTX 转出的 RTMP）：
```
Input #0, flv, from 'rtmp://172.18.152.155:1935/camera?user=viewer&pass=viewer123':
  Stream #0:0: Video: h264 (High), yuv420p(progressive), 640x480, 30.30 fps, 30 tbr, 1k tbn, 60 tbc
  44.18 M-V: -0.007 fd=   1 aq=    0KB vq=    0KB sq=    0B f=0/0
```

解读：
1. **`Stream #0:0: Audio: opus, 48000 Hz, stereo`** —— Opus 音轨成功进入 RTSP 流，这是本批核心目标（AAC 版只有 `Stream #0:1: Audio: aac`，Opus 版换成了 opus 编码）。ffplay 解码器列表里有 `--enable-libopus`（ffmpeg 4.2.7 编译配置），所以能直接解。
2. **流序变化**：Opus 版是 Audio 在 `#0:0`、Video 在 `#0:1`（AAC 版是 Video #0:0、Audio #0:1）——SDP 里媒体行的顺序由 GStreamer 推流端 mux 挂接顺序决定，不影响播放。
3. **`RTP: missed 3 packets` / `max delay reached`** —— 偶发丢包告警，来自 `latency=0` 低延时模式 + UDP/RTP 传输，缓冲极浅（笔记 2.5 延时三板斧的代价）。`A-V: 0.014`（14ms）说明音画仍同步；画面轻微马赛克是低延时的正常代价，追求稳定可把 `latency=0` 改成 `latency=50` 或推流端 UDP 改 TCP。
4. **RTMP 那边只看到 Video 没有 Audio** —— 这是 MediaMTX 转协议时的一种表现：Opus 在 RTMP/FLV 里不是标准音频编码（FLV 传统只认 AAC/MP3），MediaMTX 转出的 RTMP 可能不带 Opus 音轨。**结论**：想听声音用 RTSP（ffplay）或 WebRTC 网页；RTMP 推流场景用 AAC（批次 6）——两种编码各有适用协议，这正是笔记 2.4「AAC vs Opus 深度对比」的实战印证。

**至此第 3 章全闭环**：RTSP 视频推流、RTMP 视频推流、音视频(AAC)合流、音视频(Opus)合流四条路径全部实测通过，MediaMTX「一推多拉」架构（源码解析已落盘）在板子上完整验证。

### 附：无摄像头时的 Live555 点播测试

出厂系统自带 Live555，先确认：

```bash
ls /usr/bin/live555*
```

**板测实测（2026-12-01）**：三个二进制都在——`live555MediaServer`（22KB，点播服务器）、`live555HLSProxy`（26KB）、`live555ProxyServer`（14KB）；版本 **1.11（库 2024.05.15）**。帮助信息确认它按后缀识别文件类型（`.264/.265/.aac/.ac3/.amr/.dv/.m4e/.mkv/.mp3/.ts` 等）。

> **端口冲突坑**：Live555 MediaServer 默认也监听 **8554**，和 MediaMTX 的 RTSP 端口相同。跑 Live555 前必须**先停掉 mediamtx**（`killall mediamtx`，实测 PID 1982 仍占着 8554），否则启动报端口占用。用 `netstat -tlnp | grep 8554` 确认端口已释放。

live555MediaServer 是"点播机"：把 `.264/.265/.aac/.mkv/.mp3/.ts` 等后缀文件放在当前目录，即可用 `rtsp://板IP/<filename>` 拉流播放（帮助说明会列出全部支持后缀）。由于它位于 `/usr/bin/`（文件太多），先拷贝到独立目录：

```bash
mkdir /live555
cp /usr/bin/live555MediaServer /live555/
ls /live555/
```

没有摄像头时，用 GST 造一个约 10 秒的 H.264 测试文件：

```bash
cd live555/
gst-launch-1.0 videotestsrc pattern=smpte num-buffers=300 \
! video/x-raw,format=NV12,width=640,height=480 ! \
identity sleep-time=33333 ! mpph264enc ! h264parse ! \
filesink location=test.264
```

- `identity sleep-time=33333`：每帧延迟 33.333ms = 30fps。
- `pattern=smpte`：SMPTE 彩条测试图；可选 `snow`（雪花噪声）、`black`（黑屏）、`white`（白屏）、`red`（红屏）。
- **后缀必须是 `.264/.265` 而不是 `.h264/.h265`**，Live555 靠后缀识别文件类型。

然后运行 `./live555MediaServer`，在 Ubuntu 拉流（若 Ubuntu 没装 GST 先装插件）：

```bash
sudo apt-get install gstreamer1.0-plugins-base gstreamer1.0-plugins-bad \
gstreamer1.0-libav gstreamer1.0-plugins-good gstreamer1.0-plugins-ugly \
gstreamer1.0-pulseaudio
gst-play-1.0 rtsp://172.18.152.155/test.264
```

预期：播放 10 秒后结束，重新拉再执行一次即可。

**实测闭环（2026-12-01，root 登录，完整走通）**：

1. 停 mediamtx：`killall mediamtx` → 8554 释放。
2. 准备文件：板子现成的是 `test.h264`（后缀不对），`cp -f /userdata/test.h264 /userdata/test.264`（656K）。
3. 启动：root 下**直接绑 554 成功**，没退到 8554。日志 URL 前缀 `rtsp://172.18.152.155/<filename>`（无端口），`netstat` 见 `0.0.0.0:554` + `:::554` 监听。
4. Ubuntu 拉流验证：`ffprobe -rtsp_transport tcp -v error -show_entries stream=codec_name,width,height,r_frame_rate -of default=nw=1 rtsp://172.18.152.155:554/test.264` → `codec_name=h264 / width=640 / height=480 / r_frame_rate=30/1`，与源文件一致；省略 `:554` 的 URL 同样拉通。

> **重要修正**：因为 root 绑了 554，此时和 MediaMTX（8554）**不冲突**——不需要 `killall mediamtx`（我测试时停了它只是保险）。只有非 root 账号启动才会退到 8554 并撞车。详见坑点 11。

### 附2：在板子运行 Live555 的完整清单（照抄即可）

**目的**：把现成 H.264 文件用 Live555 做成 RTSP 点播，Ubuntu 拉流验证。前提：板子 `/usr/bin/live555MediaServer` 和 4 个 `.so` 都在（SDK 已装，前面探查已确认）。

板端执行（SSH root 登录）：

```bash
# 1. 确认程序与库齐全
ls -l /usr/bin/live555MediaServer /usr/lib/libliveMedia.so.112

# 2. 准备点播文件：后缀必须是 .264（不是 .h264）
cp -f /userdata/test.h264 /userdata/test.264
cd /userdata

# 3. 前台启动（先看日志确认绑哪个端口）——Ctrl+C 停止
/usr/bin/live555MediaServer
```

启动日志关键行（root 实测）：
```
LIVE555 Media Server
	version 1.11 (LIVE555 Streaming Media library version 2024.05.15).
Play streams from this server using the URL
	rtsp://172.18.152.155/<filename>     ← 无端口 = 绑了默认 554
Each file's type is inferred from its name suffix:
	".264" => a H.264 Video Elementary Stream file
	...
```

另开一个 SSH（或用当前板子）确认端口：

```bash
netstat -tlnp | grep -E '554|8554'   # root 看到 :554；非 root 看到 :8554
```

Ubuntu 拉流（按日志给的端口选）：

```bash
# root 版（554，可省略端口）
ffprobe -rtsp_transport tcp -v error -show_entries stream=codec_name,width,height -of default=nw=1 rtsp://172.18.152.155/test.264
ffplay -rtsp_transport tcp rtsp://172.18.152.155/test.264

# 非 root 版（8554）——把端口补上
ffplay -rtsp_transport tcp rtsp://172.18.152.155:8554/test.264
```

预期：ffprobe 打印 `codec_name=h264 / 640x480 / 30fps`；ffplay 播完自动结束（点播文件有限长）。

> 后台常驻启动（需要长期跑时）：`cd /userdata && nohup /usr/bin/live555MediaServer >/tmp/live555.log 2>&1 </dev/null &`——`</dev/null` 和 `>/tmp/...` 重定向很关键，否则进程继承 SSH 通道会导致会话卡住不返回。停止用 `killall live555MediaServer`。

---

## 四、坑点

1. **YAML 缩进敏感**：`camera:` 前面必须是 2 个空格，`sourceOnDemand:` 前面是 4 个空格。缩进错误 MediaMTX 启动直接报错——这是最常见的翻车点。改配置前先 `cp /etc/mediamtx.yml /etc/mediamtx.yml-bak` 备份。
2. **文件后缀 `.264` 不是 `.h264`**：Live555 按后缀识别文件类型，`.h264/.h265` 会被当成未知文件无法点播，保存编码文件时务必用 `.264/.265`。
3. **不建议用 VLC 拉流**：VLC 无法调整延时，实时摄像头流延时大；且有时打不开流。拉流统一用 `gst-play-1.0` / `gst-launch-1.0` / `ffplay`。
4. **WebRTC 网页无声 ≠ 板子坏了**：推 AAC 音频时，浏览器能识别到音频流的存在，但 WebRTC 规范不含 AAC 解码器，所以播不出来。必须改推 Opus（批次 8）。WebRTC 仅支持 AV1/VP9/VP8/H264/Opus/G722/G711。
5. **录音增益默认偏小**：推音频流之前必须先执行三连 amixer 指令打开 ADC OSR Volume ON、ADC OSR 100%、ADC2DAC Mixer 90%，否则录出来的声音很小。
6. **127.0.0.1 与局域网 IP 别混用**：推流地址里的 `rtsp://127.0.0.1:8554/...`、`rtmp://127.0.0.1:1935/...` 是**板子本地回环地址**——因为 MediaMTX 就跑在板子上，推流方和服务器在同一台机器。拉流地址才换成板子的局域网 IP `172.18.152.155`。把推流地址写成局域网 IP 通常也能通，但写成 127.0.0.1 更稳（不依赖网络配置）；反过来，在 Ubuntu 上用 127.0.0.1 拉流是拉不到的（那是 Ubuntu 自己）。
7. **手册示例 IP 与实际板 IP 不一致**：手册写 192.168.6.119，本文按实际板 172.18.152.155 替换；看手册截图或照抄命令时记得换成自己的 IP。开发板插路由器自动获取 IP。
8. **Ubuntu 拉流报 `Missing decoder: H.264 (High Profile)` ≠ 推流失败**：`gst-play-1.0` 输出"正在播放"并打印出 `codec_data`（SPS/PPS）说明 RTSP 连接、推流、服务器转发全通——流已经送到 Ubuntu 了，只是**播放端缺 H.264 解码插件**。实测 172.18.30.212 的 Ubuntu 20.04 只装了 `gstreamer1.0-plugins-base/good`，`avdec_h264`（在 libav 包里）没有。两个解决办法：① 最快——改用已装好的 `ffplay -rtsp_transport tcp rtsp://viewer:viewer123@172.18.152.155:8554/camera`（ffmpeg 4.2.7 自带 H.264 解码）；② 补插件——`sudo apt install gstreamer1.0-libav gstreamer1.0-plugins-bad gstreamer1.0-plugins-ugly` 后再用 gst-play。判断口诀：**看到 codec_data = 流没问题，只差解码器**。
9. **板子 IP 查询用 `ip -4 addr`，别用 `hostname -I`**：实测本板 BusyBox 版 `hostname -I` 返回空，`ip -4 addr show | grep 'inet '` 才准（当前 `172.18.152.155/16` dev eth0）。
10. **同一 path 同时只能有一个推流者——切流前必须先停旧推流**：配置里 `disablePublisherOverride: yes`（源码仍兼容的 deprecated 字段）禁止后来者覆盖旧推流。从纯视频推流切到音视频推流、或 RTSP 推流切 RTMP 推流时，若都推到 `camera` 这个 path，**必须先在旧推流窗口 Ctrl+C 停掉旧进程**，否则新推流会报 `publisher ... already exists` / 连不上。切换前用 `ps | grep gst-launch | grep -v grep` 确认没有残留推流进程。
11. **Live555 端口看登录身份：root 绑 554，非 root 才退 8554（实测修正）**：源码 `live555MediaServer.cpp` L42-47 先试特权端口 554，成功就用它，失败了才退 8554。**实测（2026-12-01）**：SSH 用 root 登录启动时，554 绑定成功，日志 URL 前缀是 `rtsp://172.18.152.155/<filename>`（无端口，即默认 554），`netstat` 看到 `0.0.0.0:554` 和 `:::554` 监听——此时**和 MediaMTX 的 8554 根本不冲突**！之前"必撞 8554"的说法只在**非 root**（如 alientek 用户、板子系统默认用户）下成立：绑不了 554 才退到 8554，这才和 MediaMTX 撞车。跑之前先看日志确认它绑哪个端口，再决定要不要 `killall mediamtx`。用 `netstat -tlnp | grep -E '554|8554'` 判断。
    - 拉流地址跟着端口走：root 版 `rtsp://172.18.152.155/test.264`（省略默认 554）或显式 `:554`；非 root 版才是 `:8554`。实测 root 版两种方式 ffprobe 都能拉通（`codec_name=h264, 640x480, 30fps`）。
12. **别去找"手工移植 Live555"的教程**：SDK 已把 live555 作为 buildroot 官方标准包集成，`BR2_PACKAGE_LIVE555=y` 打开后自动完成下载→交叉编译→安装（详见 2.1.1）。网上/陈超课程那种"下载源码、改 config.xxx、手工 make 交叉编译、cp 到板子"的流程，是给没有 buildroot/Yocto 的裸系统用的，在本 SDK 上属于重复劳动。真正值得关心的是开关有没有开、版本对不对（本板 2024.05.15）。
13. **Live555 的 HTTP 隧道端口与板载 nginx 抢 80（实测修正）**：启动日志最后一行 `(We use port 80 for optional RTSP-over-HTTP tunneling).)` 来自源码 `live555MediaServer.cpp` L95——逻辑是 `setUpTunnelingOverHTTP(80) || (8000) || (8080)`，**只有绑成功才打印 `We use port N`**，所以日志显示 80 说明它启动时确实绑到了 80。但实测（2026-12-01）本板 **80 端口归 nginx（PID 657，开机自启）**，live555 停掉后 80 仍是 nginx 在监听。结论：live555 的 HTTP 隧道默认抢 80，和板载 nginx 存在潜在端口竞争——**当前不影响 RTSP 主功能（RTSP 走 554），但别指望 RTSP-over-HTTP 隧道在本板稳定可用**。真要彻底关掉，改源码把 `setUpTunnelingOverHTTP` 那段去掉重编，或接受它。判断是否冲突用 `netstat -tlnp | grep ':80 '`。

---

## 五、与 RV1126B 实战关联

本篇正是"板端推流 + 服务器转发"架构的完整落地：

- **架构映射**：板端 GST 管道（采集→MPP 硬编→rtspclientsink）= 推流端；MediaMTX（8554/1935/8888/8889 四端口）= 转发服务器；Ubuntu/浏览器 = 多协议拉流端。做 RTSP 项目时，MediaMTX 就是现成的"服务器转发"那一环，一份输入（RTSP 推流）自动转出 RTSP/RTMP/HLS/WebRTC，客户端用什么协议都能伺候。
- **两条服务器路线的取舍**：
  - **外置 MediaMTX**：零开发成本，YAML 配置即用，天然支持多协议转换、播放认证（readUser/readPass）、一推多拉；缺点是多一个独立进程/部署单元，深度定制（如自定义信令、国标对接）受限。适合快速验证、演示、中小规模监控后台。
  - **自研 RTSP server 程序**（手册第 4 章源码路线）：协议逻辑自己掌控，可与应用业务深度耦合（如按需起停编码、自定义路径与鉴权），但 RTSP 会话管理、RTP 打包、参数集下发（等价于 config-interval=-1 的活）都要自己实现，工作量和踩坑面大得多。
  - 实战建议：项目原型期用 MediaMTX 快速跑通"推流转网页播放"全链路，验证编码参数（gop/bps/config-interval）；产品化时再评估是否值得自研或切换到 ZLMediaKit（国产主流、支持国标、有双向 WebRTC 示例）。
- **参数经验可直接迁移**：本篇调通的 `mpph264enc gop=30 bps=6000000` + `h264parse config-interval=-1` + `protocols=tcp` 组合，是任何 RTSP 推流方案（含第 4 章自研 server）的基准配置；WebRTC 场景"音频必须 Opus"的结论，在做网页端监控后台时是硬约束，选型音频编码前就要定下来。

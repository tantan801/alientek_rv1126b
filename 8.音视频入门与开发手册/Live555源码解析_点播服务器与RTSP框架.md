# Live555 源码解析：点播服务器与 RTSP 框架

> 源码来源：SDK `/home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/`（buildroot 官方包 `2024.05.15`，程序版本 `1.11`，库 `libliveMedia.so.112.1.2`）。
> 关键源码已 SFTP 拉回本地 `8.音视频入门与开发手册/live555源码/` 存档，本文所有行号以该版本为准。
> 关联笔记：`流媒体推流_Live555与MediaMTX_操作笔记.md`（2.1.1 节讲移植链路）、`gst-rtsp-server源码解析_笔记.md`（第 4 章 C 程序路线）。

---

## 一、先看懂全局：Live555 是什么、不是什么

先破一个最容易混的点——**Live555 有两层含义，别混成一层**：

| 层 | 是什么 | 你板子上的对应物 |
|---|---|---|
| **Live555 库**（libliveMedia 等 4 个 .so） | 一套 C++ 流媒体框架，实现 RTP/RTCP/RTSP/SIP 协议栈、事件调度、文件解复用、编码器封装 | `/usr/lib/libliveMedia.so.112` 等 4 个库 |
| **Live555 应用程序** | 用这套库写出来的可执行程序，如 `live555MediaServer`（点播服务器）、`testOnDemandRTSPServer`（教学示例）、`openRTSP`（客户端） | `/usr/bin/live555MediaServer`、`testOnDemandRTSPServer` |

**它是"点播机"，不是"直播转发器"**：`live555MediaServer` 只能把**当前目录里已存在的媒体文件**（`.264/.265/.mp3/.ts/.mkv`…）包装成 RTSP 流供人拉取。它不会主动去采集摄像头，也不会接收别人的推流再转发——这正是它与 MediaMTX 的本质区别（后者是"一推多拉"的转发枢纽）。

一句话主线：**把磁盘文件 → 按后缀识别出编码格式 → 建成"会话" → 客户端 RTSP 请求来了用 RTP 把文件一帧帧发出去**。

---

## 二、源码地图：4 个库 + 4 个程序

SDK 编译树里是官方完整源码，规模如下（实测统计）：

```
live555-2024.05.15/
├── liveMedia/                 362 个 .c/.cpp/.hh/.h  ← 核心库：RTSP服务器、RTP打包、文件解复用、SDP
│   ├── RTSPServer.cpp                 (82KB, 2035+行)  RTSP 协议状态机（DESCRIBE/SETUP/PLAY）
│   ├── OnDemandServerMediaSubsession.cpp (25KB)       按需建流：每个客户端一套 RTPSink
│   ├── ServerMediaSession.cpp/.hh                     "一个流"的抽象（含多个音视频子流）
│   ├── H264VideoFileServerMediaSubsession.cpp         H.264 文件→RTP 的具体实现
│   └── include/*.hh                                   ~180 个类声明
├── UsageEnvironment/           8 个文件  ← 抽象基类：TaskScheduler、UsageEnvironment
├── BasicUsageEnvironment/      12 个文件 ← 上面抽象类的具体实现（含 select 事件循环）
├── groupsock/                  15 个文件 ← 网络层：socket 封装、组播、RTP/RTCP 收发
├── mediaServer/                4 个文件  ← live555MediaServer 主程序
│   ├── live555MediaServer.cpp           (104 行)  main 函数
│   └── DynamicRTSPServer.cpp            (247 行)  "按文件名动态建会话"的子类
├── testProgs/                  39 个文件 ← testOnDemandRTSPServer 等示例
│   └── testOnDemandRTSPServer.cpp       (474 行)  自研 RTSP server 的课本原型
├── proxyServer/                1 个文件  ← live555ProxyServer（拉流再转发，214 行 main）
└── hlsProxy/                   1 个文件  ← live555HLSProxy（RTSP→HLS 代理）
```

分层关系（从下往上）：

```
┌─────────────────────────────────────────┐
│  应用程序层  live555MediaServer / testOnDemandRTSPServer │
├─────────────────────────────────────────┤
│  liveMedia  RTSPServer + ServerMediaSession + RTPSink + 文件解复用 │
├─────────────────────────────────────────┤
│  BasicUsageEnvironment / UsageEnvironment  事件调度(TaskScheduler) │
├─────────────────────────────────────────┤
│  groupsock  UDP/TCP socket、组播、RTP/RTCP 收发        │
└─────────────────────────────────────────┘
```

---

## 三、逐文件解析

### 3.1 `live555MediaServer.cpp`（104 行）—— 点播服务器主程序

这是你板子上 `/usr/bin/live555MediaServer` 的源码，`main()` 全流程就 4 步：

**① 建事件调度环境（L27-28）**
```cpp
TaskScheduler* scheduler = BasicTaskScheduler::createNew();
UsageEnvironment* env = BasicUsageEnvironment::createNew(*scheduler);
```
Live555 是**单线程 + 事件驱动**模型。`TaskScheduler` 是调度器（底层就是 `select()` 监听一堆 socket），`UsageEnvironment` 是全局环境（持有调度器 + 错误字符串 `fResultMsg`）。这两个对象是所有 Live555 程序的"起点"，几乎所有 createNew 都要传 `env`。

**② 建 RTSP 服务器，端口 554 失败退 8554（L41-51）**
```cpp
portNumBits rtspServerPortNum = 554;
rtspServer = DynamicRTSPServer::createNew(*env, rtspServerPortNum, authDB);
if (rtspServer == NULL) {           // 554 被占用（需 root）→ 退而求其次
  rtspServerPortNum = 8554;
  rtspServer = DynamicRTSPServer::createNew(*env, rtspServerPortNum, authDB);
}
```
**端口实测修正（2026-12-01）**：这行代码是"先试 554，失败才退 8554"，**到底绑哪个取决于登录身份**——
- **root 登录**：554 特权端口绑定成功，URL 前缀是 `rtsp://172.18.152.155/<filename>`（无端口即默认 554），`netstat` 见 `0.0.0.0:554`。此时**和 MediaMTX 的 8554 不冲突**。
- **非 root（如 alientek）**：绑不了 554，退到 8554，这时才和 MediaMTX 撞车（坑点 11 的场景）。

之前"必退 8554"的说法只在非 root 下成立。跑之前先看启动日志的 URL 前缀或 `netstat -tlnp | grep -E '554|8554'` 确认。

**③ 打印帮助信息（L53-89）**
那段"`".264" => H.264 Video Elementary Stream file`…"的帮助文本就是这里逐行 `*env <<` 出来的。它列的后缀，正好对应 3.2 节 `createNewSMS()` 里 `strcmp(extension, ...)` 的分支——帮助文本和代码是一一对应的。

**④ 进入事件循环（L101）**
```cpp
env->taskScheduler().doEventLoop(); // does not return
```
程序永远停在这里，`select()` 阻塞等待客户端连接和 RTSP 请求，来了就回调。这行"不返回"是所有 Live555 server 程序的共同结尾。

> **认证是默认关闭的**：`authDB = NULL`，只有定义了 `ACCESS_CONTROL` 宏才创建用户名密码库（L31-37）。所以你实测拉 `rtsp://172.18.152.155/test.264` 不需要用户名密码——和 MediaMTX 配了 readUser/readPass 形成对比。

### 3.2 `DynamicRTSPServer.cpp`（247 行）—— "按文件名动态建会话"的灵魂

这是 `live555MediaServer` 能"把当前目录任意文件变成 RTSP 流"的关键。它继承自 `RTSPServer`，只重写了一个虚函数 `lookupServerMediaSession()`。

**核心函数 `lookupServerMediaSession`（L49-89）**——客户端请求 `rtsp://IP/test.264` 时被调用：

```cpp
FILE* fid = fopen(streamName, "rb");          // streamName 就是 URL 里的 "test.264"
Boolean const fileExists = fid != NULL;
ServerMediaSession* sms = getServerMediaSession(streamName);  // 查是否已建过会话
Boolean const smsExists = sms != NULL;

// 处理 fileExists × smsExists 四种组合：
if (!fileExists) {
  if (smsExists) removeServerMediaSession(sms);   // 文件没了→删会话
  sms = NULL;
} else {
  if (smsExists && isFirstLookupInSession) {      // 首次查找→重建（防文件变化）
    removeServerMediaSession(sms); sms = NULL;
  }
  if (sms == NULL) {
    sms = createNewSMS(envir(), streamName, fid); // 关键！按后缀建会话
    addServerMediaSession(sms);                   // 存入哈希表，下次复用
  }
  fclose(fid);
}
```
这就是"**动态**"的含义：服务器启动时**并不知道**有哪些流；客户端第一次 DESCRIBE 某个 URL，才 `fopen` 看文件在不在，在就现建一个 `ServerMediaSession` 缓存起来。对比 `testOnDemandRTSPServer` 是启动时把每个流**静态写死**注册——两种设计思路正好对照。

**核心函数 `createNewSMS`（L121-247）——按后缀分派编码器**：

```cpp
char const* extension = strrchr(fileName, '.');   // 取最后一个 '.' 后的后缀
if (extension == NULL) return NULL;
...
} else if (strcmp(extension, ".264") == 0) {      // L145-149
  NEW_SMS("H.264 Video");
  OutPacketBuffer::maxSize = 100000;              // 允许较大的 H.264 帧
  sms->addSubsession(H264VideoFileServerMediaSubsession::createNew(env, fileName, reuseSource));
} else if (strcmp(extension, ".265") == 0) {      // L150-154
  NEW_SMS("H.265 Video");
  OutPacketBuffer::maxSize = 100000;
  sms->addSubsession(H265VideoFileServerMediaSubsession::createNew(env, fileName, reuseSource));
}
```

**三个关键认知**：
1. **后缀必须是 `.264` 不是 `.h264`**——代码里 `strcmp(extension, ".264")` 是精确匹配。这就是坑点 2 的源码铁证：`.h264` 走完所有分支都不匹配，`sms` 保持 NULL，客户端拉流失败。
2. **`.mpg/.mkv/.ts` 这类容器文件会 addSubsession 两次**（L176-182）：视频一路、音频一路，靠 `demux`（解复用器）拆开。而 `.264/.265` 是纯视频裸流，只 addSubsession 一次。
3. **`OutPacketBuffer::maxSize` 全局变量**（L148/153）：H.264/H.265/DV/Matroska 会改大，因为大帧（关键帧、DV 帧达 288000 字节）默认缓冲不够会丢包。

### 3.3 `RTSPServer.cpp`（2000+ 行）—— RTSP 协议状态机（节选精读）

这是整个库最核心也最复杂的文件。你不需要通读，抓住**请求分派**这一条主线即可。

**入口 `handleRequestBytes`（L699）**：socket 收到客户端数据后调用，解析出 RTSP 请求行（方法名 + URL）。

**方法分派（L840-905）**——一张表看懂 RTSP 方法怎么走：

```cpp
} else if (strcmp(cmdName, "OPTIONS") == 0) {
  handleCmd_OPTIONS();                          // 查询服务器支持哪些方法
} else if (strcmp(cmdName, "DESCRIBE") == 0) {
  handleCmd_DESCRIBE(urlPreSuffix, urlSuffix, ...);  // 请求 SDP 描述
} else if (strcmp(cmdName, "SETUP") == 0) {
  // 鉴权 → 没有 session id 就新建 RTSPClientSession → handleCmd_SETUP
  clientSession->handleCmd_SETUP(...);          // 建立 RTP/RTCP 通道
} else if (strcmp(cmdName, "TEARDOWN")==0 || strcmp(cmdName,"PLAY")==0
        || strcmp(cmdName, "PAUSE")==0 ...) {
  clientSession->handleCmd_withinSession(...);  // 会话内方法
}
```

把它对应到 `ffplay` 拉流时抓包的四次握手：

| 客户端请求 | 服务器处理函数 | 作用 |
|---|---|---|
| `OPTIONS` | `handleCmd_OPTIONS`（L850） | 返回支持的方法列表 |
| `DESCRIBE rtsp://IP/test.264` | `handleCmd_DESCRIBE`（L381）→ 调 `lookupServerMediaSession`（L397）→ 生成 SDP | 告诉客户端有哪些流、编码格式、RTP 端口 |
| `SETUP` | `handleCmd_SETUP`（L1374）→ 建 RTP/RTCP socket 对 | 为每条流分配传输通道，返回 Session ID |
| `PLAY` | `handleCmd_PLAY`（L1779） | 开始按 RTP 推数据（RTPTimestamp 初始化） |
| `TEARDOWN` | `handleCmd_withinSession` 分派 | 关闭会话、释放资源 |

**DESCRIBE 的关键细节（L397-403）**：
```cpp
fOurServer.lookupServerMediaSession(urlTotalSuffix, DESCRIBELookupCompletionFunction, this);
// 注意传的是"完成回调" completionFunc——因为 MKV/OGG 解复用是异步的
```
这就是 3.2 节 `lookupServerMediaSession` 签名里那个 `completionFunc` 参数的用处：查会话可能异步（大文件解复用要先进事件循环等），查完通过回调 `handleCmd_DESCRIBE_afterLookup`（L407）生成 SDP。

**RTP 端口分配（L39-41，在 OnDemandServerMediaSubsession.cpp）**：
```cpp
// Make sure RTP ports are even-numbered:
fInitialPortNum = (initialPortNum+1)&~1;
```
RTP 端口必须是**偶数**，RTCP 用相邻的奇数端口（RTP+1）——这是 RTP/RTCP 协议的约定，代码用 `(n+1)&~1` 强制对齐偶数。

### 3.4 `OnDemandServerMediaSubsession.cpp`（25KB）—— "按需建流"的执行者

"OnDemand"（按需）是 Live555 的核心设计：**每个客户端 PLAY 时才创建一套独立的 RTPSink 和数据源**，不是所有客户端共享一份。文件头注释（L18-19）就写明："creates new, unicast, RTPSink on demand"。

结合你在 2.4 节 WebRTC"一推多拉"的理解：Live555 这里也是"一套源、多路 RTPSink"——`reuseFirstSource` 变量（`testOnDemandRTSPServer.cpp` L31）控制第二个客户端是否复用第一个客户端的数据源。默认 `False`，意味着**每个客户端都从头播一遍文件**（各自独立读文件）——和 MediaMTX"一份推流广播给所有 reader"不同，这是点播机的典型行为。

### 3.5 `testOnDemandRTSPServer.cpp`（474 行）—— 第 4 章自研 server 的课本原型

这是 Live555 官方教学示例，也是很多"用 Live555 做 RTSP server"项目的起点。它和 `live555MediaServer` 的最大区别：

| | live555MediaServer | testOnDemandRTSPServer |
|---|---|---|
| 会话建立 | **动态**：客户端请求时才 `fopen` 建会话 | **静态**：启动时把十几个流全部 createNew 注册好 |
| 流名 | 就是文件名 `test.264` | 自定义别名 `h264ESVideoTest` → 对应 `test.264` |
| 用途 | 开箱即用的点播服务器 | 教你"如何往 server 里加一路流"的模板 |

**骨架（L55-80）**和 `live555MediaServer` 几乎一样：建 scheduler/env → 建 `RTSPServer::createNew(*env, 8554, authDB)`（这里直接用基类，端口写死 8554，L75）→ 进事件循环。

**加一路流的套路（以 H.264 为例，L111-123）**——这是你要做自研 server 时照抄的模板：
```cpp
{
  char const* streamName = "h264ESVideoTest";     // 流别名（客户端 URL 用这个）
  char const* inputFileName = "test.264";         // 实际文件
  ServerMediaSession* sms
    = ServerMediaSession::createNew(*env, streamName, streamName, descriptionString);
  sms->addSubsession(H264VideoFileServerMediaSubsession::createNew(*env, inputFileName, reuseFirstSource));
  rtspServer->addServerMediaSession(sms);          // 注册进服务器哈希表
  announceStream(rtspServer, sms, streamName, inputFileName);  // 打印这个流的 URL
}
```
把 `H264VideoFileServerMediaSubsession`（读文件）换成你自己写的 `FramedSource` 子类（读摄像头/编码器），就是第 4 章"自研 RTSP server 推摄像头流"的完整思路——会话管理、RTP 打包、SDP 下发这些脏活 Live555 全帮你做了，你只需提供数据源。

**一个有意思的分支（L419-443）**：`mpeg2TransportStreamFromUDPSourceTest` 从 UDP 组播地址 `239.255.42.42:1234` 取流——这说明 Live555 server 的输入**不一定非得是文件**，也可以是网络源。但注意**它仍然不是"接收 RTSP 推流再转发"**（那是 MediaMTX 的活），而是接收裸 UDP/RTP 流。

---

## 四、和板子实测对照：源码如何解释你看到的现象

| 你板测看到的现象 | 源码出处 | 解释 |
|---|---|---|
| 打印 `version 1.11 (library 2024.05.15)` | `version.hh` L23 `MEDIA_SERVER_VERSION_STRING "1.11"` + `live555.mk` `LIVE555_VERSION=2024.05.15` | 程序版本和库版本是两个数，分别定义 |
| URL 前缀是 `rtsp://172.18.152.155:8554/` | `live555MediaServer.cpp` L42-47 | 先试 554 失败 → 退 8554 |
| 帮助里列 `.264/.265/.aac/.ts/.mkv…` 后缀 | `live555MediaServer.cpp` L72-89 | 逐行 `*env <<` 打印，与 `createNewSMS` 分支一一对应 |
| 文件必须叫 `test.264` 不能 `test.h264` | `DynamicRTSPServer.cpp` L145 `strcmp(extension, ".264")` | 精确匹配后缀 |
| 拉流没要用户名密码 | `live555MediaServer.cpp` L30 `authDB=NULL` | 认证宏 `ACCESS_CONTROL` 默认没开 |
| 和 MediaMTX 抢 8554 端口 | `live555MediaServer.cpp` L45 + MediaMTX `rtspAddress: ":8554"` | 两者默认端口撞车 |
| 拉 `.264` 出来是 H.264 High yuv420p | `DynamicRTSPServer.cpp` L149 `H264VideoFileServerMediaSubsession` | 后缀→子会话类→RTP 打包，一路下来 |

---

## 五、给实战的结论（RV1126B 项目视角）

1. **Live555 适合做什么**：学习 RTSP/RTP 协议底层、点播本地录制文件（比如你板子上 `/userdata/test.h264` 录好了，想快速验证能不能被标准 RTSP 客户端拉起来）。开箱即用，几十行代码都不用写。

2. **Live555 不适合做什么**：实时摄像头直播推流、一推多拉、多协议转换、鉴权管理——这些是 MediaMTX / ZLMediaKit 的地盘。别拿 `live555MediaServer` 硬扛直播场景，它没有"推流入口"这个设计。

3. **想自研 RTSP server（第 4 章路线）**：从 `testOnDemandRTSPServer.cpp` 的最小骨架起步（3.5 节模板），把 `H264VideoFileServerMediaSubsession` 换成你自己的摄像头数据源，编译链接 `libliveMedia.so` 等 4 个库即可。Live555 帮你搞定 RTSP 状态机 + RTP 打包 + SDP，你专注数据源。

4. **源码对照法**：Live555 的"后缀→子会话类"映射（`DynamicRTSPServer.cpp createNewSMS`）和 GStreamer 的"caps→element"协商是同一层思想的两种实现——都在解决"这段裸流是什么编码、该用什么元件处理"。理解了这个，你看第 4 章 `gst-rtsp-server.c` 会更快。

---

## 六、"编译完源码就能用了吗？"——产物、部署与运行条件

结论：**只说对了一半**。要分清你编译出来的是什么、编译给谁、以及"能用"还差哪几步。在 RV1126B 这个 SDK 上，连编译都不用你做——buildroot 在你执行整包构建时早干完了，板子上是现成的。

### 6.1 编译产物分两类，命运完全不同

| 编译产物 | 是什么 | 编译完能"直接用"吗 |
|---|---|---|
| **应用程序**（`live555MediaServer`、`testOnDemandRTSPServer`、`live555ProxyServer`、`live555HLSProxy`） | 可执行二进制 | ✅ 但必须满足 6.2 三个条件 |
| **库**（`libliveMedia.so.112.1.2` 等 4 个 .so） | 给别的程序链接用的代码 | ❌ 库不能"运行"，它要被程序链接（比如你自研 RTSP server 时链接它）才算被用上 |

所以"编译完就能用"这句话，**只对应用程序成立，对库不成立**——库是零件，不是成品。

### 6.2 "编译完"到"能用"之间的三道坎

```
源码 → [编译] → 二进制 → [①架构对] → [②库找得到] → [③满足条件] → 真正能用
                          ↑              ↑               ↑
                       最容易踩       常报"loading     点播要文件/端口/权限
                       的坑           shared libraries"
```

1. **架构坎（最容易踩）**：在 Ubuntu x86 上直接 `./genMakefiles linux-with-shared-libraries && make`，编出来的是 **x86 二进制**，拷到 ARM 板子跑不起来（`Exec format error`）。必须用交叉编译器 `aarch64-buildroot-linux-gnu-g++` 编——这正是 buildroot 的 `live555.mk` 里 `LIVE555_CONFIG_TARGET` + `TARGET_CC/TARGET_CXX` 注入干的事（见 2.1.1 节）。
2. **动态库坎**：`live555MediaServer` 运行时依赖 4 个 `.so`。只拷二进制不拷库，板子报 `error while loading shared libraries: libliveMedia.so.112: cannot open shared object file`。buildroot 的 `make install` 会把二进制和库一起装进 target，所以 SDK 构建的产物天然没这问题；手工移植则要把 `libliveMedia/libUsageEnvironment/libBasicUsageEnvironment/libgroupsock` 四个 .so 一起放到板子 `/usr/lib` 并确认 `LD_LIBRARY_PATH`。
3. **运行条件坎**：二进制能跑了，还得满足——① 点播的文件要在**当前工作目录**且后缀正确（`.264` 非 `.h264`）；② 8554 端口别被 MediaMTX 占着（先 `killall mediamtx`）；③ 想用 554 端口得 root（否则自动退 8554）。

### 6.3 三种编译方式对比

| 方式 | 操作 | 编完能用吗 |
|---|---|---|
| **板子本地编译** | 在 ARM 板装 g++ 直接编 | ✅ 同架构，编完直接跑（但板子通常没编译器） |
| **Ubuntu 原生编译** | `./genMakefiles linux-with-shared-libraries && make` | ❌ 编出 x86 程序，ARM 板跑不了 |
| **交叉编译 / buildroot**（SDK 用的） | 交叉工具链编译，或 `make live555` | ✅ 正确姿势；buildroot 还连带把库和二进制装好 |

### 6.4 在 RV1126B 上的实际答案

**你不用编译**。执行 SDK 整包构建（`./build.sh`）时 buildroot 已完成下载→交叉编译→安装，烧录镜像后板子上 `/usr/bin/live555MediaServer` 是现成的。编译这件事对你透明。

一次性验证"到底能不能用"（板端执行）：

```bash
# 1. 确认二进制和库都在
ls -l /usr/bin/live555MediaServer /usr/bin/testOnDemandRTSPServer
ls -l /usr/lib/libliveMedia.so.112 /usr/lib/libUsageEnvironment.so.3 \
      /usr/lib/libBasicUsageEnvironment.so.2 /usr/lib/libgroupsock.so.30

# 2. 确认动态库依赖都能解析（有 ldd 时）
ldd /usr/bin/live555MediaServer | grep -i 'not found'   # 无输出=库齐全

# 3. 端口冲突先清场（MediaMTX 默认也占 8554）
killall mediamtx 2>/dev/null
netstat -tlnp | grep 8554                                # 确认端口已释放

# 4. 直接跑，看版本和 URL 前缀（timeout 防止死等事件循环）
cd /userdata && timeout 2 /usr/bin/live555MediaServer 2>&1 | head -20
```

四步全过 = "编译产物 + 部署 + 运行条件"全齐，能用。实测（2026-12-01）这四步都已验证通过，详见操作笔记「附：无摄像头时的 Live555 点播测试」。

> 一句话记住：**编译只解决"有没有二进制"，能用还要"架构对 + 库找得到 + 条件满足"。SDK 帮你把前三步全做了，你只管第四步。**

---

## 七、4 个 .so 库到底是怎么从源码变出来的（库的生成机制）

> 这一节回答"库是怎么来的"——不是"装没装",而是 `.cpp` → `.o` → `.so` 的生成机制。全部查证自 SDK 编译树里的 `config.linux-with-shared-libraries`、`.configure.sh`、`liveMedia/Makefile`。

### 7.1 一句话链路

```
4 个源码目录的 *.cpp/*.c
   → 交叉编译器 aarch64-buildroot-linux-gnu-g++ 编译成 *.o（带 -fPIC）
   → 交叉编译器 aarch64-buildroot-linux-gnu-gcc -shared -soname 链成 *.so.x.y.z
   → make install 装进 target/usr/lib（并建 .so / .so.x 软链）
```

关键点：**动态库不是官方源码默认产物**。live555 官方默认 `config.linux` 生成的是**静态库 `.a`**（`LIBRARY_LINK = ar cr`、`LIB_SUFFIX = a`）。本板之所以是 `.so`，是因为 buildroot 选了 `config.linux-with-shared-libraries`——`LIBRARY_LINK = $(CC) -o`、`LIBRARY_LINK_OPTS = -shared -Wl,-soname,...`。

### 7.2 静态 vs 动态：一个配置文件决定

| | 官方默认 `config.linux` | 本板 `config.linux-with-shared-libraries` |
|---|---|---|
| 链接命令 | `LIBRARY_LINK = ar cr` | `LIBRARY_LINK = $(CC) -o`（带尾随空格） |
| 链接选项 | 空 | `-shared -Wl,-soname,$(NAME).$(SHORT_LIB_SUFFIX)` |
| 库后缀 | `LIB_SUFFIX = a` → `libliveMedia.a` | `LIB_SUFFIX = so.x.y.z` → `libliveMedia.so.112.1.2` |
| 编译选项 | 无 `-fPIC` | 有 `-fPIC`（位置无关代码，动态库必需） |

buildroot 的 `live555.mk` 里就是靠 `BR2_STATIC_LIBS` 开关决定用哪个：`ifeq ($(BR2_STATIC_LIBS),y)` 用 `linux`，否则用 `linux-with-shared-libraries`。本板是动态系统，所以走了后者。

### 7.3 文件名 `so.112.1.2` 怎么算出来的（最容易懵的点）

`config.linux-with-shared-libraries` 开头定义了 libtool 式的三元组 `CURRENT / REVISION / AGE`：

```
libliveMedia_VERSION_CURRENT=113
libliveMedia_VERSION_REVISION=2
libliveMedia_VERSION_AGE=1
libliveMedia_LIB_SUFFIX = so.$(expr CURRENT - AGE).$(AGE).$(REVISION)
                        = so.(113-1).1.2 = so.112.1.2   ← 板子上的文件名
```

四个库各有自己的三元组（实测全部对上板子产物）：

| 库 | CURRENT/REVISION/AGE | 算出的文件名 | 编译产物大小 | 干什么 |
|---|---|---|---|---|
| `libliveMedia` | 113/2/1 | `so.112.1.2` | 1.6 MB | 核心：RTSP 服务器、RTP 打包、文件解复用（362 个源文件） |
| `libgroupsock` | 32/0/2 | `so.30.2.0` | 83 KB | UDP/TCP socket、组播、RTP/RTCP 收发 |
| `libBasicUsageEnvironment` | 3/0/1 | `so.2.1.0` | 62 KB | 事件循环具体实现（select） |
| `libUsageEnvironment` | 5/0/2 | `so.3.2.0` | 19 KB | 抽象基类（TaskScheduler/UsageEnvironment） |

版本号维护规则（配置注释里写明）：接口没变只改实现 → REVISION++；删/改接口 → CURRENT++ 且 REVISION=AGE=0；只加接口 → CURRENT++、REVISION=0、AGE++。**所以 `so.112` 的 112 是 `CURRENT-AGE=113-1`，不是随便编的**。

> ⚠️ 别把三个版本号搞混：① 库**文件名** `so.112.1.2`（libtool 三元组算出）；② 库**字符串版本** `"2024.05.15"`（`liveMedia_version.hh`，程序打印用）；③ 程序版本 `"1.11"`（`version.hh`）。三个是独立体系。

### 7.4 buildroot 到底往配置文件里注入了什么

查 `.configure.sh`（buildroot 生成的实际执行脚本）——它就是 `live555.mk` 里 `LIVE555_CONFIGURE_CMDS` 的展开。做的事：往 `config.linux-with-shared-libraries` **追加 9 行**，覆盖官方默认值：

```
COMPILE_OPTS = ... -O2 -g0 -D_FORTIFY_SOURCE=1 -DNO_STD_LIB -fPIC   ← 优化+位置无关代码
C_COMPILER = .../aarch64-buildroot-linux-gnu-gcc                    ← 交叉 C 编译器
CPLUSPLUS_COMPILER = .../aarch64-buildroot-linux-gnu-g++            ← 交叉 C++ 编译器
LINK = .../aarch64-buildroot-linux-gnu-g++ -o
LINK_OPTS = -L.
PREFIX = /usr
LIBRARY_LINK = .../aarch64-buildroot-linux-gnu-gcc -o （尾随空格关键，否则静态链接受影响）
LIBS_FOR_CONSOLE_APPLICATION = `pkg-config --libs openssl`           ← 链 openssl
LIBS_FOR_LIVEMEDIA_LIB = `pkg-config --libs openssl`
(cd ...; ./genMakefiles linux-with-shared-libraries)                 ← 生成 Makefile
```

**这 9 行就是"库是怎么来的"的全部秘密**：把编译器从官方的 `cc/c++`（本机）换成 `aarch64-...-gcc/g++`（交叉），加上 `-fPIC`，选动态库配置，然后 `genMakefiles` 生成 Makefile，`make` 就编出 ARM 版的 `.so`。

### 7.5 还有个 patch：让库能被 pkg-config 找到

`.applied_patches_list` 显示打了一个补丁：
```
buildroot/package/live555/0001-Add-a-pkg-config-file-for-the-shared-libraries.patch
```
它给 live555 加了 `live555.pc`（`/usr/lib/pkgconfig/live555.pc`），这样你写程序时 `pkg-config --cflags --libs live555` 就能自动拿到头文件路径和库链接参数——这是 buildroot 额外做的"开发便利"，官方源码本身没有。

### 7.6 一图收尾：库的完整身世

```
live.2024.05.15.tar.gz（官方源码，4 个库目录）
   │  buildroot 打 pkg-config 补丁
   │  .configure.sh 往 config 注入交叉编译器 + -fPIC + 动态库选项
   ▼
genMakefiles linux-with-shared-libraries → 每个库目录生成 Makefile
   │  make：*.cpp → *.o（aarch64-g++ -fPIC）
   │  链接：gcc -shared -soname libliveMedia.so.112 → libliveMedia.so.112.1.2
   ▼
build/live555-2024.05.15/liveMedia/libliveMedia.so.112.1.2（1.6MB）
   │  make install DESTDIR=target PREFIX=/usr
   ▼
target/usr/lib/libliveMedia.so.112.1.2 + .so.112 + .so 软链
   │  烧录镜像
   ▼
板子 /usr/lib/libliveMedia.so.112.1.2（你实测看到的那个）
```

---

## 附：本地存档的关键源码文件

`8.音视频入门与开发手册/live555源码/` 下已拉回（均为 SDK 2024.05.15 原版）：

| 文件 | 行数 | 用途 |
|---|---|---|
| `live555MediaServer.cpp` | 104 | 点播服务器 main |
| `DynamicRTSPServer.cpp` / `.hh` | 247 / — | 动态建会话、后缀分派 |
| `version.hh` | 25 | 程序版本 1.11 |
| `testOnDemandRTSPServer.cpp` | 474 | 自研 server 教学原型 |
| `live555ProxyServer.cpp` | 251 | 拉流转发代理 |
| `GenericMediaServer.hh` | 224 | 服务器基类（ClientConnection/ClientSession） |
| `RTSPServer.cpp` | 2000+ | RTSP 协议状态机核心 |
| `OnDemandServerMediaSubsession.cpp` | 25KB | 按需建流、RTP 端口分配 |

> 完整源码树（含 362 个 liveMedia 源文件）仍在 Ubuntu SDK 编译目录，需要深挖某个类（如 `H264VideoFileServerMediaSubsession` 怎么读 SPS/PPS、怎么打包 RTP）时再针对性拉取。

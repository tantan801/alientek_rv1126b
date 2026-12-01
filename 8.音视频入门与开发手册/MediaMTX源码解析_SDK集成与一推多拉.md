# MediaMTX 源码解析 —— SDK 集成方式与「一推多拉」架构

> 平台：ATK-DLRV1126B（Buildroot 6.1 SDK）
> 源码版本：**MediaMTX v1.7.0**（github.com/bluenviron/mediamtx）
> 解析日期：2026-12-01　方式：SSH 进 Ubuntu SDK 实测 + 源码拉回本地逐文件分析
> 本地源码副本：`8.音视频入门与开发手册/mediamtx源码/mediamtx-1.7.0/`（完整 Go 源码 + mediamtx.yml + README）

---

## 一、MediaMTX 在 SDK 里的位置（SSH 实测）

在 Ubuntu `172.18.30.212` 的 SDK 根 `/home/alientek/atk_dlrv1126b_linux6.1_sdk` 下，MediaMTX 是**标准的 buildroot package**，涉及 5 处：

| 路径 | 作用 |
|---|---|
| `buildroot/package/mediamtx/` | **集成配方**：`mediamtx.mk` / `mediamtx.hash` / `S50mediamtx`（启动脚本） |
| `buildroot/dl/mediamtx/mediamtx-1.7.0.tar.gz` | 源码归档（从 GitHub tag v1.7.0 下载，sha256 校验） |
| `buildroot/output/alientek_rv1126b/build/mediamtx-1.7.0/` | 解压+编译工作目录（含完整 Go 源码） |
| `buildroot/output/.../target/usr/bin/mediamtx` | **目标二进制**：19M，ARM aarch64，静态链接，Go 编译 |
| `buildroot/output/.../target/etc/mediamtx.yml` | 目标配置文件模板（25KB 全注释版） |

**结论**：MediaMTX **可以解析，而且是完整 Go 源码**（不是只有二进制）。板子上的 `/usr/bin/mediamtx` 就是这个包经 host-go 交叉编译出来的产物。

### 目标二进制实证

```
ELF 64-bit LSB executable, ARM aarch64, statically linked,
Go BuildID=LWXOs6YwfDwlr0hg..., stripped   — 19M
```
- **statically linked**：Go 默认静态编译，不依赖 glibc —— 所以 Buildroot 精简 rootfs 也能直接跑。
- **stripped**：`mediamtx.mk` 里 `-ldflags "-s -w"` 去掉了符号表，减小体积（否则 30M+）。
- **Go BuildID**：印证这是 Go 程序，版本由 ldflags 注入 `internal/core.version`。

---

## 二、buildroot 集成配方解析（mediamtx.mk）

```makefile
MEDIAMTX_VERSION = 1.7.0
MEDIAMTX_SOURCE = mediamtx-$(MEDIAMTX_VERSION).tar.gz
MEDIAMTX_SITE = https://github.com/bluenviron/mediamtx/archive/refs/tags/v$(MEDIAMTX_VERSION)
MEDIAMTX_LICENSE = MIT
MEDIAMTX_DEPENDENCIES = host-go          # 关键：依赖主机侧 Go 交叉编译器
```

四个关键机制：

**1. MEDIAMTX_FIX_EMBED（解压后钩子）**
```makefile
sed -i '/\/\/go:embed hls.min.js/d' .../http_server.go
sed -i 's/var hlsJS \[\]byte/var hlsJS = []byte("...")/' .../http_server.go
echo "// HLS JavaScript" > hls.min.js
```
上游源码用 `//go:embed hls.min.js` 把 WebRTC/HLS 网页前端打包进二进制。正点原子**把这个 embed 去掉、替换成一个占位字符串**——目的是剥离前端 JS（体积/构建依赖），代价是板载 MediaMTX 的 HLS/WebRTC 网页播放界面是残缺的。这也解释了为什么手册重点用 RTSP/RTMP 命令行拉流，而不是网页。

**2. MEDIAMTX_BUILD_CMDS（Go 交叉编译）**
```makefile
cd $(@D) && CGO_ENABLED=0 GO111MODULE=on GOOS=linux GOARCH=arm64 \
GOPROXY=https://goproxy.cn,direct GOSUMDB=off \
$(HOST_DIR)/bin/go build -mod=readonly -trimpath \
  -ldflags "-X github.com/bluenviron/mediamtx/internal/core.version=v1.7.0 -s -w" \
  -o mediamtx .
```
- `GOARCH=arm64` + `GOOS=linux`：交叉编译到 RV1126B（AArch64）。
- `CGO_ENABLED=0`：纯 Go，无 C 依赖 → 静态链接。
- `GOPROXY=https://goproxy.cn`：用国内代理拉 Go 模块（编译时需要联网）。
- `-X ...core.version=v1.7.0`：把版本号注入到 `core.go` 的 `version` 变量，运行时 `MediaMTX 1.7.0` 就是这么来的。
- `-trimpath`：去掉编译路径信息（ reproducible build）。

**3. MEDIAMTX_INSTALL_TARGET_CMDS**：把二进制装到 `/usr/bin/mediamtx`，把 `mediamtx.yml` 装到 `/etc/mediamtx.yml`。

**4. S50mediamtx**（SysV 启动脚本）：`start-stop-daemon` 后台启动，带 `-m` 写 PID 到 `/var/run/mediamtx.pid`，日志到 `/var/log/mediamtx.log`。这就是"上电自启"的钩子（若 init 系统启用）。

---

## 三、源码目录结构（顶层）

```
mediamtx-1.7.0/
├── main.go                      # 入口：core.New(args) → s.Wait()
├── mediamtx.yml                 # 完整配置模板（25KB 全注释）
├── go.mod / go.sum              # Go 模块依赖
├── internal/
│   ├── core/                    # 核心：core.go（总装）、path.go（路径状态机）、path_manager.go
│   ├── stream/                  # ★一推多拉中枢：Stream / streamFormat
│   ├── servers/                 # 协议服务端：rtsp / rtmp / hls / webrtc / srt
│   ├── protocols/               # 协议底层：webrtc / rtmp / mpegts / websocket / httpp / tls
│   ├── conf/                    # 配置解析：conf.go / path.go / yaml / env / decrypt
│   ├── formatprocessor/         # 格式处理：h264 / h265 / mpeg4audio ...（含 RTP 打包）
│   ├── defs/                    # 跨模块接口定义（Path / Publisher / Reader / API 结构）
│   ├── auth/                    # 认证（internal / http / jwt）
│   ├── api/ metrics/            # REST API / Prometheus 指标
│   ├── record/ playback/        # 录像（fMP4/MPEGTS）/ 回放
│   ├── unit/                    # 媒体数据单元抽象（H264AccessUnit / H265AccessUnit / RTP 包）
│   ├── asyncwriter/             # 异步写队列（慢 reader 不阻塞推流端）
│   └── hooks/ externalcmd/      # 事件钩子（onReady/onRead 触发外部命令）
```

**分层关系**（从上到下）：
```
main.go  →  core（总装/配置热重载）  →  path_manager（路径路由）
   →  path（每路状态机）  →  stream（一推多拉广播）  →  各协议 server（rtsp/rtmp/hls/...）
```

---

## 四、一推多拉核心链路（源码逐段解析）

### 4.1 入口 main.go（6 行）

```go
func main() {
    s, ok := core.New(os.Args[1:])   // 解析命令行 + 配置，构造 Core
    if !ok { os.Exit(1) }
    s.Wait()                         // 阻塞，直到收到退出信号
}
```
极简——所有逻辑都在 `core` 包。`core.New` 用 `kong` 解析命令行，`core.Wait` 等 `ctx.Done()`。

### 4.2 总装 core.createResources（core.go L242+）

依次构造各协议服务器，**全部共享同一个 pathManager**：
```go
p.externalCmdPool = externalcmd.NewPool()
// 依次 new：playback.Server、rtsp.Server ×2（rtsp/rtsps）、rtmp.Server ×2（rtmp/rtmps）、
//          hls.Server、webrtc.Server、srt.Server   （core.go L337/378/418/458/489/518/552/584）
```
**关键点**：RTSP/RTMP/HLS/WebRTC/SRT 是**并列**的协议入口，彼此不直接通信，都通过 `pathManager` 间接连到同一个 `path`。这就是"一份推流、多协议拉流"的结构基础。

### 4.3 path 状态机（path.go）—— 每路视频的调度中心

`path` 用单 goroutine + channel 串行处理所有事件（`runInner` L245），避免锁竞争：
```go
select {
case req := <-pa.chAddPublisher:   pa.doAddPublisher(req)    // 推流者注册
case req := <-pa.chStartPublisher: pa.doStartPublisher(req)  // 推流开始
case req := <-pa.chAddReader:      pa.doAddReader(req)       // 拉流者加入
case req := <-pa.chRemoveReader:   pa.doRemoveReader(req)
...
}
```

**推流侧三步**：
1. `onAnnounce`（RTSP ANNOUNCE，session.go L96）→ `pathManager.AddPublisher`，做认证、设置 `pa.source`。
2. `onRecord`（RTSP RECORD，session.go L290）→ `pa.StartPublisher` → `setReady` → 创建 `pa.stream`，并注册 RTP 回调：
   ```go
   s.rsession.OnPacketRTP(cmedi, cforma, func(pkt *rtp.Packet) {
       pts, ok := s.rsession.PacketPTS(cmedi, pkt)
       stream.WriteRTPPacket(cmedi, cforma, pkt, time.Now(), pts)  // ← 每收一包 RTP 就写进 Stream
   })
   ```
3. `setReady`（path.go L719）→ `stream.New(...)` 创建广播中枢，若开了录像则 `startRecording()`。

**拉流侧**：
- `onPlay`（RTSP PLAY，session.go L259）走 `AddReader`（path.go L534）：
  ```go
  if pa.stream != nil {
      pa.addReaderPost(req)          // 流已就绪，直接挂上去
  } else if onDemand... {
      pa.readerAddRequestsOnHold = append(...)   // 流还没来，先挂起等
  } else {
      req.Res <- PathNoOnePublishingError{}      // 没人推流，报错
  }
  ```
- `addReaderPost`（L840）检查 `MaxReaders` 上限后 `pa.readers[req.Author] = struct{}{}`，返回同一个 `pa.stream` 给拉流者。

**这就是"一推多拉"的本质**：N 个 reader 拿到的是**同一个 `stream` 指针**，不复制数据。

### 4.4 Stream 广播中枢（stream.go + stream_format.go）—— 不转码的铁证

`Stream` 结构（stream.go L24）：
```go
type Stream struct {
    desc          *description.Session
    bytesReceived *uint64
    bytesSent     *uint64
    smedias       map[*description.Media]*streamMedia   // 每路 media（音/视频）
    mutex         sync.RWMutex
    rtspStream    *gortsplib.ServerStream   // RTSP 拉流用的 gortsplib 流
    rtspsStream   *gortsplib.ServerStream
}
```

`AddReader`（L119）把一个 reader 的回调注册到对应 format；`WriteUnit`/`WriteRTPPacket`（L159/L170）是推流端写入口。

**最关键的一段 `writeUnitInner`（stream_format.go L87）**：
```go
func (sf *streamFormat) writeUnitInner(s *Stream, medi *description.Media, u unit.Unit) {
    size := unitSize(u)
    atomic.AddUint64(s.bytesReceived, size)

    // ① RTSP/RTSPS 拉流者：直接把原始 RTP 包写进 gortsplib ServerStream
    if s.rtspStream != nil {
        for _, pkt := range u.GetRTPPackets() {
            s.rtspStream.WritePacketRTPWithNTP(medi, pkt, u.GetNTP())
        }
    }
    // ② 其他协议（RTMP/HLS/WebRTC）拉流者：通过异步 writer Push 同一份 unit
    for writer, cb := range sf.readers {
        ccb := cb
        writer.Push(func() error {
            atomic.AddUint64(s.bytesSent, size)
            return ccb(u)          // ← 同一个 u，各协议自己转换封装
        })
    }
}
```

**逐字读懂这段，就读懂了 MediaMTX 为什么"只换封装不转码"**：
- 推流端进来的 RTP 包（`u.GetRTPPackets()`）**原封不动**写给 RTSP 拉流者——零拷贝、零转码。
- 给 RTMP/HLS/WebRTC 的 reader 的是**同一个 `unit.Unit`**，由各自协议的 `formatprocessor` 决定怎么封装（比如 RTMP 要 FLV tag、HLS 要 fMP4 segment）。
- `formatprocessor.ProcessUnit`（L60）只做格式适配（如重新打 RTP 包、切割 NALU），**不做解码再编码**——这就是 CPU 占用低、延迟毫秒级的根本原因。
- `asyncwriter.Writer.Push` 给每个 reader 独立队列：慢读者只积压自己队列，不会拖慢推流端和其他读者（背压隔离）。

### 4.5 认证：v1.7.0 的字段变更（我们配置里的坑）

实测源码 `internal/conf/path.go`：
```go
// Authentication (deprecated)
PublishUser / PublishPass / PublishIPs   // deprecated
ReadUser    / ReadPass    / ReadIPs      // deprecated
DisablePublisherOverride                 // deprecated
```
v1.7.0 推荐**全局认证**（`mediamtx.yml` L50+）：
```yaml
authMethod: internal
authInternalUsers:
  - user: viewer
    pass: viewer123
    permissions:
      - action: read
        path: camera
```
**但我们第 3 章写的 path 级 `readUser/viewer + readPass/viewer123` 仍然有效**——源码 conf/path.go L380-445 会把 deprecated 字段自动转换成 `AuthInternalUsers`（为了向后兼容）。所以板测不受影响；笔记保留原配置，但要标注这是旧式写法。

另一个发现：`sourceOnDemand: no` + `source: publisher`（默认）时，源码 conf/path.go L355-357 会报 `'sourceOnDemand' is useless when source is 'publisher'` —— 因为 publisher 模式下本来就是实时推，按需拉流没意义。我们的配置里 `sourceOnDemand: no` 正好是默认值，不触发错误，但这一行其实多余，可删。

---

## 五、和主线的衔接（第 3 章推流）

把源码机制和我们的推流命令对照：

| 我们跑的命令 | 源码里的落点 |
|---|---|
| `mpph264enc gop=30 ... ! h264parse ! rtspclientsink location=rtsp://127.0.0.1:8554/camera` | 客户端 ANNOUNCE→RECORD → `session.onAnnounce`(L96) → `onRecord`(L290) → `stream.WriteRTPPacket` |
| `gst-play-1.0 rtsp://172.18.152.155:8554/camera` | 客户端 DESCRIBE→SETUP→PLAY → `path.doAddReader`(L534) → 拿到 `pa.stream` → `stream.AddReader`(L119) |
| 多个人同时拉同一路 | 多个 reader 拿到**同一个 stream 指针**，各自挂一个 asyncwriter 队列 |
| RTMP/HLS/WebRTC 同时出流 | `writeUnitInner` 把同一个 unit Push 给各协议 reader，各协议 formatprocessor 自行封装（不转码） |
| 网页看 WebRTC | 注意：SDK 的 `MEDIAMTX_FIX_EMBED` 把前端 JS 剥掉了，网页播放界面残缺，建议用 RTSP/RTMP 命令行拉流 |

**gop=30 为什么"秒开"**：`setReady` 后新 reader 加入时，要等下一个关键帧（IDR）才能解出画面。30fps + gop 30 = 1 秒一个关键帧，所以新观众最迟 1 秒出图——这是编码侧参数（GStreamer）和服务器侧 reader 机制（MediaMTX）的配合点。

---

## 六、能否本地重编译/改动

- **可以**：源码 + Go 工具链齐全（SDK 自带 `host-go`）。改 `mediamtx.mk` 或源码后 `make mediamtx` 可重编。
- 但注意 `MEDIAMTX_FIX_EMBED` 是我们改过的地方（剥前端 JS），升级源码版本时这个 hook 要同步适配。
- 想恢复网页 HLS/WebRTC 播放：把 `MEDIAMTX_FIX_EMBED` 去掉，保留 `//go:embed hls.min.js`，并确保 `hls.min.js` 存在（约 500KB，在源码 Makefile 里从 CDN 下载）。

---

## 七、小结

1. **位置**：MediaMTX 是 SDK 的标准 buildroot 包，`buildroot/package/mediamtx/`（配方）+ `dl/mediamtx/`（源码包）+ `output/.../build/mediamtx-1.7.0/`（解压源码）。
2. **可解析**：完整 Go 源码，v1.7.0，MIT 协议，已拉回本地 `mediamtx源码/` 目录。
3. **架构**：`core → path_manager → path（状态机）→ stream（广播中枢）→ 各协议 server`。
4. **一推多拉本质**：N 个 reader 共享同一个 `stream` 指针，`writeUnitInner` 把推流端 RTP 包直接转发（RTSP）或 Push 同一 unit 给其他协议封装——**零转码、异步隔离、低延迟**。
5. **实战提醒**：v1.7.0 的 path 级 `readUser/readPass` 已 deprecated（仍兼容）；网页 HLS/WebRTC 前端被 SDK 剥离，命令行拉流为主。

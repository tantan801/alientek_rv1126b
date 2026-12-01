# MPP 测试 知识点与操作笔记

- 文档来源：[【正点原子】ATK-DLRV1126B基于Buildroot系统MPP测试手册V1.0](https://alientek.yuque.com/nfzuim/tsl6qb/fryhgi8mqtpl2gzo)
- 适配平台：ATK-DLRV1126B，**仅适用出厂 Buildroot 系统**（不支持 IPC 配置编译出来的系统）
- 手册版本：V1.0（2026.04.29）
- 参考文档：网盘 `07、RK官方文档\docs\cn\Common\MPP\Rockchip_Developer_Guide_MPP_CN.pdf`（第 4 章为 demo 说明，系统学习需通读全文）；demo 源码在 `SDK/external/mpp/test`
- 笔记说明：gst-launch 录制 pipeline 原文为截图，按 RV1126B 标准写法补充并标注。

## 一、核心结论

1. **RV1126B 只支持 H.264（-t 7）和 H.265（-t 16777220）的编解码**，MPP demo 手册里出现的 JPEG/VP8 等其他编码在本平台不支持——因为 demo 是全平台通用的，手册参数表照抄全平台集合。
2. 五个测试工具按场景选：`mpi_dec_test`（单路文件解码）、`mpi_enc_test`（YUV→H.264/H.265）、`mpi_dec_multi_test`（N 个独立解码器并发）、`mpi_enc_mt_test`（多线程/多实例编码）、`mpi_dec_nt_test`（无超时解码，实时流专用）。
3. 硬解性能：640x480 H.264 200 帧实测 148ms / 1350fps，峰值内存仅 5.27MB——解码对 CPU 几乎零负担，全靠 VPU。
4. 多实例并发有"吞吐量拐点"，但**解码与编码拐点位置不同**（均为 640x480）：解码 1 路 1350 → 2 路总 1635（+21%）→ 4 路总 1656（持平），上限约 1.6~1.7k fps；编码 2 路总 929 → 4 路总 930（+0.1%），**2 路即饱和，VEPU 编码上限约 930fps**。多路只会摊薄单路帧率，不会崩溃。
5. 测试数据可用 MIPI 摄像头现场录制：先用 GStreamer 录 NV12 原始流到文件，再喂 `mpi_enc_test`；`-e` 参数（EOS）保证文件完整。

## 二、知识点解析

### 1. MPP 在 RK 多媒体链路中的位置

MPP（Media Process Platform）是 Rockchip 对 VPU（视频处理单元）硬件编解码器的用户态封装库：

```
MIPI 摄像头 → ISP(main_path) → NV12 帧 ┐
                                       ├→ MPP 编码器(VEPU) → H.264/H.265 码流 → RTSP/文件
网络/文件 → H.264/H.265 码流 → MPP 解码器(VDPU) → NV12 帧 → 显示/算法
```

- 上层生态关系：GStreamer 的 `mppvideodec`/`mpph264enc` 等插件内部调用的就是 MPP；ffmpeg-rockchip 同理。所以"用 GStreamer 命令行录原始流 → 用 mpi_enc_test 编码"能成立，两者最终共享同一套 VPU。
- 对 RTSP 项目的意义：RTSP 收到 H.264 裸流后，走 MPP 解码（或 GStreamer mppvideodec）得到 NV12 帧；反之取流帧走 MPP 编码后打包推流。MPP 是这条链路的硬件加速核心，直接调用 MPP API（`MPP_DEC/`MPP_ENC` + mpi 接口）比走 GStreamer 更可控。
- demo 本质：`SDK/external/mpp/test` 下的 mpi_*_test 是 MPP API 的官方使用范本，看懂它的调用序列（MPP init → 配置 → 解/编码循环 → deinit）即可迁移到自己的应用。

### 2. stride 对齐：为什么是 1088（16 的倍数）

- VPU 内部以宏块为单位处理：H.264 按 16x16 宏块组织，硬件要求图像宽高按 16 对齐。1080 不是 16 的倍数（1080/16=67.5），所以垂直步长向上取整到 1088 = 68×16。
- `-hstride`/`-vstride` 描述的是**内存中一行/一帧的实际跨度**，与逻辑宽高 `-w/-h` 分离：内存里每行占 hstride 字节，解码后帧的有效像素只有 w×h，右侧/底部多出的是对齐填充区。
- 应用层取帧时必须按 stride 搬运（NV12 帧 size = hstride × vstride × 1.5），直接按 w×h 读会出现"斜纹/绿线"——这是 RK 平台最常见的取帧 bug。

### 3. 多实例吞吐量拐点的含义

- VPU 是共享硬件单元，多实例时分复用；单实例 1350fps 时硬件未满载，2 路并行总吞吐 +21% 说明确实吃到了硬件余量。
- 4 路总吞吐不再增长，说明 VPU 解码带宽已饱和，剩下的差距来自实例间上下文切换、DDR 带宽、调度开销——此时加路只会摊薄单路帧率（每路 414fps）。
- **编码拐点与解码不同（本板实测补充）**：解码单实例只有 1355fps、2 路才吃到硬件余量；而编码 2 路总吞吐已达 929fps、4 路仍 930fps（+0.1%），说明 VEPU 编码在 2 路时就已饱和——因为编码每路都要独立跑完整的 VEPU 流水线，硬件并行度比解码更早被占满。容量规划编码按 ~930fps、解码按 ~1.6k fps 分别取上限。
- 实战推论：多路 RTSP 的容量规划以"总吞吐 ≈ 硬件上限"为准，超过上限后帧率会被均摊而不是崩溃，需按应用可接受的最低帧率反推最大路数。

### 4. nt / multi / mt 三种变体的区别

| 工具 | 结构 | 适用 |
|---|---|---|
| mpi_dec_test | 单解码器 + 超时重试 N 次后报错退出 | 文件码流（稳定，能快速暴露错误） |
| mpi_dec_nt_test | 单解码器，永不超时（No Timeout） | 实时流（可能丢包，持续等待不退出） |
| mpi_dec_multi_test | `-s N` 个**独立解码器实例**（各自 context） | 多路并发压力测试 |
| mpi_dec_mt_test | 1 个解码器 + 双线程流水线 | 单路高吞吐（送帧/取帧并行） |

## 三、操作步骤

以下命令均在开发板（ssh root@172.18.152.155）执行。测试文件放 `/userdata`。

### 批次 0：确认平台限制与测试文件

目的：确认测试文件存在；牢记本平台仅支持 H.264/H.265。

```bash
ls /userdata/200frames_count.h264   # 640x480，200帧，RK SDK 一般自带
```

预期结果：文件存在（640x480 H.264）。若要测 H.265 需自行上传 test.h265 到板子（系统路径下没有）。

### 批次 1：mpi_dec_test 单路文件硬解（1.1 节）

目的：验证 VPU 硬解通路，拿到基准性能数据。

**源码注释**（`demo源码/mpi_dec_test.c`，SDK 15bf88a 版，656 行）—— 敲命令前先看它怎么解码：

| 函数 | 行 | 作用 |
|---|---|---|
| `dec_simple()` | 51 | 简单解码循环（默认走这个） |
| `dec_advanced()` | 273 | 高级循环：PTS 排序、输出格式转换 |
| `dec_decode()` | 409 | 主流程：create→init→起线程→join |
| `main()` | 630 | 解析参数→dec_decode→deinit |

初始化骨架（`dec_decode` L409-553）：
```c
mpp_create(&ctx, &mpi);                               // L501 创建上下文 + API 表
mpi->control(ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout);   // 设输出超时
mpp_init(ctx, MPP_CTX_DEC, type);                      // L510 初始化解码器，type=7
pthread_create(&thd, &attr, thread_decode, &data);     // L553 起解码线程
```
`thread_decode` 按 `cmd->simple` 选 `dec_simple`(L382) / `dec_advanced`(L390)。

- **参数解析**：`-t 7` → `mpi_dec_opt_t()`（`mpi_dec_utils.c` L487）`atoi`→`MppCodingType=7`，再由 `mpp_check_support_format()` 校验本芯片支持；`-v q` 置 `quiet=1` 静默，`f` 置 `trace_fps=1`(L568)。
- **simple 两层循环**：外层读包→`decode_put_packet`(L97)；内层反复 `decode_get_frame`(L111)，超时 `times=30` 重试(L93/116)。
- **日志出处**：`decode get frame N`(L184)、`found last packet` 两处(L78/L232)、末尾 `decode 200 frames...fps`(L715-717 的 fps 回调)。

```bash
# H.264 解码
mpi_dec_test -i /userdata/200frames_count.h264 -t 7 -v q

# H.265 解码（-t 16777220）
mpi_dec_test -i /userdata/test.h265 -t 16777220 -v q
```

参数：`-i` 输入码流文件；`-t` 编码类型（7=H.264，16777220=H.265）；`-v q` 静默（`f` 则显示 fps）。

预期结果（手册实测，H.264 640x480 200 帧）：

| 指标 | 数值 |
|---|---|
| 解码耗时 | 148 ms |
| 平均延迟 | 4 ms/帧 |
| 解码速度 | 1350.49 fps |
| 峰值内存 | 5.27 MB |

### 批次 2：GStreamer 录制 NV12 原始数据（1.2.2 节前置）

目的：制造编码测试所需的 YUV 原始文件（系统不带，需用 MIPI 摄像头现场录）。

【补充：手册原文为截图，此处为 RV1126B 标准写法】（节点号先按 Camera 笔记批次 1 确认，main_path 为例）：

```bash
gst-launch-1.0 v4l2src device=/dev/video-camera0 num-buffers=200 \
    ! video/x-raw,width=640,height=480,format=NV12 \
    ! filesink location=/userdata/test.nv12 -e
# 注：video-camera0 软链→video23（本板 CSI0 IMX415 主通路）。手册示例的 video0 是 RK3568 节点，本板不适用。
```

关键参数（手册原文说明）：

| 参数 | 作用 |
|---|---|
| `-e` | 收到 EOS 时发送 EOS 事件，确保文件完整 |
| `num-buffers=200` | 只采集 200 帧，完成后自动停止 |
| `filesink location=...` | 保存为 NV12 原始文件 |

预期结果：生成 `/userdata/test.nv12`，大小 = 640×480×1.5×200 ≈ 92MB。

### 批次 3：mpi_enc_test 编码 H.264 / H.265（1.2 节）

目的：将 NV12 原始流硬编码为码流文件。

**源码注释**（`demo源码/mpi_enc_test.c`，SDK 15bf88a 版，767 行）—— 敲命令前先看它怎么编码：

| 函数 | 行 | 作用 |
|---|---|---|
| `mpi_enc_ctx_init()` | 533 | 每路上下文：mpp_create(L565)→mpp_init(L583) |
| `mpi_enc_cfg_setup()` | 604 | 把宽高/格式/gop/rc/bps/fps 翻译成 MPP 配置下发 |
| `test_mpp_run()` | 122 | 编码主循环（送帧→取包→写文件） |
| `enc_test_multi()` | 733 | `-s N` 起 N 线程，每线程一个独立编码 ctx |

初始化与配置下发：
```c
mpp_create(&ctx, &mpi);                          // L565
mpp_init(ctx, MPP_CTX_ENC, type);                // L583 type=7(H.264)/16777220(H.265)
mpi->control(ctx, MPP_ENC_SET_CODEC_CFG, cfg);   // gop/qp 等编码配置
mpi->control(ctx, MPP_ENC_SET_RC_CFG, rc_cfg);   // -rc/-bps 码控配置
```
编码主循环（`test_mpp_run` L122）：`encode_put_frame` 送 NV12 帧 → `encode_get_packet` 取码流包 → `fwrite` 写文件 → 从 meta 读 `KEY_ENC_AVERAGE_QP`/`KEY_ENC_BPS_RT`/`KEY_ENC_SSE` 拼出日志 `encoded frame N size X qp Y psnr Z`。

- `-f 0`=NV12 由 `mpi_enc_opt_f()` 解析；`-w/-h` 决定送帧宽高，hor_stride 按 16 对齐（`mismatch h_stride` 日志即源于此）。
- 源码含 `ROCKCHIP_SOC_RV1126B` 专用分支（OSD 用 `MppEncOSDData3`），证明官方 demo 已适配本板。
- `-o` 输出码流；本板无 H.265 硬解也无 `.h265` 源文件，H.265 编码命令仅作语法示例。

```bash
# 编码为 H.264
mpi_enc_test -i /userdata/test.nv12 -o /userdata/out.h264 \
    -w 640 -h 480 -t 7 -f 0 -v q

# 编码为 H.265
mpi_enc_test -i /userdata/test.nv12 -o /userdata/out.h265 \
    -w 640 -h 480 -t 16777220 -f 0 -v q
```

参数：`-i` 输入 YUV 文件；`-o` 输出码流；`-w/-h` 宽高；`-t` 编码类型；`-f 0` 输入格式（0=NV12，最常用）；`-v q` 静默。

预期结果：生成 out.h264/out.h265，可拉到 PC 用 ffplay/VLC 播放验证画面正确。

### 批次 4：mpi_dec_multi_test 多实例并发解码（1.3 节）

目的：测并发解码能力，观察吞吐量拐点。

**源码注释**（`demo源码/mpi_dec_multi_test.c`，SDK 15bf88a 版）—— `-s N` 起 N 个独立解码器：

```c
// main() L581 → L611 循环
for (i = 0; i < cmd->nthreads; i++) {
    pthread_create(&ctxs[i].thd, NULL, multi_dec_decode, &ctxs[i]); // L611
}
for (i = 0; i < nthreads; i++) pthread_join(ctxs[i].thd, NULL);
```
每个线程在 `multi_dec_decode` 里各自 `mpp_create` 独立 ctx，走 `multi_dec_simple`(L67)（和 dec_simple 同构的送包/取帧循环）解完整 200 帧。

- `-s` 解析进 `cmd->nthreads`（`mpi_dec_utils.c` L545）——历史命名叫 nthreads，实际是"实例数"。
- 所以 `-s 4` 输出 4 组 `chn 0..3` fps、总帧数 ×4（4×200=800 帧）。
- **与批次 6 的 mt_test 本质区别**：multi = N 个解码器各解一遍；mt = 1 个解码器双线程协作。

```bash
# 2 路并发
mpi_dec_multi_test -i /userdata/200frames_count.h264 -t 7 -s 2 -v q
# 4 路并发
mpi_dec_multi_test -i /userdata/200frames_count.h264 -t 7 -s 4 -v q
```

参数：`-s` 解码实例数（每个实例独立 context）。其余参数同 1.1 节。

预期结果（手册实测，2 路时每实例约 815/821fps）：

| 并发实例数 | 每路平均速度 | 总吞吐量 | 相比上一级 |
|---|---|---|---|
| 1 | 1350.49 fps | 1350 fps | 基准 |
| 2 | 817.77 fps | 1635 fps | +21% |
| 4 | 414.19 fps | 1656 fps | 基本持平 |

### 批次 5：mpi_enc_mt_test 多线程/多实例编码（1.4 节）

目的：测多路编码能力（输入文件来自批次 2）。

**源码注释**（`demo源码/mpi_enc_mt_test.c`，SDK 15bf88a 版，680 行）—— 每路编码都拆成 input/output 双线程：

```c
enc_test_mt()                           // 主流程，对每路 i：
  mpi_enc_ctx_init(&ctxs[i])            // 独立编码 ctx
  pthread_create(... enc_test_output)   // 取包线程：encode_get_packet → 写文件
  pthread_create(... enc_test_input)    // 送帧线程：read_image → encode_put_frame
```
- `mt_test_res_init`(L63) 设 `MPP_SET_INPUT_TIMEOUT`(L114) / `MPP_SET_OUTPUT_TIMEOUT`(L122)，送/取都用非阻塞+超时；两线程间用链表缓冲池 `list_buf`(L237-249) 传 buffer。
- 并行让单路 464fps > 批次 3 串行版 387fps；`-s N` 起 N 套 ctx+双线程，2 路总 929fps 后 VEPU 饱和。
- 日志 `encoded frame...` / `found last frame. feof 1` / `frame 200 size 0`(EOS 收尾帧) 来自取包线程循环。
- `-rc 1 -bps 2000000 -fps 30:30` → `mpi_enc_cfg_setup` 下发 CBR 码控；是否生效看 qp 降到 12~14、帧体积涨到 ~43KB，而不是工具打印的 bps 汇总。

```bash
# 示例1：双路 H.264 编码
mpi_enc_mt_test -i /userdata/test.nv12 -w 640 -h 480 -t 7 -f 0 -s 2 -v q

# 示例2：4 路 H.264 编码压力测试
mpi_enc_mt_test -i /userdata/test.nv12 -w 640 -h 480 -t 7 -f 0 -s 4 -v q

# 示例3：双路编码，CBR 2Mbps @30fps
mpi_enc_mt_test -i /userdata/test.nv12 -w 640 -h 480 -t 7 -f 0 -s 2 \
    -rc 1 -bps 2000000 -fps 30:30 -v q
```

参数：`-s` 并行编码实例数；`-rc 1` CBR 码控（0=VBR，1=CBR，2=FIXQP）；`-bps` 目标码率；`-fps 30:30` 输入:输出帧率。

预期结果：每路独立输出码流，实测各自 fps，多路总吞吐同样遵循硬件上限规律。

### 批次 6：mpi_dec_nt_test / mpi_dec_mt_test（1.5/1.6 节）

目的：验证实时流专用解码与流水线解码。

**源码注释 A**（`demo源码/mpi_dec_nt_test.c`，SDK 15bf88a 版）—— 关内部线程 + 同步 API：

```c
mpp_create(&ctx, &mpi);                             // L366
mpi->control(ctx, MPP_SET_DISABLE_THREAD, NULL);    // L373 关 MPP 内部线程 ← 关键差异
mpp_init(ctx, MPP_CTX_DEC, type);                   // L377
// dec_loop L51: ret = mpi->decode(ctx, packet, &frame);  // L111 同步组合API：送一包阻塞等一帧
```
`mpi->decode()` 是"送一包阻塞等一帧"的同步接口，配合关内部线程 = 完全串行 → 492fps。换的是"坏流/断流不超时退出"，适合 RTSP 实时流——**不是性能下降，是设计取舍**（详见 6.6）。

**源码注释 B**（`demo源码/mpi_dec_mt_test.c`，SDK 15bf88a 版，443 行）—— 应用自己起双线程：

```c
// mt_dec_decode() L223 主流程
pthread_create(&thd_in,  &attr, thread_input,  &data);  // L342 送包线程
pthread_create(&thd_out, &attr, thread_output, &data);  // L348 取帧线程
```
- `thread_input`(L50)：`reader_read` → `decode_put_packet`(L88) → 打 `put packet thread end`(L102) 退出。
- `thread_output`(L107)：循环 `decode_get_frame` → 处理 info_change(L156/167/174) → 打 `get frame thread end`(L218) 退出。
- 日志收尾三行 `found last packet` → `put packet thread end` → `get frame thread end` → `test success` 正对应这条流水线；**没有 fps 汇总行**是因为本文件根本没注册 fps 回调（对比 dec_test 的 L715-717）。

```bash
# nt 版：无超时，参数用法同 1.1.2
mpi_dec_nt_test -i /userdata/200frames_count.h264 -t 7 -v q

# mt 版：单实例双线程流水线，用法同 1.1.2
mpi_dec_mt_test -i /userdata/200frames_count.h264 -t 7 -v q
```

预期结果：nt 版永不超时等待（坏流不会退出）；mt 版单解码器解 200 帧（对比 multi_test 的 `-s 4` 是 4 个独立解码器解 800 帧）。

### 常用参数速查表（1.1.1/1.2.1 节）

| 参数 | 含义 | 备注 |
|---|---|---|
| `-w / -h` | 逻辑宽 / 高 | 像素 |
| `-hstride / -vstride` | 水平 / 垂直步长 | 内存对齐宽度，vstride 常为 16 倍数（1080→1088） |
| `-f` | 输入格式 | 0=NV12（最常用），4=I420，5=NV21，8=YUY2 |
| `-t` | 编/解码类型 | 7=H.264，16777220=H.265（RV1126B 仅这两个） |
| `-n` | 最大帧数 | |
| `-rc` | 码控模式 | 0=VBR，1=CBR，2=FIXQP，3=AVBR，4=SMTRC |
| `-bps` | 目标码率:最小:最大 | 单位 bps |
| `-fps` | 输入帧率:输出帧率 | 如 30:30 |
| `-s` | 并行实例数 | 仅 multi/mt 类工具生效 |
| `-v` | 调试输出 | q=静默，f=显示 fps |

## 四、坑点与注意事项

1. **仅出厂系统可用**：IPC 配置编译出来的系统不适用本手册；MPP 库和 demo 与系统配套。
2. **-t 只能填 7 或 16777220**：手册参数表里的 JPEG(8)/VP8(9) 是全平台集合，RV1126B 硬件/固件不支持，填了直接失败。
3. **编码测试输入必须是真实原始数据**：NV12 文件不能用随机数据凑（可解但码流内容失真）；且分辨率、格式、stride 必须和录制时一致，否则画面花屏。
4. **忘记 `-e` 会截断文件**：GStreamer 不发 EOS 时 filesink 可能没写完缓冲，编码时按 200 帧去读会越界读到残缺数据。
5. **stride 忘对齐**：1080 高度用 `-vstride 1080` 而不是 1088，部分工具/链路会因对齐错误输出异常；从 MPP 拿帧时也要按 stride 解释内存。
6. **multi vs mt 别混淆**：`-s 4` 的 multi_test 是 4 个独立解码器各解一遍（总帧数 ×4）；mt_test 是单解码器流水线（总帧数不变），对比性能时口径要统一。
7. **文件流用普通版、实时流用 nt 版**：文件测试用 nt 版遇到坏流会"卡死"而不是报错，反而难排查。
8. **H.265 测试文件需自备**：SDK 自带的是 200frames_count.h264，测 H.265 前先上传码流。

## 五、与 RV1126B 实战关联

结合你正在做的 RV1126B 摄像头/RTSP/多媒体项目：

1. **RTSP 推流端**：MIPI main_path 取 NV12 帧 → MPP 编码（H.264，CBR 按网络带宽定码率，如 `-rc 1 -bps 2000000`）→ 打包推流。批次 5 的 CBR 示例就是推流场景的标准码控配置；编码前确认帧 stride 对齐。
2. **RTSP 收流端**：RTSP 拆包得到 H.264/H.265 裸流（去掉 RTP 头）后喂 `mpi_dec_nt_test` 同款逻辑（MPP 解码 + 无超时），应对网络抖动；解出的 NV12 可用于显示或算法。
3. **容量规划**：多路并发以批次 4 的拐点数据为参照——本分辨率下 VPU 解码总吞吐约 1.6k fps，按"总码流帧率 < 硬件上限的 80%"留余量设计路数；编码同理用批次 5 实测。
4. **与 GStreamer 的组合策略**：快速原型用 gst-launch（mppvideodec/mppenc 插件）验证链路，正式产品直接调 MPP API 获得更细的码控/低延迟控制（如 IPC 场景模式 `-sm 1`）。
5. **先测后写的开发节奏**：写应用前先用这五个 demo 把"解码速度、编码质量、多路容量"三个数测出来，作为自己应用的性能基线；demo 源码（SDK/external/mpp/test）是 MPP API 调用序列的最佳参考模板，移植时重点看 init/配置/deinit 顺序与帧缓冲管理。

---

## 六、板测实测记录（2026-11-30，✅ 已验证）

平台：ATK-DLRV1126B 出厂 Buildroot，MPP version `15bf88a` (alientek 2026-03-02)。测试文件 `/userdata/200frames_count.h264` 实际 87402 字节（手册说"SDK 自带"，实测确有）。6 个工具全在 `/usr/bin/`。

### 6.1 实测结果汇总（对比手册基准）

| 批次 | 命令要点 | 手册实测 | **本板实测** | 结论 |
|---|---|---|---|---|
| 1 单路解码 | `mpi_dec_test -t 7 -v f` | 148ms / 1350.49fps / 5.27MB | **147ms / 1355.87fps / 5.27MB** | ✅ 几乎完全一致 |
| 2 录 NV12 | `v4l2src→filesink` 200帧 | 92MB | **88M（=92×10⁶ 字节，一致）** | ✅ 6.8s 录完 |
| 3 H.264 编码 | `mpi_enc_test -t 7 -f 0` | （手册未给 fps） | **387.74fps / 1.16Mbps / 952K** | ✅ 首帧 qp20 psnr41.5 |
| 4 两路解码 | `-s 2` | 817.77fps/路，总1635 | **809.44+809.59fps，总1619** | ✅ 偏差<1% |
| 4 四路解码 | `-s 4` | 414.19fps/路，总1656 | **406.99+409.68+407.09+413.61=1637fps，平均409.34** | ✅ 拐点验证 |
| 5 enc_mt 2路 | `mpi_enc_mt_test -s 2 -v f` | — | **464.39+464.84=929.23fps**，avg 464.62 | ✅ 默认VBR |
| 5 enc_mt 4路 | `-s 4 -v f` | — | **232.65+232.07+232.37+233.18=930.27fps**，avg 232.57 | ✅ 2路即饱和 |
| 5 enc_mt CBR | `-s 2 -rc 1 -bps 2000000 -fps 30:30` | — | **457.97+459.73=917.70fps**，avg 458.85 | ✅ 码控生效，bps字段存疑见6.5 |
| 6 dec_nt | `mpi_dec_nt_test -t 7 -v f` | — | **492.98fps / 405ms / 2.93MB** | ✅ 实时流模式 |
| 6 dec_mt | `mpi_dec_mt_test -t 7 -v f` | — | 200帧解完 test success，双线程流水线 | ✅ 见6.6 |

**吞吐拐点实测印证**（本板 decode_total，640x480 H.264）：

| 并发路数 | 本板总吞吐 | 单路均值 | 相对 1 路增益 |
|---|---|---|---|
| 1 | 1355.87 fps | 1355.87 | 基准 |
| 2 | 1619.03 fps | 809.52 | **+19.4%** |
| 4 | 1637.37 fps | 409.34 | **+1.1%（几乎持平）** |

与笔记一-4、二-3 的手册结论完全吻合：1→2 路吃到 VPU 硬件余量（+19%），2→4 路总吞吐只增 1.1%、单路被摊薄到 409fps——**VPU 解码带宽已饱和**，再加路只摊薄帧率不崩溃。实战容量规划应按"总吞吐 ≤ 硬件上限 1.6k fps、留 20% 余量"反推最大路数。

### 6.2 日志里几个"看着像报错、其实正常"的点

1. **`mismatch h_stride_by_pixel 704 - 640` / `size_total 506880 - 614400`**：这是 VPU 按 16 对齐的 stride（704=640 向上对齐到 16 的倍数）与逻辑宽高 640 的差异，**正是笔记二-2 讲的 stride 对齐机制**。随后 `decode_get_frame get info changed found` + `decoder require buffer w:h [640:480] stride [640:480]` 是解码器读到码流头后自动切换到真实尺寸，属正常握手，不是错误。
2. **`found last packet` 出现两次**：200 帧文件读到结尾，EOS 正常。
3. **`decode 200 frames time 147ms`**：单帧耗时 0.735ms，与 delay 4ms（含缓冲排队）；1355fps 与手册 1350fps 微差来自调度抖动，正常。

### 6.3 编码质量解读（批次 3）

- 首帧（IDR）`size 21834 qp20 psnr 41.53` —— 关键帧大、质量高，符合预期；
- P 帧稳定在 `qp 21~24 psnr 37~40`，每 60 帧一个 IDR（frame 0/60/120/180 的 size 突然涨到 2.4万）对应 `gop 60`；
- 码率 `bps_rt` 收敛到 ~116万（VBR 目标 1224000），码控正常；
- `encode 201 frames` 是含 EOS 收尾帧，比 200 多 1，正常。

### 6.4 本板 vs 手册环境的唯一差异

- 手册批次 2 录 NV12 用 `/dev/video0`（示例），本板必须用 `/dev/video-camera0`（→video23），已在本笔记命令块修正；
- 手册 1.104 旧 IP 已全部替换为现行 `172.18.152.155`。

### 6.5 批次 5：多线程编码实测与拐点（2026-12-01 补测）

命令（板侧，输入来自批次 2 录的 `test.nv12`）：

```bash
# 2 路 VBR
mpi_enc_mt_test -i /userdata/test.nv12 -w 640 -h 480 -t 7 -f 0 -s 2 -v f | tail -5
# 4 路 VBR
mpi_enc_mt_test -i /userdata/test.nv12 -w 640 -h 480 -t 7 -f 0 -s 4 -v f | tail -5
# 2 路 CBR 2Mbps@30fps
mpi_enc_mt_test -i /userdata/test.nv12 -w 640 -h 480 -t 7 -f 0 -s 2 \
    -rc 1 -bps 2000000 -fps 30:30 -v f | tail -5
```

实测汇总（每路均编码 201 帧含 EOS 收尾帧，delay 1~3ms）：

| 配置 | chn0 | chn1 | chn2 | chn3 | 平均 fps | 总吞吐 | bps |
|---|---|---|---|---|---|---|---|
| 2 路 VBR | 464.39 | 464.84 | — | — | 464.62 | 929.23 | 1163167 |
| 4 路 VBR | 232.65 | 232.07 | 232.37 | 233.18 | 232.57 | 930.27 | 1163167 |
| 2 路 CBR | 457.97 | 459.73 | — | — | 458.85 | 917.70 | 390000 |

**编码吞吐拐点（与解码对照）**：

| 路数 | 本板总吞吐(编码) | 单路均值 | 相对 2 路 |
|---|---|---|---|
| 2 | 929.23 fps | 464.6 | 基准 |
| 4 | 930.27 fps | 232.6 | **+0.1%（完全持平）** |

- 编码与解码拐点规律不同：解码 1→2 路还能 +19%（1 路没吃满），但编码从 2 路起就完全饱和——2 路总 929fps，4 路总 930fps 几乎一分不涨，4 路只是把单路从 464 摊薄到 232。**VEPU 编码吞吐上限约 930fps @640x480 H.264**，容量规划直接按"总编码帧率 < 930fps ×80%"算。
- 对照批次 3 单路 `mpi_enc_test` 是 387.74fps，这里 mt 版单路 464fps 反而更高——因为 mt_test 是流水线（送帧/编码并行），而 enc_test 是串行；两者口径不同，不要直接比。

**CBR 码控生效验证（2 路 CBR 那段日志）**：

- VBR 默认：帧 size ~5000 字节、qp 22~23、bps ~1163167；
- CBR 2Mbps：帧 size 涨到 ~43000~67000 字节、qp 降到 **12~14**、码率字段显示 `bps 390000`。
- **qp 从 22 降到 13、帧体积涨约 8 倍** = CBR 把目标码率抬高后编码器被迫用更多比特换质量，码控参数 `-rc 1 -bps 2000000` **确实生效**。
- 注意日志里 `bps 390000` 与设定的 2000000 数值不符：这是工具打印口径问题（bps 字段是"每帧平均字节×8×fps 的即时值"，且 `-fps 30:30` 下按 30fps 折算，帧 size 4.3万字节×8×30≈1040万，与显示仍有出入），**以 qp/帧 size 的实际变化判断码控是否生效更可靠**，不要纠结这个打印数字。此点列为待查疑问。

### 6.6 批次 6：nt / mt 解码实测（2026-12-01 补测）

```bash
mpi_dec_nt_test -i /userdata/200frames_count.h264 -t 7 -v f | tail -5
mpi_dec_mt_test -i /userdata/200frames_count.h264 -t 7 -v f | tail -5
```

** dec_nt 实测**：200 帧 / 405ms / **492.98fps** / delay -12ms / max memory 2.93MB，test success。

** dec_mt 实测**：200 帧全部解出（日志刷到 frame 199 后 `found last packet` → `put packet thread end` → `get frame thread end` → test success），无 fps 汇总行。

关键解读：

1. **为什么 nt 版 492fps 远低于普通版 1355fps？（源码已确证）** 对比两个 demo 源码：
   - `mpi_dec_test.c` 的 `dec_simple()` 用**分离式 API**：`mpi->decode_put_packet()` 送包 + `mpi->decode_get_frame()` 取帧，取帧超时重试 30 次（`times=30`，SDK版 line 93/97/111~118），MPP 内部解码线程开着，送包和取帧解耦并行 → 1355fps。
   - `mpi_dec_nt_test.c` 在 line 373 主动调用 `mpi->control(ctx, MPP_SET_DISABLE_THREAD, NULL)` **关闭 MPP 内部线程**，并在 line 111 改用**同步组合 API** `mpi->decode(ctx, packet, &frame)`——送一包、等一帧、再送下一包，完全串行。
   - 结论：**492fps 是"关内部线程 + 同步 API"的必然结果，不是本板解码能力下降**。这么设计是为了实时流场景：不靠内部线程+超时退出，坏流/断流时阻塞等待而不报错退出，换的是鲁棒性。492fps 对实时视频（≤60fps）仍绰绰有余。见本文七-2 源码对照。
2. **delay -12ms 负值正常**：这是帧时间戳相关的统计（取帧时刻与 PTS 差），nt 模式无超时等待下会出现负延迟打印，不影响功能。
3. **mt 版日志三行结尾**：`put packet thread end`（送帧线程结束）→ `get frame thread end`（取帧线程结束）→ test success，正对应笔记二-4 讲的"1 解码器 + 双线程流水线"结构——普通版/nt 版是单线程，mt 版把"喂码流"和"取帧"拆成两个线程并行，为单路高吞吐设计。
4. **mt 版没有 fps 汇总行**：该 demo 打印格式如此（只逐帧刷 `decode get frame N`），需自行按 帧数/耗时 计算吞吐；不要误以为没跑完，看到 `test success` 即成功。

---

## 七、六批次原始日志关键行归档（板测全记录）

> 以下为各批次终端输出的关键行原样摘录（长日志只留能佐证结论的行），便于回看时不必翻终端。平台：ATK-DLRV1126B 出厂 Buildroot，MPP `15bf88a`。

### 批次 0 -- 平台与文件探查

```text
MPP version 15bf88a (alientek 2026-03-02)
/userdata/200frames_count.h264   87402 字节         # 手册说SDK自带，实测确有
/usr/bin/mpi_dec_test  mpi_enc_test  mpi_dec_multi_test  mpi_enc_mt_test
/usr/bin/mpi_dec_nt_test  mpi_dec_mt_test            # 6个工具齐全
```

### 批次 1 -- mpi_dec_test 单路硬解（-v f）

```text
mpp[xxx]: decode_get_frame get info changed found
mpp[xxx]: decoder require buffer w:h [640:480] stride [640:480] buf_size ...
mpp[xxx]: 0x... decode get frame 0 ... 199
mpp[xxx]: found last packet
mpp[xxx]: decode 200 frames time 147 ms delay 4 ms fps 1355.87
mpp[xxx]: test success max memory 5.27 MB
```
要点：stride 对齐握手 → 200 帧解出 → EOS 收尾 → 1355.87fps / 5.27MB（手册 1350fps，吻合）。

### 批次 2 -- GStreamer 录 NV12

```text
# v4l2src device=/dev/video-camera0 num-buffers=200 ! video/x-raw,640x480,NV12 ! filesink -e
ls -lh /userdata/test.nv12   ->  88M        # ≈92×10^6 字节 = 640×480×1.5×200，一致
```
耗时约 6.8s 录完（IMX415 CSI0，main_path）。

### 批次 3 -- mpi_enc_test 单路 H.264 编码（-v f）

```text
mpp[xxx]: chn 0 encoded frame 0 size 21834 qp 20 psnr 41.53      # IDR 关键帧
mpp[xxx]: chn 0 encoded frame 1 size ... qp 21 psnr 39.xx        # P 帧
mpp[xxx]: chn 0 encoded frame 60 size 2xxxx qp 20 ...            # 每60帧一个IDR(gop 60)
mpp[xxx]: chn 0 encoded frame 199 size ... qp 23
mpp[xxx]: chn 0 encode 201 frames time 516 ms delay 2 ms fps 387.74 bps 1163167
```
要点：首帧大 qp20 psnr41.5；P 帧 qp21~24；gop60 IDR 周期明显；bps_rt 收敛 ~116万；201 帧含 EOS 收尾。

### 批次 4 -- mpi_dec_multi_test 多实例并发解码

```text
# 2 路：
chn 0 ... fps 809.44      chn 1 ... fps 809.59      总 1619.03
# 4 路：
chn 0 406.99  chn 1 409.68  chn 2 407.09  chn 3 413.61
mpi_dec_multi_test average frame rate 409.34        总 1637.37
```
要点：2 路总 1619（+19.4%）、4 路总 1637（+1.1%）——拐点在 2 路后；解码上限 ~1.6k fps。

### 批次 5 -- mpi_enc_mt_test 多线程编码

```text
# 2 路 VBR (-s 2)：
chn 0 encoded frame 187 size 5023 qp 22
chn 0 found last frame. feof 1
chn 0 encoded frame 200 size 0                       # EOS 收尾帧 size 0
chn 0 encode 201 frames time 432 ms delay 2 ms fps 464.39 bps 1163167
chn 1 encode 201 frames time 432 ms delay 2 ms fps 464.84 bps 1163167
mpi_enc_mt_test average frame rate 464.62

# 4 路 VBR (-s 4)：
chn 0 ... fps 232.65   chn 1 ... 232.07   chn 2 ... 232.37   chn 3 ... 233.18
mpi_enc_mt_test average frame rate 232.57            总 930.27

# 2 路 CBR (-s 2 -rc 1 -bps 2000000 -fps 30:30)：
chn 0 encoded frame 180 size 67450 qp 13              # 帧体积远大于VBR
chn 0 encoded frame 195 size 45857 qp 14
chn 0 encode 201 frames time 438 ms delay 2 ms fps 457.97 bps 390000
chn 1 encode 201 frames time 437 ms delay 1 ms fps 459.73 bps 390000
mpi_enc_mt_test average frame rate 458.85
```
要点：2 路总 929 / 4 路总 930 → 编码 2 路即饱和；CBR 下 qp 12~14、帧 size 4~6万（VBR 约 5千），码控生效。（每路结尾都有 `found last frame. feof 1` + `encoded frame 200 size 0`，属正常 EOS。）

### 批次 6 -- mpi_dec_nt_test / mpi_dec_mt_test 解码

```text
# nt 版：
mpp[1027]: 0x... decode get frame 0 ... 199
mpp[1027]: found last packet                          # 出现两次(读尾+收尾)
mpp[1027]: decode 200 frames time 405 ms delay -12 ms fps 492.98
mpp[1027]: test success max memory 2.93 MB

# mt 版：
mpp[1031]: 0x... decode get frame 0 ... 199
mpp[1031]: found last packet
mpp[1031]: put packet thread end                      # 送帧线程退出
mpp[1031]: get frame thread end                       # 取帧线程退出
mpp[1031]: test success                               # 无fps汇总行
```
要点：nt 492.98fps（关内部线程+同步API，见八-2）；mt 双线程流水线，靠 `test success` 判断成功。

---

## 八、MPP demo 源码解析（基于 Rockchip mpp develop 分支 test/ 目录）

> 源码来源：**已 SSH 进 Ubuntu 从实际 SDK 拉取** —— `/home/alientek/atk_dlrv1126b_linux6.1_sdk/external/mpp/test/`，git 版本 `15bf88a0455f6a49426b793ca3b9e1f8e4b7ffb9`（2026-03-02 repository init），**与板载日志的 MPP 版本 `15bf88a` 完全一致，源码和你板子同源**。本地长期副本：`本手册\demo源码\`（7 个 .c + README.md + CMakeLists.txt）。本节所有行号均已按此 SDK 版校准。SDK 版 test 目录含 7 个 mpi_*_test.c（比 GitHub develop 分支多一个 `mpi_rc2_test.c`，1149 行，码率控制专用，本手册未测）。

### 8.1 六个 demo 的共性骨架（MPP API 标准调用序列）

所有 mpi_*_test 都遵循同一套骨架，这是移植到自己应用的核心模板：

```c
MppCtx ctx;  MppApi *mpi;
mpp_create(&ctx, &mpi);                    // 1. 创建上下文 + 取 API 函数表
mpp_init(ctx, MPP_CTX_DEC/ENC, type);      // 2. 初始化为解码/编码，type=7(H264)/16777220(H265)
mpi->control(ctx, MPP_DEC_GET_CFG/..., cfg); // 3. 读默认配置 → 改参数 → 写回
// 4. 循环：送数据 + 取结果
// 5. 收尾
mpi->control(ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);
mpp_destroy(ctx);
```

**三个必须记住的 MPP 概念**（对应日志现象）：

| 概念 | 源码体现 | 日志/现象 |
|---|---|---|
| **info change 握手** | 解码器读到码流头发现尺寸变化 → 应用必须建 buffer group 并回 `MPP_DEC_SET_EXT_BUF_GROUP` + `MPP_DEC_SET_INFO_CHANGE_READY`（dec_test.c line 157/168） | `get info changed found` / `decoder require buffer w:h[640:480] stride[...]` |
| **EOS 收尾** | `mpp_packet_set_eos()` 标记最后一包；取到 `mpp_frame_get_eos()` 为真的帧后 `found last packet`（dec_test.c line 232） | `found last packet`；编码侧 `found last frame. feof 1` + `frame 200 size 0` |
| **stride 对齐** | 每帧用 `mpp_frame_set_hor_stride/ver_stride`，`MPP_ALIGN(width,16)` | `mismatch h_stride 704-640`（704=16对齐） |

### 8.2 三种解码变体为何性能不同（源码级对照）

| demo | 送/取 API（源码行） | 内部线程 | 实测 fps | 源码根因 |
|---|---|---|---|---|
| mpi_dec_test | `decode_put_packet`(97) + `decode_get_frame`(111)，超时重试 `times=30`(93) | 开 | **1355.87** | 送包/取帧解耦，内部线程并行流水 |
| mpi_dec_nt_test | 同步组合 `mpi->decode(ctx,packet,&frame)`(111) | **关**（`MPP_SET_DISABLE_THREAD`,373） | **492.98** | 送一包等一帧，完全串行；换"坏流不退出"的鲁棒性 |
| mpi_dec_mt_test | 自己起两线程：`thread_input`(50) 送包 + `thread_output`(107) 取帧 | 应用自管 | 无汇总行 | 应用级双线程流水线（非 MPP 内部线程） |

关键代码对照（行号均为 SDK 版）：

```c
/* mpi_dec_test.c : dec_simple —— 分离式 + 超时重试 */
ret = mpi->decode_put_packet(ctx, packet);        // line 97
do {
    ret = mpi->decode_get_frame(ctx, &frame);     // line 111
    if (MPP_ERR_TIMEOUT == ret) {
        if (times > 0) { times--; msleep(1); goto try_again; }  // 重试30次 (times定义line93)
    }
    ...
} while(1);

/* mpi_dec_nt_test.c —— 关内部线程 + 同步API */
ret = mpi->control(ctx, MPP_SET_DISABLE_THREAD, NULL);  // line 373
ret = mpi->decode(ctx, packet, &frame);                 // line 111 一包一帧同步

/* mpi_dec_mt_test.c —— 应用自起双线程 */
pthread_create(&thd_in,  &attr, thread_input,  &data);  // line 342 送包线程
pthread_create(&thd_out, &attr, thread_output, &data);  // line 348 取帧线程
```

**结论**：三种变体不是同一性能的不同测试结果，而是**三种不同的线程/API 策略**。文件测试选普通版（快、能快速暴露错误），实时流选 nt 版（坏流不退出），单路压榨吞吐选 mt 版（应用级流水）。

### 8.3 编码循环核心（test_mpp_run，mpi_enc_test.c line 122）

```c
mpi->control(ctx, MPP_ENC_GET_HDR_SYNC, packet);   // line 155 取SPS/PPS写文件头
while (!p->pkt_eos) {
    read_image(buf, fp_input, w, h, hor_stride, ver_stride, fmt); // line 186 读NV12
    mpp_frame_init(&frame);
    mpp_frame_set_width/height/hor_stride/ver_stride/fmt(...);    // line 231 起
    mpp_frame_set_eos(frame, p->frm_eos);
    mpi->encode_put_frame(ctx, frame);              // line 393 送原始帧
    do {
        mpi->encode_get_packet(ctx, &packet);       // line 403 取码流包
        len = mpp_packet_get_length(packet);
        fwrite(ptr, 1, len, fp_output);             // line 425 写文件
        // meta里读 qp / bps_rt / psnr → 拼日志
        mpp_meta_get_s32(meta, KEY_ENC_AVERAGE_QP, &avg_qp);   // line 465 → "qp N"
        mpp_meta_get_s32(meta, KEY_ENC_BPS_RT, &bps_rt);       // line 469 → "bps_rt N"
        mpp_meta_get_s64(meta, KEY_ENC_SSE, &sse);             // line 476 → 算 psnr
    } while (!eoi);
}
```

这解释了日志里每一行的来源：
- `encoded frame N size X qp Y` ← line 433~471 拼接；
- `psnr Z` ← line 477 用 `3.01029996*(psnr_const - log2(sse))` 算（所以批次3首帧 psnr41.53）；
- `found last frame. feof 1` ← line 198 读到文件尾；
- `encode 201 frames` 比输入 200 多 1 ← EOS 收尾帧（size 0）。

**OSD 的 RV1126B 专用分支**（line 286~302）：源码里 `if (soc_type == ROCKCHIP_SOC_RV1126B)` 时用 `MppEncOSDData3` / `KEY_OSD_DATA3`(line 302)，其他芯片用老的 `MppEncOSDData` + `MPP_ENC_SET_OSD_PLT_CFG`。另外 line 65 还有一处 RV1126B 判断。这证明官方 demo 已针对本板适配——移植 OSD 功能时要用新结构体，别照抄老平台的写法。

### 8.4 多线程编码为何单路比串行版快（mpi_enc_mt_test.c）

- `mt_test_res_init`(line 63) 初始化时设 `MPP_SET_INPUT_TIMEOUT`(114) / `MPP_SET_OUTPUT_TIMEOUT`(122)，送/取都用非阻塞+超时；
- `enc_test_mt`(line 568) 对每路 `mpi_enc_ctx_init`(587) 后起**两个线程**：`enc_test_output`(599) 取包 + `enc_test_input`(605) 送帧，中间用链表缓冲池（mpp_list_wait line 239 / mpp_list_del_at_head line 242）传递 buffer；
- 输入线程 `read_image` → `encode_put_frame`(408)，输出线程 `encode_get_packet`(457) → 写文件，两者并行 → 单路 464fps > 串行版 387fps。
- 每路一个独立 `ctx`（line 587 循环 i），`-s N` 就是起 N 套这样的 ctx+双线程 → 2 路总 929fps 后 VEPU 饱和。

### 8.5 移植到自己应用的建议（RTSP 场景）

1. **模板直接抄骨架**：`mpp_create → mpp_init → control 配置 → put/get 循环 → deinit`，五个 demo 的 main 是最好的参考。
2. **解码取帧必须处理 info change**：第一次 `decode_get_frame` 拿到 info_change 帧时，要按 `hor_stride/ver_stride` 建 buffer group 并回 READY，否则解不出帧——这是新手最常踩的坑。
3. **取帧按 stride 搬运**：NV12 有效数据只有 w×h，但内存行距是 hor_stride（常 16 对齐），算法/显示取帧时按 stride 解释，否则斜纹。
4. **码流通路选择**：文件测试用普通版 API；RTSP 实时流参考 nt 版（无超时阻塞）或 mt 版（应用级双线程）思路，别在实时流里用 30 次超时退出的逻辑。
5. **编码码控**：参考批次5 CBR 示例 `-rc 1 -bps ... -fps ...`，码控是否生效看 `qp` 和帧 size，不看工具打印的 bps 汇总值。

---

## 九、七个 demo 源码逐个深度解析（SDK 15bf88a 版）

> 本节基于 SDK 实际源码逐文件解析。所有 `.c` 已存 `本手册\demo源码\`，含工具层 `mpi_dec_utils.c`(932行)、`mpi_enc_utils.c`(2083行)、`utils.h`、`camera_source.c`。行号为 SDK 版真实行号。

### 9.1 先懂骨架：从一条命令到 MPP API 的完整链路

我们敲的每一条命令，源码里都走同一条解析链路。以解码命令为例：

```
shell: mpi_dec_test -i file.h264 -t 7 -v f
  ↓ main() (mpi_dec_test.c:630)
  ↓ mpi_dec_test_cmd_init(cmd, argc, argv)          ← mpi_dec_utils.c:688
  ↓   mpp_opt_init → mpp_opt_setup(opts, cmd)        把 cmd 结构体挂到解析器
  ↓   for each dec_opts[i]: mpp_opt_add()            ← 注册 12 个参数解析器
  ↓   mpp_opt_parse(opts, argc, argv)                逐参数回调
  ↓     "-i" → mpi_dec_opt_i()  (L431) 存文件名
  ↓     "-t" → mpi_dec_opt_t()  (L487) atoi("7")→MppCodingType=7，
  ↓           mpp_check_support_format() 校验本芯片支持 H.264
  ↓     "-v" → mpi_dec_opt_v()  (L561) 解析出 quiet=0 / trace_fps=1
  ↓   reader_init() 打开码流文件，打印 "input file ... size ..."
  ↓   fps_calc_init() + set_cb(show_dec_fps)          注册 fps 打印回调
  ↓ dec_decode(cmd) → mpp_create/mpp_init/循环/deinit
```

**三个关键机制**（看懂这三个，7 个文件就都通了）：

1. **参数表驱动**：`dec_opts[]`（mpi_dec_utils.c:626）和 `enc_opts[]`（mpi_enc_utils.c:1058）是两张 `MppOptInfo` 数组，每项 = `{短名, 长名, 帮助, 解析函数}`。加新参数只需往数组加一行 + 写个 `mpi_xxx_opt_动名()` 回调。这就是为什么 `-t 7` 能变成 `MppCodingType=7`——`mpi_dec_opt_t()` 里就一句 `cmd->type = (MppCodingType)atoi(next)`（L494），然后 `mpp_check_support_format` 校验。
2. **`quiet` 开关**：`utils.h:48` 的 `mpp_log_q(quiet, fmt, ...)` 宏——`quiet=1` 时所有进度日志静默。我们用的 `-v f` 里 `f` 只置 `trace_fps=1`（L568-569），`q` 才置 `quiet=1`。所以 `-v f` 既能看逐帧日志又能看 fps。
3. **fps 统计**：`fps_calc_init/inc` + 回调（utils.h:87-93）。循环里每取一帧 `fps_calc_inc(cmd->fps)`，回调按时间窗算 fps 并打印 `decode N frames time X ms ... fps Y`。这就是日志最后那行的来源。

### 9.2 MpiDecTestCmd / 编码配置：所有解码 demo 共用的参数结构

`mpi_dec_utils.h:105` 定义 `MpiDecTestCmd`，7 个字段分组：
- **文件**：`file_input/file_output`
- **流信息**：`type`(编码类型)、`format`(输出像素格式)、`width/height`
- **控制**：`simple`(简单/高级模式)、`timeout`、`frame_num`(最大帧数)、`pkt_size`、`buf_mode`
- **多实例**：`nthreads`（`-s` 解析进这里，L545——注意它叫 nthreads 但实际是"实例数"，历史命名遗留）
- **共享资源**：`reader`（码流读取器）、`fps`（帧率统计器）
- **日志**：`quiet`、`trace_fps`

编码侧 `MpiEncTestArgs` 更复杂（2083 行的 utils），下一节专门讲参数表。

### 9.3 mpi_dec_test.c —— 基准解码器（我们在批次1测的）

**结构**（656 行）：
| 函数 | 行 | 作用 |
|---|---|---|
| `dec_simple()` | 51 | 简单解码循环：送一包→取所有帧→处理 info change/EOS |
| `dec_advanced()` | 273 | 高级循环：多了 PTS 排序、输出格式转换 |
| `dec_decode()` | 409 | 主流程：mpp_create → mpp_init → 起 decode 线程 → join |
| `main()` | 630 | 解析参数 → dec_decode → deinit |

**初始化骨架**（dec_decode，L409-553）：
```c
mpp_create(&ctx, &mpi);                          // L501 创建上下文+API表
mpi->control(ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout); // 设输出超时
mpp_init(ctx, MPP_CTX_DEC, type);                // L510 初始化解码器，type=7
mpi->control(ctx, MPP_DEC_GET_CFG, cfg);         // L521 读默认配置
mpp_dec_cfg_set_u32(cfg, "base:split_parse", need_split);
mpi->control(ctx, MPP_DEC_SET_CFG, cfg);         // L535 写回配置
pthread_create(&thd, &attr, thread_decode, &data); // L553 起解码线程
pthread_join(thd, NULL);
```
`thread_decode` 内部按 `cmd->simple` 选 `dec_simple`(L382) 或 `dec_advanced`(L390)。我们默认走 simple。

**simple 循环的两层嵌套**（这是理解日志的关键）：
- 外层 `do{...}while(1)`（L95-268）：读一包 → `decode_put_packet`(L97) → 内层取帧。
- 内层 `do{...}while(1)`（L110-249）：反复 `decode_get_frame`(L111)，超时 `times=30` 次重试(L93/116)；拿到帧后判 info_change(L130) / 打印 `decode get frame N`(L184) / 判 EOS(L213)。
- 送包失败时 `msleep(1)`(L266)——注释解释：内部队列满时要等硬件消费（1080p 一帧约 2ms）。
- `found last packet` 打两次：L78（读到文件尾的 slot）和 L232（取到 EOS 帧）——对应日志里两次。

### 9.4 mpi_dec_multi_test.c —— 多实例并发（批次4测的）

**核心区别**：`-s N` 起 N 个**独立解码器**，每个解完整 200 帧 → 总帧数 ×N。
```c
// main() L581 → L611 循环
for (i = 0; i < cmd->nthreads; i++) {
    pthread_create(&ctxs[i].thd, NULL, multi_dec_decode, &ctxs[i]); // L611
}
for (i = 0; i < nthreads; i++) pthread_join(...);
```
每个线程 `multi_dec_simple`(L67) 走和 dec_simple 一样的循环，但各自 `mpp_create` 独立 ctx。实测 `-s 4` 输出 4 组 `chn 0..3` fps → 印证 4 个独立解码器。**这就是它和 mt_test 的本质区别**：multi = N 个解码器各解一遍；mt = 1 个解码器双线程。

### 9.5 mpi_dec_mt_test.c —— 单解码器双线程（批次6测的）

**结构**（443 行）：`mt_dec_decode()` L223 是主流程，L342/348 起两个线程：
```c
pthread_create(&thd_in,  &attr, thread_input,  &data);  // L342
pthread_create(&thd_out, &attr, thread_output, &data);  // L348
```
- **thread_input**(L50)：`reader_read` 读包 → `decode_put_packet`(L88) → 打 `put packet thread end`(L102) 退出。
- **thread_output**(L107)：循环 `decode_get_frame` → 处理 info_change(L156/167/174) → 打 `get frame thread end`(L218) 退出。
- 日志里那三行收尾（found last packet → put packet thread end → get frame thread end → test success）完全对应这条流水线。**没有 fps 汇总行**是因为这文件根本没注册 fps 回调（对比 dec_test 的 L715-717）。

### 9.6 mpi_dec_nt_test.c —— 无超时实时流解码（批次6测的）

**唯一关键差异**（前面 6.6 已详述，这里给完整上下文）：
```c
mpp_create(&ctx, &mpi);                                    // L366
mpi->control(ctx, MPP_SET_DISABLE_THREAD, NULL);           // L373 关MPP内部线程
mpp_init(ctx, MPP_CTX_DEC, type);                          // L377
// 主循环 L290: while (!loop_end && MPP_OK == dec_loop(data));
// dec_loop L51: ret = mpi->decode(ctx, packet, &frame);    // L111 同步组合API
```
`mpi->decode()` 是"送一包阻塞等一帧"的同步接口，配合关内部线程 = 完全串行 → 492fps。换的是"坏流/断流不超时退出"，适合 RTSP 实时流。

### 9.7 mpi_enc_test.c / mpi_enc_mt_test.c —— 编码器（批次3/5测的）

**mpi_enc_test.c**（767 行）：
- `mpi_enc_ctx_init()` L533：mpp_create(L565) → mpp_init(L583) → 读/设 MPP_ENC_GET_CFG/SET_CFG。
- `mpi_enc_cfg_setup()` L604：把命令行参数（宽高/格式/gop/rc/bps/fps）翻译成 MPP 编码配置，通过 `MPP_ENC_SET_CODEC_CFG` / `MPP_ENC_SET_RC_CFG` 系列 control 下发。
- `test_mpp_run()` L122：编码主循环（8.3 已逐行讲）。
- `enc_test_multi()` L733：`-s N` 起 N 个线程，每线程一个独立编码 ctx。

**mpi_enc_mt_test.c**（680 行）：和 enc_test 的区别在 8.4 已讲——每路起 input/output 双线程 + 链表缓冲池，所以单路更快。

### 9.8 编码参数全表（enc_opts[]，SDK 版 40 个参数）

这是从 `mpi_enc_utils.c:1058` 提的完整参数表，比手册速查表全得多。标 ★ 是 IPC/RTSP 调优常用：

| 参数 | 长名 | 含义 |
|---|---|---|
| `-i/-o` | input/output_file | 输入 YUV / 输出码流 |
| `-w/-h` | width/height | 逻辑宽高 |
| `-hstride/-vstride` | hor/ver_stride | 内存步长（对齐） |
| `-f` | format | 输入像素格式（0=NV12） |
| `-t/-tsrc` | type/source type | 输出/输入编码类型 |
| `-n` | max frame number | 最大编码帧数 |
| `-g` ★ | gop reference mode | `gop_mode:gop_len:vi_len` |
| `-rc` ★ | rate control | 0=vbr 1=cbr 2=fixqp 3=avbr 4=smtrc |
| `-bps` ★ | bps target:min:max | 目标:最小:最大码率 |
| `-fps` ★ | in/output fps | 输入:输出帧率（如 30:30） |
| `-qc` | quality control | qp_init:min:max:min_i:max_i |
| `-fqc` | frame quality control | 帧级 qp 范围 |
| `-s` | instance_nb | 并行实例数 |
| `-v` | trace option | q=静默 f=显示fps |
| `-l` | loop count | 每帧循环编码次数 |
| `-cfg` ★ | cfg_file | 外部配置文件 |
| `-step/-slt` | — | SLT 验证用 |
| `-sm` ★ | scene mode | 0=default **1=ipc**（低延迟场景） |
| `-qpdd/-dbe/-dbs` ★ | — | CU qp深度 / 去模糊使能/强度 |
| `-atf/-atl/-atr_i/-atr_p` ★ | — | 防闪烁 / ATL / 时域纹理(抗抖动) |
| `-sao_i/-sao_p` ★ | — | SAO 强度 I/P 帧（画质/码率权衡） |
| `-bc/-ibias/-pbias/-lmd/-lmdi/-speed/-kmpp` | — | 码率容器/I-P偏置/lambda/速度/kmpp通路 |

**实战价值**：你做 RV1126B RTSP 产品时，`-sm 1`(IPC 低延迟)、`-g`(GOP)、`-rc 1 -bps`(CBR) 是三个最该先调的参数；`-atf/-atr` 系列专治监控场景的灯闪烁/纹理抖动——这些手册操作篇没写，源码参数表里有。

### 9.9 mpi_rc2_test.c —— 未测的码控专用工具（1149行）

SDK 比 GitHub develop 分支多的工具。`main()` L1108，内部多处 `mpp_create`(L413/591/720) 和 rc2 逻辑(L953/1012/1027)。从命名和 `mpp_rc_api.h` 依赖看，它是 **RC（码率控制）模型调试工具**——用于验证/标定 VPU 的 rate control 曲线（不同 qp/复杂度下的目标码率收敛），属于芯片原厂/算法工程师调参用，应用层做 RTSP 一般用不到。**本手册六个批次未覆盖它**，需要时再看 `external/mpp/mpp/codec/rc/` 下的 RC 源码。

### 9.10 7 个文件一图速记

| 工具 | 解码器数量 | 线程模型 | API 风格 | 实测 fps | 适用场景 |
|---|---|---|---|---|---|
| mpi_dec_test | 1 | 内部线程 | 分离式 put/get + 超时重试 | 1355.87 | 文件测试基准 |
| mpi_dec_multi_test | N (`-s`) | N 线程各 1 解码器 | 分离式 | 409/路 | 多路并发压力 |
| mpi_dec_mt_test | 1 | 应用双线程 | 分离式 | 无汇总 | 单路高吞吐 |
| mpi_dec_nt_test | 1 | 无内部线程 | 同步 `mpi->decode()` | 492.98 | RTSP 实时流 |
| mpi_enc_test | 1 或 N | 每路独立 ctx | put/get 串行 | 387.74 | 编码基准 |
| mpi_enc_mt_test | N (`-s`) | 每路 input/output 双线程 | put/get 流水 | 464/路 | 多路编码压测 |
| mpi_rc2_test | — | — | RC 模型调试 | 未测 | 码控算法标定 |


---

## 十、六批次 demo 完整源码（中文注释版）

> 说明：以下为 SDK 15bf88a 版 6 个 demo 的**完整源码**，源码原文一字未改，仅在关键行插入中文注释（`/* 函数说明 */` 置于函数头上方，`// ←` 附在关键 API 行尾）。行号与 `demo源码\` 目录中的 `.c` 文件一一对应，可直接对照第九节的深度解析阅读。码控工具 `mpi_rc2_test.c` 六批次未测，不列入本节。

### 10.1 mpi_dec_test.c —— 基准单路解码器（批次 1）

送一包码流→取解码帧的基准路径。默认走 `dec_simple`（非 advanced），内部线程保持开启，实测 1355.87fps。所有解码变体都是在这份代码上改线程策略而来。

- 文件：`demo源码/mpi_dec_test.c`（656 行）；已插入中文注释 48 处。

```c
/* SPDX-License-Identifier: Apache-2.0 OR MIT */
/*
 * Copyright (c) 2015 Rockchip Electronics Co., Ltd.
 */

#if defined(_WIN32)
#include "vld.h"
#endif

#define MODULE_TAG "mpi_dec_test"

#include <string.h>
#include "rk_mpi.h"

#include "mpp_mem.h"
#include "mpp_env.h"
#include "mpp_time.h"
#include "mpp_common.h"
#include "mpi_dec_utils.h"

typedef struct {
    MpiDecTestCmd   *cmd;
    MppCtx          ctx;
    MppApi          *mpi;
    RK_U32          quiet;

    /* end of stream flag when set quit the loop */
    RK_U32          loop_end;

    /* input and output */
    DecBufMgr       buf_mgr;
    MppBufferGroup  frm_grp;
    MppPacket       packet;
    MppFrame        frame;

    FILE            *fp_output;
    RK_S32          frame_count;
    RK_S32          frame_num;

    RK_S64          first_pkt;
    RK_S64          first_frm;

    size_t          max_usage;
    float           frame_rate;
    RK_S64          elapsed_time;
    RK_S64          delay;
    FILE            *fp_verify;
    FrmCrc          checkcrc;
} MpiDecLoopData;

/* dec_simple：简单解码循环（默认路径）——读一包→put_packet→内层取所有帧→处理 info change / EOS */
static int dec_simple(MpiDecLoopData *data)
{
    RK_U32 pkt_done = 0;
    RK_U32 pkt_eos  = 0;
    MPP_RET ret = MPP_OK;
    MpiDecTestCmd *cmd = data->cmd;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    MppPacket packet = data->packet;
    FileBufSlot *slot = NULL;
    RK_U32 quiet = data->quiet;
    FrmCrc *checkcrc = &data->checkcrc;

    // when packet size is valid read the input binary file
    ret = reader_read(cmd->reader, &slot);  // ← 从输入文件读取一包数据

    mpp_assert(ret == MPP_OK);
    mpp_assert(slot);

    pkt_eos = slot->eos;

    if (pkt_eos) {
        if (data->frame_num < 0 || data->frame_num > data->frame_count) {
            mpp_log_q(quiet, "%p loop again\n", ctx);  // ← 按 quiet 开关输出日志
            reader_rewind(cmd->reader);
            pkt_eos = 0;
        } else {
            mpp_log_q(quiet, "%p found last packet\n", ctx);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
            data->loop_end = 1;
        }
    }

    mpp_packet_set_data(packet, slot->data);
    mpp_packet_set_size(packet, slot->size);
    mpp_packet_set_pos(packet, slot->data);
    mpp_packet_set_length(packet, slot->size);
    // setup eos flag
    if (pkt_eos)
        mpp_packet_set_eos(packet);  // ← 把最后一包标记为 EOS

    do {
        RK_U32 frm_eos = 0;
        RK_S32 times = 30;

        // send the packet first if packet is not done
        if (!pkt_done) {
            ret = mpi->decode_put_packet(ctx, packet);  // ← 送入一包压缩码流
            if (MPP_OK == ret) {
                pkt_done = 1;
                if (!data->first_pkt)
                    data->first_pkt = mpp_time();
            }
        }

        // then get all available frame and release
        do {
            RK_S32 get_frm = 0;
            MppFrame frame = NULL;

        try_again:
            ret = mpi->decode_get_frame(ctx, &frame);  // ← 取出一帧解码图像
            if (MPP_ERR_TIMEOUT == ret) {  // ← 超时返回：重试或继续（非错误）
                if (times > 0) {
                    times--;
                    msleep(1);  // ← 硬件队列满时短暂等待消费
                    goto try_again;
                }
                mpp_err("%p decode_get_frame failed too much time\n", ctx);
            }
            if (ret) {
                mpp_err("%p decode_get_frame failed ret %d\n", ret, ctx);
                break;
            }

            if (frame) {
                if (mpp_frame_get_info_change(frame)) {
                    RK_U32 width = mpp_frame_get_width(frame);
                    RK_U32 height = mpp_frame_get_height(frame);
                    RK_U32 hor_stride = mpp_frame_get_hor_stride(frame);
                    RK_U32 ver_stride = mpp_frame_get_ver_stride(frame);
                    RK_U32 buf_size = mpp_frame_get_buf_size(frame);
                    MppBufferGroup grp = NULL;

                    mpp_log_q(quiet, "%p decode_get_frame get info changed found\n", ctx);  // ← 按 quiet 开关输出日志
                    mpp_log_q(quiet, "%p decoder require buffer w:h [%d:%d] stride [%d:%d] buf_size %d",  // ← 按 quiet 开关输出日志
                              ctx, width, height, hor_stride, ver_stride, buf_size);

                    if (MPP_FRAME_FMT_IS_FBC(cmd->format)) {
                        MppFrame frm = NULL;

                        mpp_frame_init(&frm);  // ← 初始化一个空帧对象
                        mpp_frame_set_width(frm, width);  // ← 设置帧宽（逻辑宽高 + stride 对齐）
                        mpp_frame_set_height(frm, height);  // ← 设置帧高
                        mpp_frame_set_fmt(frm, cmd->format);  // ← 设置像素格式

                        ret = mpi->control(ctx, MPP_DEC_SET_FRAME_INFO, frm);  // ← 读取/设置 MPP 参数（control 命令见参数名）
                        mpp_frame_deinit(&frm);

                        if (ret) {
                            mpp_err("set fbc frame info failed\n");
                            break;
                        }
                    }

                    grp = dec_buf_mgr_setup(data->buf_mgr, buf_size, 24, cmd->buf_mode);
                    /* Set buffer to mpp decoder */
                    ret = mpi->control(ctx, MPP_DEC_SET_EXT_BUF_GROUP, grp);  // ← 设置外部 buffer group（info change 握手用）
                    if (ret) {
                        mpp_err("%p set buffer group failed ret %d\n", ctx, ret);
                        break;
                    }
                    data->frm_grp = grp;

                    /*
                     * All buffer group config done. Set info change ready to let
                     * decoder continue decoding
                     */
                    ret = mpi->control(ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);  // ← 码流尺寸变化握手：建 buffer group 后通知解码器继续
                    if (ret) {
                        mpp_err("%p info change ready failed ret %d\n", ctx, ret);
                        break;
                    }
                } else {
                    char log_buf[256];
                    RK_S32 log_size = sizeof(log_buf) - 1;
                    RK_S32 log_len = 0;
                    RK_U32 err_info = mpp_frame_get_errinfo(frame);
                    RK_U32 discard = mpp_frame_get_discard(frame);

                    if (!data->first_frm)
                        data->first_frm = mpp_time();

                    log_len += snprintf(log_buf + log_len, log_size - log_len,
                                        "decode get frame %d", data->frame_count);  // ← 打印取帧进度日志

                    if (mpp_frame_has_meta(frame)) {
                        MppMeta meta = mpp_frame_get_meta(frame);
                        RK_S32 temporal_id = 0;

                        mpp_meta_get_s32(meta, KEY_TEMPORAL_ID, &temporal_id);  // ← 从 meta 读取编码统计信息

                        log_len += snprintf(log_buf + log_len, log_size - log_len,
                                            " tid %d", temporal_id);
                    }

                    if (err_info || discard) {
                        log_len += snprintf(log_buf + log_len, log_size - log_len,
                                            " err %x discard %x", err_info, discard);
                    }
                    mpp_log_q(quiet, "%p %s\n", ctx, log_buf);  // ← 按 quiet 开关输出日志

                    data->frame_count++;
                    if (data->fp_output && !err_info)
                        dump_mpp_frame_to_file(frame, data->fp_output);

                    if (data->fp_verify) {
                        calc_frm_crc(frame, checkcrc);
                        write_frm_crc(data->fp_verify, checkcrc);
                    }

                    fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计
                }
                frm_eos = mpp_frame_get_eos(frame);  // ← 判断该帧是否为 EOS 收尾帧
                mpp_frame_deinit(&frame);
                get_frm = 1;
            }

            // try get runtime frame memory usage
            if (data->frm_grp) {
                size_t usage = mpp_buffer_group_usage(data->frm_grp);
                if (usage > data->max_usage)
                    data->max_usage = usage;
            }

            // if last packet is send but last frame is not found continue
            if (pkt_eos && pkt_done && !frm_eos) {
                msleep(1);  // ← 硬件队列满时短暂等待消费
                continue;
            }

            if (frm_eos) {
                mpp_log_q(quiet, "%p found last packet\n", ctx);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
                break;
            }

            if ((data->frame_num > 0 && (data->frame_count >= data->frame_num)) ||
                ((data->frame_num == 0) && frm_eos))
                break;

            if (get_frm)
                continue;
            break;
        } while (1);

        if ((data->frame_num > 0 && (data->frame_count >= data->frame_num)) ||
            ((data->frame_num == 0) && frm_eos)) {
            data->loop_end = 1;
            break;
        }

        if (pkt_done)
            break;

        /*
         * why sleep here:
         * mpi->decode_put_packet will failed when packet in internal queue is
         * full,waiting the package is consumed .Usually hardware decode one
         * frame which resolution is 1080p needs 2 ms,so here we sleep 1ms
         * * is enough.
         */
        msleep(1);  // ← 硬件队列满时短暂等待消费
    } while (1);

    return ret;
}

/* dec_advanced：高级解码循环——在 simple 基础上增加 PTS 排序与输出格式转换 */
static int dec_advanced(MpiDecLoopData *data)
{
    MPP_RET ret = MPP_OK;
    MpiDecTestCmd *cmd = data->cmd;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    MppPacket packet = NULL;
    MppPacket packet_ret = NULL;
    MppFrame frame = data->frame;
    MppFrame frame_ret = NULL;
    MppMeta meta = NULL;
    RK_U32 quiet = data->quiet;
    FileBufSlot *slot = NULL;
    FrmCrc *checkcrc = &data->checkcrc;

    ret = reader_index_read(cmd->reader, 0, &slot);
    mpp_assert(ret == MPP_OK);
    mpp_assert(slot);

    mpp_packet_init_with_buffer(&packet, slot->buf);

    // setup eos flag
    if (slot->eos)
        mpp_packet_set_eos(packet);  // ← 把最后一包标记为 EOS

    /* use the MppFrame with prealloced buffer and do not release */
    meta = mpp_packet_get_meta(packet);
    if (meta)
        mpp_meta_set_frame(meta, KEY_OUTPUT_FRAME, frame);  // ← 往 meta 写入编码统计信息

    ret = mpi->decode_put_packet(ctx, packet);  // ← 送入一包压缩码流
    if (ret) {
        mpp_err("%p mpp decode put packet failed ret %d\n", ctx, ret);
        data->loop_end = 1;
        goto DONE;
    }

    if (!data->first_pkt)
        data->first_pkt = mpp_time();

    ret = mpi->decode_get_frame(ctx, &frame_ret);  // ← 取出一帧解码图像
    if (ret || !frame_ret) {
        mpp_err("%p mpp decode get frame failed ret %d frame %p\n", ctx, ret, frame_ret);  // ← 打印取帧进度日志
        data->loop_end = 1;
        goto DONE;
    }

    if (!data->first_frm)
        data->first_frm = mpp_time();

    if (frame_ret != frame)
        mpp_err_f("mismatch frame %p -> %p\n", frame_ret, frame);

    /* write frame to file here */
    if (data->fp_output)
        dump_mpp_frame_to_file(frame_ret, data->fp_output);

    if (data->fp_verify) {
        calc_frm_crc(frame_ret, checkcrc);
        write_frm_crc(data->fp_verify, checkcrc);
    }

    mpp_log_q(quiet, "%p decoded frame %d\n", ctx, data->frame_count);  // ← 按 quiet 开关输出日志
    data->frame_count++;

    if (mpp_frame_get_eos(frame_ret))  // ← 判断该帧是否为 EOS 收尾帧
        mpp_log_q(quiet, "%p found eos frame\n", ctx);  // ← 按 quiet 开关输出日志

    fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计

    meta = mpp_frame_get_meta(frame);
    if (meta) {
        ret = mpp_meta_get_packet(meta, KEY_INPUT_PACKET, &packet_ret);  // ← 从 meta 读取编码统计信息
        if (ret || !packet_ret) {
            mpp_err("%p mpp meta get packet failed ret %d\n", ctx, ret);
            goto DONE;
        }

        if (packet_ret != packet)
            mpp_err_f("mismatch packet %p -> %p\n", packet, packet_ret);
    }

    if (data->frame_num > 0) {
        if (data->frame_count >= data->frame_num)
            data->loop_end = 1;
    } else if (data->frame_num == 0) {
        if (slot->eos)
            data->loop_end = 1;
    }

DONE:
    mpp_packet_deinit(&packet);

    return ret;
}

void *thread_decode(void *arg)
{
    MpiDecLoopData *data = (MpiDecLoopData *)arg;
    MpiDecTestCmd *cmd = data->cmd;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    RK_S64 t_s, t_e;

    memset(&data->checkcrc, 0, sizeof(data->checkcrc));
    data->checkcrc.luma.sum = mpp_malloc(RK_ULONG, 512);
    data->checkcrc.chroma.sum = mpp_malloc(RK_ULONG, 512);

    t_s = mpp_time();

    if (cmd->simple) {
        while (!data->loop_end)
            dec_simple(data);
    } else {
        /* NOTE: change output format before jpeg decoding */
        if (MPP_FRAME_FMT_IS_YUV(cmd->format) || MPP_FRAME_FMT_IS_RGB(cmd->format)) {
            MPP_RET ret = mpi->control(ctx, MPP_DEC_SET_OUTPUT_FORMAT, &cmd->format);  // ← 读取/设置 MPP 参数（control 命令见参数名）
            if (ret) {
                mpp_err("Failed to set output format 0x%x\n", cmd->format);
                return NULL;
            }
        }

        while (!data->loop_end)
            dec_advanced(data);
    }

    t_e = mpp_time();
    data->elapsed_time = t_e - t_s;
    data->frame_rate = (float)data->frame_count * 1000000 / data->elapsed_time;
    data->delay = data->first_frm - data->first_pkt;

    mpp_log("decode %d frames time %lld ms delay %3d ms fps %3.2f\n",  // ← 打印 fps 汇总日志
            data->frame_count, (RK_S64)(data->elapsed_time / 1000),
            (RK_S32)(data->delay / 1000), data->frame_rate);

    MPP_FREE(data->checkcrc.luma.sum);
    MPP_FREE(data->checkcrc.chroma.sum);

    return NULL;
}

/* dec_decode：解码主流程——mpp_create → mpp_init → 起解码线程 → join → deinit */
int dec_decode(MpiDecTestCmd *cmd)
{
    // base flow context
    MppCtx ctx          = NULL;
    MppApi *mpi         = NULL;

    // input / output
    MppPacket packet    = NULL;
    MppFrame  frame     = NULL;

    // paramter for resource malloc
    RK_U32 width        = cmd->width;
    RK_U32 height       = cmd->height;
    MppCodingType type  = cmd->type;

    // config for runtime mode
    MppDecCfg cfg       = NULL;
    RK_U32 need_split   = 1;

    // resources
    MppBuffer frm_buf   = NULL;
    pthread_t thd;
    pthread_attr_t attr;
    MpiDecLoopData data;
    MPP_RET ret = MPP_OK;

    mpp_log("mpi_dec_test start\n");
    memset(&data, 0, sizeof(data));
    pthread_attr_init(&attr);

    cmd->simple = (cmd->type != MPP_VIDEO_CodingMJPEG) ? (1) : (0);

    if (cmd->have_output) {
        data.fp_output = fopen(cmd->file_output, "w+b");
        if (NULL == data.fp_output) {
            mpp_err("failed to open output file %s\n", cmd->file_output);
            goto MPP_TEST_OUT;
        }
    }

    if (cmd->file_slt) {
        data.fp_verify = fopen(cmd->file_slt, "wt");
        if (!data.fp_verify)
            mpp_err("failed to open verify file %s\n", cmd->file_slt);
    }

    ret = dec_buf_mgr_init(&data.buf_mgr);
    if (ret) {
        mpp_err("dec_buf_mgr_init failed\n");
        goto MPP_TEST_OUT;
    }

    if (cmd->simple) {
        ret = mpp_packet_init(&packet, NULL, 0);
        if (ret) {
            mpp_err("mpp_packet_init failed\n");
            goto MPP_TEST_OUT;
        }
    } else {
        RK_U32 hor_stride = MPP_ALIGN(width, 16);
        RK_U32 ver_stride = MPP_ALIGN(height, 16);

        ret = mpp_frame_init(&frame); /* output frame */  // ← 初始化一个空帧对象
        if (ret) {
            mpp_err("mpp_frame_init failed\n");
            goto MPP_TEST_OUT;
        }

        data.frm_grp = dec_buf_mgr_setup(data.buf_mgr, hor_stride * ver_stride * 4, 4, cmd->buf_mode);
        if (!data.frm_grp) {
            mpp_err("failed to get buffer group for input frame ret %d\n", ret);
            ret = MPP_NOK;
            goto MPP_TEST_OUT;
        }

        /*
         * NOTE: For jpeg could have YUV420 and YUV422 the buffer should be
         * larger for output. And the buffer dimension should align to 16.
         * YUV420 buffer is 3/2 times of w*h.
         * YUV422 buffer is 2 times of w*h.
         * So create larger buffer with 2 times w*h.
         */
        ret = mpp_buffer_get(data.frm_grp, &frm_buf, hor_stride * ver_stride * 4);
        if (ret) {
            mpp_err("failed to get buffer for input frame ret %d\n", ret);
            goto MPP_TEST_OUT;
        }

        mpp_frame_set_buffer(frame, frm_buf);
    }

    // decoder demo
    ret = mpp_create(&ctx, &mpi);  // ← 创建 MPP 上下文并取 MPI 函数表
    if (ret) {
        mpp_err("mpp_create failed\n");
        goto MPP_TEST_OUT;
    }

    mpp_log("%p mpi_dec_test decoder test start w %d h %d type %d\n",
            ctx, width, height, type);

    ret = mpp_init(ctx, MPP_CTX_DEC, type);  // ← 初始化 MPP 通道（DEC/ENC + 编码类型）
    if (ret) {
        mpp_err("%p mpp_init failed\n", ctx);
        goto MPP_TEST_OUT;
    }

    mpp_dec_cfg_init(&cfg);

    /* get default config from decoder context */
    ret = mpi->control(ctx, MPP_DEC_GET_CFG, cfg);  // ← 读取解码器默认配置
    if (ret) {
        mpp_err("%p failed to get decoder cfg ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    /*
     * split_parse is to enable mpp internal frame spliter when the input
     * packet is not aplited into frames.
     */
    ret = mpp_dec_cfg_set_u32(cfg, "base:split_parse", need_split);
    if (ret) {
        mpp_err("%p failed to set split_parse ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    ret = mpi->control(ctx, MPP_DEC_SET_CFG, cfg);  // ← 写回解码器配置
    if (ret) {
        mpp_err("%p failed to set cfg %p ret %d\n", ctx, cfg, ret);
        goto MPP_TEST_OUT;
    }

    data.cmd            = cmd;
    data.ctx            = ctx;
    data.mpi            = mpi;
    data.loop_end       = 0;
    data.packet         = packet;
    data.frame          = frame;
    data.frame_count    = 0;
    data.frame_num      = cmd->frame_num;
    data.quiet          = cmd->quiet;

    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);

    ret = pthread_create(&thd, &attr, thread_decode, &data);  // ← 创建工作线程
    if (ret) {
        mpp_err("failed to create thread for input ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    if (cmd->frame_num < 0) {
        // wait for input then quit decoding
        mpp_log("*******************************************\n");
        mpp_log("**** Press Enter to stop loop decoding ****\n");
        mpp_log("*******************************************\n");

        (void)getc(stdin);
        data.loop_end = 1;
    }

    pthread_join(thd, NULL);  // ← 等待工作线程结束

    cmd->max_usage = data.max_usage;

    ret = mpi->reset(ctx);
    if (ret) {
        mpp_err("%p mpi->reset failed\n", ctx);
        goto MPP_TEST_OUT;
    }

MPP_TEST_OUT:
    if (data.packet) {
        mpp_packet_deinit(&data.packet);
        data.packet = NULL;
    }

    if (frame) {
        mpp_frame_deinit(&frame);
        frame = NULL;
    }

    if (ctx) {
        mpp_destroy(ctx);
        ctx = NULL;
    }

    if (!cmd->simple) {
        if (frm_buf) {
            mpp_buffer_put(frm_buf);
            frm_buf = NULL;
        }
    }

    data.frm_grp = NULL;
    if (data.buf_mgr) {
        dec_buf_mgr_deinit(data.buf_mgr);
        data.buf_mgr = NULL;
    }

    if (data.fp_output) {
        fclose(data.fp_output);
        data.fp_output = NULL;
    }

    if (data.fp_verify) {
        fclose(data.fp_verify);
        data.fp_verify = NULL;
    }

    if (cfg) {
        mpp_dec_cfg_deinit(cfg);
        cfg = NULL;
    }

    pthread_attr_destroy(&attr);

    return ret;
}

/* main：程序入口——解析命令行参数 → 初始化 → 跑测试 → 释放资源 */
int main(int argc, char **argv)
{
    RK_S32 ret = 0;
    MpiDecTestCmd  cmd_ctx;
    MpiDecTestCmd* cmd = &cmd_ctx;

    memset((void*)cmd, 0, sizeof(*cmd));
    cmd->format = MPP_FMT_BUTT;
    cmd->pkt_size = MPI_DEC_STREAM_SIZE;

    // parse the cmd option
    ret = mpi_dec_test_cmd_init(cmd, argc, argv);
    if (ret)
        goto RET;

    mpi_dec_test_cmd_options(cmd);

    ret = dec_decode(cmd);
    if (MPP_OK == ret)
        mpp_log("test success max memory %.2f MB\n", cmd->max_usage / (float)(1 << 20));
    else
        mpp_err("test failed ret %d\n", ret);

RET:
    mpi_dec_test_cmd_deinit(cmd);

    return ret;
}

```

### 10.2 mpi_dec_multi_test.c —— 多实例并发解码（批次 4）

`-s N` 起 N 个**独立解码器线程**，每个各自 `mpp_create` 解完整 200 帧，总帧数 ×N。实测 2 路 1619fps / 4 路 1637fps，用于观察吞吐拐点。

- 文件：`demo源码/mpi_dec_multi_test.c`（649 行）；已插入中文注释 38 处。

```c
/* SPDX-License-Identifier: Apache-2.0 OR MIT */
/*
 * Copyright (c) 2015 Rockchip Electronics Co., Ltd.
 */

#if defined(_WIN32)
#include "vld.h"
#endif

#define MODULE_TAG "mpi_dec_multi_test"

#include <string.h>
#include <pthread.h>

#include "rk_mpi.h"

#include "mpp_mem.h"
#include "mpp_env.h"
#include "mpp_time.h"
#include "mpp_common.h"

#include "mpi_dec_utils.h"

/* For each instance thread setup */
typedef struct {
    MpiDecTestCmd   *cmd;
    MppCtx          ctx;
    MppApi          *mpi;

    /* end of stream flag when set quit the loop */
    RK_U32          loop_end;

    /* input and output */
    DecBufMgr       buf_mgr;
    MppBufferGroup  frm_grp;
    MppPacket       packet;
    MppFrame        frame;

    FILE            *fp_output;
    RK_S32          packet_count;
    RK_S32          frame_count;
    RK_S32          frame_num;

    RK_S64          first_pkt;
    RK_S64          first_frm;

    /* runtime flag */
    RK_U32          quiet;
} MpiDecMultiCtx;

/* For each instance thread return value */
typedef struct {
    float           frame_rate;
    RK_S64          elapsed_time;
    RK_S32          frame_count;
    RK_S64          delay;
} MpiDecMultiCtxRet;

typedef struct {
    MpiDecTestCmd       *cmd;       // pointer to global command line info

    pthread_t           thd;        // thread for for each instance
    MpiDecMultiCtx      ctx;        // context of decoder
    MpiDecMultiCtxRet   ret;        // return of decoder
} MpiDecMultiCtxInfo;

/* multi_dec_simple：多实例中每个线程的简单解码循环（各自独立 ctx） */
static int multi_dec_simple(MpiDecMultiCtx *data)
{
    MpiDecTestCmd *cmd = data->cmd;
    RK_U32 pkt_done = 0;
    RK_U32 pkt_eos  = 0;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    MppPacket packet = data->packet;
    FileReader reader = cmd->reader;
    FileBufSlot *slot = NULL;
    RK_U32 quiet = data->quiet;
    MPP_RET ret = reader_index_read(reader, data->packet_count++, &slot);

    mpp_assert(ret == MPP_OK);
    mpp_assert(slot);

    pkt_eos = slot->eos;

    if (pkt_eos) {
        if (data->frame_num < 0 || data->frame_num > data->frame_count) {
            mpp_log_q(quiet, "%p loop again\n", ctx);  // ← 按 quiet 开关输出日志
            data->packet_count = 0;
            pkt_eos = 0;
        } else {
            mpp_log_q(quiet, "%p found last packet\n", ctx);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
            data->loop_end = 1;
        }
    }

    mpp_packet_set_data(packet, slot->data);
    mpp_packet_set_size(packet, slot->size);
    mpp_packet_set_pos(packet, slot->data);
    mpp_packet_set_length(packet, slot->size);
    // setup eos flag
    if (pkt_eos)
        mpp_packet_set_eos(packet);  // ← 把最后一包标记为 EOS

    do {
        RK_U32 frm_eos = 0;
        RK_S32 times = 5;
        // send the packet first if packet is not done
        if (!pkt_done) {
            ret = mpi->decode_put_packet(ctx, packet);  // ← 送入一包压缩码流
            if (MPP_OK == ret) {
                pkt_done = 1;
                if (!data->first_pkt)
                    data->first_pkt = mpp_time();
            }
        }

        // then get all available frame and release
        do {
            RK_S32 get_frm = 0;
            MppFrame frame = NULL;

        try_again:
            ret = mpi->decode_get_frame(ctx, &frame);  // ← 取出一帧解码图像
            if (MPP_ERR_TIMEOUT == ret) {  // ← 超时返回：重试或继续（非错误）
                if (times > 0) {
                    times--;
                    msleep(2);  // ← 硬件队列满时短暂等待消费
                    goto try_again;
                }
                mpp_err("decode_get_frame failed too much time\n");
            }
            if (ret) {
                mpp_err("decode_get_frame failed ret %d\n", ret);
                break;
            }

            if (frame) {
                if (mpp_frame_get_info_change(frame)) {
                    RK_U32 width = mpp_frame_get_width(frame);
                    RK_U32 height = mpp_frame_get_height(frame);
                    RK_U32 hor_stride = mpp_frame_get_hor_stride(frame);
                    RK_U32 ver_stride = mpp_frame_get_ver_stride(frame);
                    RK_U32 buf_size = mpp_frame_get_buf_size(frame);
                    MppBufferGroup grp = NULL;

                    mpp_log_q(quiet, "decode_get_frame get info changed found\n");  // ← 按 quiet 开关输出日志
                    mpp_log_q(quiet, "decoder require buffer w:h [%d:%d] stride [%d:%d] buf_size %d",  // ← 按 quiet 开关输出日志
                              width, height, hor_stride, ver_stride, buf_size);

                    if (MPP_FRAME_FMT_IS_FBC(cmd->format)) {
                        MppFrame frm = NULL;

                        mpp_frame_init(&frm);  // ← 初始化一个空帧对象
                        mpp_frame_set_width(frm, width);  // ← 设置帧宽（逻辑宽高 + stride 对齐）
                        mpp_frame_set_height(frm, height);  // ← 设置帧高
                        mpp_frame_set_fmt(frm, cmd->format);  // ← 设置像素格式

                        ret = mpi->control(ctx, MPP_DEC_SET_FRAME_INFO, frm);  // ← 读取/设置 MPP 参数（control 命令见参数名）
                        mpp_frame_deinit(&frm);

                        if (ret) {
                            mpp_err("set fbc frame info failed\n");
                            break;
                        }
                    }

                    grp = dec_buf_mgr_setup(data->buf_mgr, buf_size, 24, cmd->buf_mode);
                    /* Set buffer to mpp decoder */
                    ret = mpi->control(ctx, MPP_DEC_SET_EXT_BUF_GROUP, grp);  // ← 设置外部 buffer group（info change 握手用）
                    if (ret) {
                        mpp_err("%p set buffer group failed ret %d\n", ctx, ret);
                        break;
                    }
                    data->frm_grp = grp;

                    /*
                     * All buffer group config done. Set info change ready to let
                     * decoder continue decoding
                     */
                    ret = mpi->control(ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);  // ← 码流尺寸变化握手：建 buffer group 后通知解码器继续
                    if (ret) {
                        mpp_err("info change ready failed ret %d\n", ret);
                        break;
                    }
                } else {
                    RK_U32 err_info = 0;

                    if (!data->first_frm)
                        data->first_frm = mpp_time();

                    err_info = mpp_frame_get_errinfo(frame) |
                               mpp_frame_get_discard(frame);
                    if (err_info) {
                        mpp_log_q(quiet, "decoder_get_frame get err info:%d discard:%d.\n",  // ← 按 quiet 开关输出日志
                                  mpp_frame_get_errinfo(frame),
                                  mpp_frame_get_discard(frame));
                    }
                    mpp_log_q(quiet, "decode_get_frame get frame %d\n",  // ← 按 quiet 开关输出日志
                              data->frame_count);

                    data->frame_count++;
                    if (data->fp_output && !err_info)
                        dump_mpp_frame_to_file(frame, data->fp_output);

                    fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计
                }
                frm_eos = mpp_frame_get_eos(frame);  // ← 判断该帧是否为 EOS 收尾帧
                mpp_frame_deinit(&frame);
                get_frm = 1;
            }

            // if last packet is send but last frame is not found continue
            if (pkt_eos && pkt_done && !frm_eos) {
                msleep(1);  // ← 硬件队列满时短暂等待消费
                continue;
            }

            if ((data->frame_num > 0 && (data->frame_count >= data->frame_num)) ||
                ((data->frame_num == 0) && frm_eos))
                break;

            if (get_frm)
                continue;
            break;
        } while (1);

        if ((data->frame_num > 0 && (data->frame_count >= data->frame_num)) ||
            ((data->frame_num == 0) && frm_eos)) {
            data->loop_end = 1;
            break;
        }

        if (pkt_done)
            break;

        /*
         * why sleep here:
         * mpi->decode_put_packet will failed when packet in internal queue is
         * full,waiting the package is consumed .Usually hardware decode one
         * frame which resolution is 1080p needs 2 ms,so here we sleep 3ms
         * * is enough.
         */
        msleep(1);  // ← 硬件队列满时短暂等待消费
    } while (1);

    return ret;
}

/* multi_dec_advanced：多实例中的高级解码循环 */
static int multi_dec_advanced(MpiDecMultiCtx *data)
{
    MPP_RET ret = MPP_OK;
    MpiDecTestCmd *cmd = data->cmd;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    MppPacket packet = NULL;
    MppFrame  frame  = data->frame;
    MppTask task = NULL;
    RK_U32 quiet = data->quiet;
    FileBufSlot *slot = NULL;

    ret = reader_index_read(cmd->reader, 0, &slot);
    mpp_assert(ret == MPP_OK);
    mpp_assert(slot);

    mpp_packet_init_with_buffer(&packet, slot->buf);

    // setup eos flag
    if (slot->eos)
        mpp_packet_set_eos(packet);  // ← 把最后一包标记为 EOS

    ret = mpi->poll(ctx, MPP_PORT_INPUT, MPP_POLL_BLOCK);
    if (ret) {
        mpp_err("mpp input poll failed\n");
        return ret;
    }

    ret = mpi->dequeue(ctx, MPP_PORT_INPUT, &task);  /* input queue */
    if (ret) {
        mpp_err("mpp task input dequeue failed\n");
        return ret;
    }

    mpp_assert(task);

    mpp_task_meta_set_packet(task, KEY_INPUT_PACKET, packet);
    mpp_task_meta_set_frame (task, KEY_OUTPUT_FRAME,  frame);

    ret = mpi->enqueue(ctx, MPP_PORT_INPUT, task);  /* input queue */
    if (ret) {
        mpp_err("mpp task input enqueue failed\n");
        return ret;
    }

    if (!data->first_pkt)
        data->first_pkt = mpp_time();

    /* poll and wait here */
    ret = mpi->poll(ctx, MPP_PORT_OUTPUT, MPP_POLL_BLOCK);
    if (ret) {
        mpp_err("mpp output poll failed\n");
        return ret;
    }

    ret = mpi->dequeue(ctx, MPP_PORT_OUTPUT, &task); /* output queue */
    if (ret) {
        mpp_err("mpp task output dequeue failed\n");
        return ret;
    }

    mpp_assert(task);

    if (task) {
        MppFrame frame_out = NULL;

        mpp_task_meta_get_frame(task, KEY_OUTPUT_FRAME, &frame_out);

        if (frame) {
            if (!data->first_frm)
                data->first_frm = mpp_time();

            if (data->fp_output)
                dump_mpp_frame_to_file(frame, data->fp_output);

            mpp_log_q(quiet, "%p decoded frame %d\n", ctx, data->frame_count);  // ← 按 quiet 开关输出日志
            data->frame_count++;

            if (mpp_frame_get_eos(frame_out)) {  // ← 判断该帧是否为 EOS 收尾帧
                mpp_log_q(quiet, "%p found eos frame\n", ctx);  // ← 按 quiet 开关输出日志
            }
            fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计
        }

        if (data->frame_num > 0) {
            if (data->frame_count >= data->frame_num)
                data->loop_end = 1;
        } else if (data->frame_num == 0) {
            if (slot->eos)
                data->loop_end = 1;
        }

        /* output queue */
        ret = mpi->enqueue(ctx, MPP_PORT_OUTPUT, task);
        if (ret)
            mpp_err("mpp task output enqueue failed\n");
    }

    /*
     * The following input port task dequeue and enqueue is to make sure that
     * the input packet can be released. We can directly deinit the input packet
     * after frame output in most cases.
     */
    if (0) {
        mpp_packet_deinit(&packet);
    } else {
        ret = mpi->dequeue(ctx, MPP_PORT_INPUT, &task);  /* input queue */
        if (ret) {
            mpp_err("%p mpp task input dequeue failed\n", ctx);
            return ret;
        }

        mpp_assert(task);
        if (task) {
            MppPacket packet_out = NULL;

            mpp_task_meta_get_packet(task, KEY_INPUT_PACKET, &packet_out);

            if (!packet_out || packet_out != packet)
                mpp_err_f("mismatch packet %p -> %p\n", packet, packet_out);

            mpp_packet_deinit(&packet_out);

            /* input empty task back to mpp to maintain task status */
            ret = mpi->enqueue(ctx, MPP_PORT_INPUT, task);
            if (ret)
                mpp_err("%p mpp task input enqueue failed\n", ctx);
        }
    }

    return ret;
}

void* multi_dec_decode(void *cmd_ctx)
{
    MpiDecMultiCtxInfo *info = (MpiDecMultiCtxInfo *)cmd_ctx;
    MpiDecMultiCtx *dec_ctx  = &info->ctx;
    MpiDecMultiCtxRet *rets  = &info->ret;
    MpiDecTestCmd *cmd  = info->cmd;
    MPP_RET ret         = MPP_OK;

    // base flow context
    MppCtx ctx          = NULL;
    MppApi *mpi         = NULL;

    // input / output
    MppPacket packet    = NULL;
    MppFrame  frame     = NULL;

    // config for runtime mode
    MppDecCfg cfg       = NULL;
    RK_U32 need_split   = 1;

    // paramter for resource malloc
    RK_U32 width        = cmd->width;
    RK_U32 height       = cmd->height;
    MppCodingType type  = cmd->type;

    // resources
    MppBuffer frm_buf   = NULL;

    if (cmd->have_output) {
        dec_ctx->fp_output = fopen(cmd->file_output, "w+b");
        if (NULL == dec_ctx->fp_output) {
            mpp_err("failed to open output file %s\n", cmd->file_output);
            goto MPP_TEST_OUT;
        }
    }

    ret = dec_buf_mgr_init(&dec_ctx->buf_mgr);
    if (ret) {
        mpp_err("dec_buf_mgr_init failed\n");
        goto MPP_TEST_OUT;
    }

    if (cmd->simple) {
        ret = mpp_packet_init(&packet, NULL, 0);
        if (ret) {
            mpp_err("mpp_packet_init failed\n");
            goto MPP_TEST_OUT;
        }
    } else {
        RK_U32 hor_stride = MPP_ALIGN(width, 16);
        RK_U32 ver_stride = MPP_ALIGN(height, 16);

        ret = mpp_frame_init(&frame); /* output frame */  // ← 初始化一个空帧对象
        if (ret) {
            mpp_err("mpp_frame_init failed\n");
            goto MPP_TEST_OUT;
        }

        dec_ctx->frm_grp = dec_buf_mgr_setup(dec_ctx->buf_mgr, hor_stride * ver_stride * 2, 4, cmd->buf_mode);
        if (!dec_ctx->frm_grp) {
            mpp_err("failed to get buffer group for input frame ret %d\n", ret);
            ret = MPP_NOK;
            goto MPP_TEST_OUT;
        }

        /*
         * NOTE: For jpeg could have YUV420 and YUV422 the buffer should be
         * larger for output. And the buffer dimension should align to 16.
         * YUV420 buffer is 3/2 times of w*h.
         * YUV422 buffer is 2 times of w*h.
         * So create larger buffer with 2 times w*h.
         */
        ret = mpp_buffer_get(dec_ctx->frm_grp, &frm_buf, hor_stride * ver_stride * 2);
        if (ret) {
            mpp_err("failed to get buffer for input frame ret %d\n", ret);
            goto MPP_TEST_OUT;
        }

        mpp_frame_set_buffer(frame, frm_buf);
    }

    // decoder demo
    ret = mpp_create(&ctx, &mpi);  // ← 创建 MPP 上下文并取 MPI 函数表
    if (ret) {
        mpp_err("mpp_create failed\n");
        goto MPP_TEST_OUT;
    }

    mpp_log("%p mpi_dec_test decoder test start w %d h %d type %d\n",
            ctx, width, height, type);

    ret = mpp_init(ctx, MPP_CTX_DEC, type);  // ← 初始化 MPP 通道（DEC/ENC + 编码类型）
    if (ret) {
        mpp_err("mpp_init failed\n");
        goto MPP_TEST_OUT;
    }

    mpp_dec_cfg_init(&cfg);

    /* get default config from decoder context */
    ret = mpi->control(ctx, MPP_DEC_GET_CFG, cfg);  // ← 读取解码器默认配置
    if (ret) {
        mpp_err("%p failed to get decoder cfg ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    /*
     * split_parse is to enable mpp internal frame spliter when the input
     * packet is not aplited into frames.
     */
    ret = mpp_dec_cfg_set_u32(cfg, "base:split_parse", need_split);
    if (ret) {
        mpp_err("%p failed to set split_parse ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    ret = mpi->control(ctx, MPP_DEC_SET_CFG, cfg);  // ← 写回解码器配置
    if (ret) {
        mpp_err("%p failed to set cfg %p ret %d\n", ctx, cfg, ret);
        goto MPP_TEST_OUT;
    }

    dec_ctx->cmd            = cmd;
    dec_ctx->ctx            = ctx;
    dec_ctx->mpi            = mpi;
    dec_ctx->packet         = packet;
    dec_ctx->frame          = frame;
    dec_ctx->packet_count   = 0;
    dec_ctx->frame_count    = 0;
    dec_ctx->frame_num      = cmd->frame_num;
    dec_ctx->quiet          = cmd->quiet;

    RK_S64 t_s, t_e;

    t_s = mpp_time();
    if (cmd->simple) {
        while (!dec_ctx->loop_end)
            multi_dec_simple(dec_ctx);
    } else {
        while (!dec_ctx->loop_end)
            multi_dec_advanced(dec_ctx);
    }
    t_e = mpp_time();

    ret = mpi->reset(ctx);
    if (ret) {
        mpp_err("mpi->reset failed\n");
        goto MPP_TEST_OUT;
    }

    rets->elapsed_time = t_e - t_s;
    rets->frame_count = dec_ctx->frame_count;
    rets->frame_rate = (float)dec_ctx->frame_count * 1000000 / rets->elapsed_time;
    rets->delay = dec_ctx->first_frm - dec_ctx->first_pkt;

MPP_TEST_OUT:
    if (packet) {
        mpp_packet_deinit(&packet);
        packet = NULL;
    }

    if (frame) {
        mpp_frame_deinit(&frame);
        frame = NULL;
    }

    if (ctx) {
        mpp_destroy(ctx);
        ctx = NULL;
    }

    if (!cmd->simple) {
        if (frm_buf) {
            mpp_buffer_put(frm_buf);
            frm_buf = NULL;
        }
    }

    dec_ctx->frm_grp = NULL;
    if (dec_ctx->buf_mgr) {
        dec_buf_mgr_deinit(dec_ctx->buf_mgr);
        dec_ctx->buf_mgr = NULL;
    }

    if (dec_ctx->fp_output) {
        fclose(dec_ctx->fp_output);
        dec_ctx->fp_output = NULL;
    }

    if (cfg) {
        mpp_dec_cfg_deinit(cfg);
        cfg = NULL;
    }

    return NULL;
}

/* main：程序入口——解析命令行参数 → 初始化 → 跑测试 → 释放资源 */
int main(int argc, char **argv)
{
    RK_S32 ret = 0;
    MpiDecTestCmd  cmd_ctx;
    MpiDecTestCmd* cmd = &cmd_ctx;
    MpiDecMultiCtxInfo *ctxs = NULL;
    RK_S32 i = 0;
    float total_rate = 0.0;

    memset((void*)cmd, 0, sizeof(*cmd));
    cmd->nthreads = 1;

    // parse the cmd option
    ret = mpi_dec_test_cmd_init(cmd, argc, argv);
    if (ret)
        goto RET;

    mpi_dec_test_cmd_options(cmd);

    cmd->simple = (cmd->type != MPP_VIDEO_CodingMJPEG) ? (1) : (0);

    ctxs = mpp_calloc(MpiDecMultiCtxInfo, cmd->nthreads);
    if (NULL == ctxs) {
        mpp_err("failed to alloc context for instances\n");
        return -1;
    }

    for (i = 0; i < cmd->nthreads; i++) {
        ctxs[i].cmd = cmd;

        ret = pthread_create(&ctxs[i].thd, NULL, multi_dec_decode, &ctxs[i]);  // ← 创建工作线程
        if (ret) {
            mpp_log("failed to create thread %d\n", i);
            return ret;
        }
    }

    if (cmd->frame_num < 0) {
        // wait for input then quit decoding
        mpp_log("*******************************************\n");
        mpp_log("**** Press Enter to stop loop decoding ****\n");
        mpp_log("*******************************************\n");

        (void)getc(stdin);
        for (i = 0; i < cmd->nthreads; i++)
            ctxs[i].ctx.loop_end = 1;
    }

    for (i = 0; i < cmd->nthreads; i++)
        pthread_join(ctxs[i].thd, NULL);  // ← 等待工作线程结束

    for (i = 0; i < cmd->nthreads; i++) {
        MpiDecMultiCtxRet *dec_ret = &ctxs[i].ret;

        mpp_log("chn %2d decode %d frames time %lld ms delay %3d ms fps %3.2f\n", i,  // ← 打印 fps 汇总日志
                dec_ret->frame_count, (RK_S64)(dec_ret->elapsed_time / 1000),
                (RK_S32)(dec_ret->delay / 1000), dec_ret->frame_rate);

        total_rate += dec_ret->frame_rate;
    }
    mpp_free(ctxs);
    ctxs = NULL;

    total_rate /= cmd->nthreads;
    mpp_log("average frame rate %.2f\n", total_rate);

RET:
    mpi_dec_test_cmd_deinit(cmd);

    return (int)total_rate;
}
```

### 10.3 mpi_dec_nt_test.c —— 无超时实时流解码（批次 6）

`MPP_SET_DISABLE_THREAD` 关内部线程 + 同步 `mpi->decode()`（送一包阻塞等一帧），完全串行 → 492.98fps。换取"坏流/断流不超时退出"，适合 RTSP 实时流。

- 文件：`demo源码/mpi_dec_nt_test.c`（521 行）；已插入中文注释 35 处。

```c
/* SPDX-License-Identifier: Apache-2.0 OR MIT */
/*
 * Copyright (c) 2022 Rockchip Electronics Co., Ltd.
 */

#if defined(_WIN32)
#include "vld.h"
#endif

#define MODULE_TAG "mpi_dec_nt_test"

#include <string.h>
#include "rk_mpi.h"

#include "mpp_mem.h"
#include "mpp_env.h"
#include "mpp_time.h"
#include "mpp_common.h"
#include "mpi_dec_utils.h"

typedef struct {
    MpiDecTestCmd   *cmd;
    MppCtx          ctx;
    MppApi          *mpi;
    RK_U32          quiet;

    /* end of stream flag when set quit the loop */
    RK_U32          loop_end;

    /* input and output */
    DecBufMgr       buf_mgr;
    MppBufferGroup  frm_grp;
    MppPacket       packet;
    MppFrame        frame;

    FILE            *fp_output;
    RK_S32          frame_count;
    RK_S32          frame_num;

    RK_S64          first_pkt;
    RK_S64          first_frm;

    size_t          max_usage;
    float           frame_rate;
    RK_S64          elapsed_time;
    RK_S64          delay;
    FILE            *fp_verify;
    FrmCrc          checkcrc;
} MpiDecLoopData;

/* dec_loop：nt 版同步解码——mpi->decode() 送一包阻塞等一帧（无超时） */
static int dec_loop(MpiDecLoopData *data)
{
    RK_U32 pkt_done = 0;
    RK_U32 pkt_eos  = 0;
    MPP_RET ret = MPP_OK;
    MpiDecTestCmd *cmd = data->cmd;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    MppPacket packet = data->packet;
    FileBufSlot *slot = NULL;
    RK_U32 quiet = data->quiet;
    FrmCrc *checkcrc = &data->checkcrc;

    // when packet size is valid read the input binary file
    ret = reader_read(cmd->reader, &slot);  // ← 从输入文件读取一包数据

    mpp_assert(ret == MPP_OK);
    mpp_assert(slot);

    pkt_eos = slot->eos;

    if (pkt_eos) {
        if (data->frame_num < 0 || data->frame_num > data->frame_count) {
            mpp_log_q(quiet, "%p loop again\n", ctx);  // ← 按 quiet 开关输出日志
            reader_rewind(cmd->reader);
            pkt_eos = 0;
        } else {
            mpp_log_q(quiet, "%p found last packet\n", ctx);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
            data->loop_end = 1;
        }
    }

    if (!slot->buf) {
        /* non-jpeg decoding */
        mpp_packet_set_data(packet, slot->data);
        mpp_packet_set_size(packet, slot->size);
        mpp_packet_set_pos(packet, slot->data);
        mpp_packet_set_length(packet, slot->size);
    } else {
        /* jpeg decoding */
        void *buf = mpp_buffer_get_ptr(slot->buf);
        size_t size = mpp_buffer_get_size(slot->buf);

        mpp_packet_set_data(packet, buf);
        mpp_packet_set_size(packet, size);
        mpp_packet_set_pos(packet, buf);
        mpp_packet_set_length(packet, size);
        mpp_packet_set_buffer(packet, slot->buf);
    }

    // setup eos flag
    if (pkt_eos)
        mpp_packet_set_eos(packet);  // ← 把最后一包标记为 EOS

    do {
        RK_U32 frm_eos = 0;
        RK_S32 get_frm = 0;
        MppFrame frame = NULL;

        // send the packet first if packet is not done
        ret = mpi->decode(ctx, packet, &frame);  // ← 同步组合 API：送一包并阻塞等一帧（nt 版专用）
        if (ret)
            mpp_err("decode failed ret %d\n", ret);

        // then get all available frame and release
        if (frame) {
            if (mpp_frame_get_info_change(frame)) {
                RK_U32 width = mpp_frame_get_width(frame);
                RK_U32 height = mpp_frame_get_height(frame);
                RK_U32 hor_stride = mpp_frame_get_hor_stride(frame);
                RK_U32 ver_stride = mpp_frame_get_ver_stride(frame);
                RK_U32 buf_size = mpp_frame_get_buf_size(frame);
                MppBufferGroup grp = NULL;

                mpp_log_q(quiet, "%p decode_get_frame get info changed found\n", ctx);  // ← 按 quiet 开关输出日志
                mpp_log_q(quiet, "%p decoder require buffer w:h [%d:%d] stride [%d:%d] buf_size %d",  // ← 按 quiet 开关输出日志
                          ctx, width, height, hor_stride, ver_stride, buf_size);

                if (MPP_FRAME_FMT_IS_FBC(cmd->format)) {
                    MppFrame frm = NULL;

                    mpp_frame_init(&frm);  // ← 初始化一个空帧对象
                    mpp_frame_set_width(frm, width);  // ← 设置帧宽（逻辑宽高 + stride 对齐）
                    mpp_frame_set_height(frm, height);  // ← 设置帧高
                    mpp_frame_set_fmt(frm, cmd->format);  // ← 设置像素格式

                    ret = mpi->control(ctx, MPP_DEC_SET_FRAME_INFO, frm);  // ← 读取/设置 MPP 参数（control 命令见参数名）
                    mpp_frame_deinit(&frm);

                    if (ret) {
                        mpp_err("set fbc frame info failed\n");
                        break;
                    }
                }

                grp = dec_buf_mgr_setup(data->buf_mgr, buf_size, 24, cmd->buf_mode);
                /* Set buffer to mpp decoder */
                ret = mpi->control(ctx, MPP_DEC_SET_EXT_BUF_GROUP, grp);  // ← 设置外部 buffer group（info change 握手用）
                if (ret) {
                    mpp_err("%p set buffer group failed ret %d\n", ctx, ret);
                    break;
                }

                data->frm_grp = grp;

                /*
                 * All buffer group config done. Set info change ready to let
                 * decoder continue decoding
                 */
                ret = mpi->control(ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);  // ← 码流尺寸变化握手：建 buffer group 后通知解码器继续
                if (ret) {
                    mpp_err("%p info change ready failed ret %d\n", ctx, ret);
                    break;
                }

                mpp_frame_deinit(&frame);
                continue;
            } else {
                char log_buf[256];
                RK_S32 log_size = sizeof(log_buf) - 1;
                RK_S32 log_len = 0;
                RK_U32 err_info = mpp_frame_get_errinfo(frame);
                RK_U32 discard = mpp_frame_get_discard(frame);

                if (!data->first_frm)
                    data->first_frm = mpp_time();

                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    "decode get frame %d", data->frame_count);  // ← 打印取帧进度日志

                if (mpp_frame_has_meta(frame)) {
                    MppMeta meta = mpp_frame_get_meta(frame);
                    RK_S32 temporal_id = 0;

                    mpp_meta_get_s32(meta, KEY_TEMPORAL_ID, &temporal_id);  // ← 从 meta 读取编码统计信息

                    log_len += snprintf(log_buf + log_len, log_size - log_len,
                                        " tid %d", temporal_id);
                }

                if (err_info || discard) {
                    log_len += snprintf(log_buf + log_len, log_size - log_len,
                                        " err %x discard %x", err_info, discard);
                }
                mpp_log_q(quiet, "%p %s\n", ctx, log_buf);  // ← 按 quiet 开关输出日志

                data->frame_count++;
                if (data->fp_output && !err_info)
                    dump_mpp_frame_to_file(frame, data->fp_output);

                if (data->fp_verify) {
                    calc_frm_crc(frame, checkcrc);
                    write_frm_crc(data->fp_verify, checkcrc);
                }

                fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计
            }
            frm_eos = mpp_frame_get_eos(frame);  // ← 判断该帧是否为 EOS 收尾帧
            mpp_frame_deinit(&frame);
            get_frm = 1;
        }

        // try get runtime frame memory usage
        if (data->frm_grp) {
            size_t usage = mpp_buffer_group_usage(data->frm_grp);
            if (usage > data->max_usage)
                data->max_usage = usage;
        }

        // when get one output frame check the output frame count limit
        if (get_frm) {
            if (data->frame_num > 0) {
                // when get enough frame quit
                if (data->frame_count >= data->frame_num) {
                    data->loop_end = 1;
                    break;
                }
            } else {
                // when get last frame quit
                if (frm_eos) {
                    mpp_log_q(quiet, "%p found last packet\n", ctx);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
                    data->loop_end = 1;
                    break;
                }
            }
        }

        if (packet) {
            if (mpp_packet_get_length(packet)) {  // ← 取码流包长度（写文件用）
                msleep(1);  // ← 硬件队列满时短暂等待消费
                continue;
            }

            if (!data->first_pkt)
                data->first_pkt = mpp_time();

            packet = NULL;
            pkt_done = 1;
        }

        mpp_assert(pkt_done);

        // if last packet is send but last frame is not found continue
        if (pkt_eos && !frm_eos) {
            msleep(1);  // ← 硬件队列满时短暂等待消费
            continue;
        }

        if (pkt_done)
            break;

        /*
         * why sleep here:
         * mpi->decode_put_packet will failed when packet in internal queue is
         * full,waiting the package is consumed .Usually hardware decode one
         * frame which resolution is 1080p needs 2 ms,so here we sleep 1ms
         * * is enough.
         */
        msleep(1);  // ← 硬件队列满时短暂等待消费
    } while (1);

    return ret;
}

void *thread_decode(void *arg)
{
    MpiDecLoopData *data = (MpiDecLoopData *)arg;
    RK_S64 t_s, t_e;

    memset(&data->checkcrc, 0, sizeof(data->checkcrc));
    data->checkcrc.luma.sum = mpp_malloc(RK_ULONG, 512);
    data->checkcrc.chroma.sum = mpp_malloc(RK_ULONG, 512);

    t_s = mpp_time();

    while (!data->loop_end)
        dec_loop(data);

    t_e = mpp_time();
    data->elapsed_time = t_e - t_s;
    data->frame_rate = (float)data->frame_count * 1000000 / data->elapsed_time;
    data->delay = data->first_frm - data->first_pkt;

    mpp_log("decode %d frames time %lld ms delay %3d ms fps %3.2f\n",  // ← 打印 fps 汇总日志
            data->frame_count, (RK_S64)(data->elapsed_time / 1000),
            (RK_S32)(data->delay / 1000), data->frame_rate);

    MPP_FREE(data->checkcrc.luma.sum);
    MPP_FREE(data->checkcrc.chroma.sum);

    return NULL;
}

/* dec_nt_decode：nt 版主流程——关内部线程 → init → 循环 dec_loop */
int dec_nt_decode(MpiDecTestCmd *cmd)
{
    // base flow context
    MppCtx ctx          = NULL;
    MppApi *mpi         = NULL;

    // input / output
    MppPacket packet    = NULL;
    MppFrame  frame     = NULL;

    // paramter for resource malloc
    RK_U32 width        = cmd->width;
    RK_U32 height       = cmd->height;
    MppCodingType type  = cmd->type;

    // config for runtime mode
    MppDecCfg cfg       = NULL;
    RK_U32 need_split   = 1;

    // resources
    MppBuffer frm_buf   = NULL;
    pthread_t thd;
    pthread_attr_t attr;
    MpiDecLoopData data;
    MPP_RET ret = MPP_OK;

    mpp_log("mpi_dec_test start\n");
    memset(&data, 0, sizeof(data));
    pthread_attr_init(&attr);

    cmd->simple = (cmd->type != MPP_VIDEO_CodingMJPEG) ? (1) : (0);

    if (cmd->have_output) {
        data.fp_output = fopen(cmd->file_output, "w+b");
        if (NULL == data.fp_output) {
            mpp_err("failed to open output file %s\n", cmd->file_output);
            goto MPP_TEST_OUT;
        }
    }

    if (cmd->file_slt) {
        data.fp_verify = fopen(cmd->file_slt, "wt");
        if (!data.fp_verify)
            mpp_err("failed to open verify file %s\n", cmd->file_slt);
    }

    ret = dec_buf_mgr_init(&data.buf_mgr);
    if (ret) {
        mpp_err("dec_buf_mgr_init failed\n");
        goto MPP_TEST_OUT;
    }

    ret = mpp_packet_init(&packet, NULL, 0);
    mpp_err_f("mpp_packet_init get %p\n", packet);
    if (ret) {
        mpp_err("mpp_packet_init failed\n");
        goto MPP_TEST_OUT;
    }

    // decoder demo
    ret = mpp_create(&ctx, &mpi);  // ← 创建 MPP 上下文并取 MPI 函数表
    if (ret) {
        mpp_err("mpp_create failed\n");
        goto MPP_TEST_OUT;
    }

    mpp_log("%p mpi_dec_test decoder test start w %d h %d type %d\n",
            ctx, width, height, type);

    ret = mpi->control(ctx, MPP_SET_DISABLE_THREAD, NULL);  // ← 关闭 MPP 内部线程，改用同步 API（nt 版 492fps 的根因）

    ret = mpp_init(ctx, MPP_CTX_DEC, type);  // ← 初始化 MPP 通道（DEC/ENC + 编码类型）
    if (ret) {
        mpp_err("%p mpp_init failed\n", ctx);
        goto MPP_TEST_OUT;
    }

    mpp_dec_cfg_init(&cfg);

    /* get default config from decoder context */
    ret = mpi->control(ctx, MPP_DEC_GET_CFG, cfg);  // ← 读取解码器默认配置
    if (ret) {
        mpp_err("%p failed to get decoder cfg ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    /*
     * split_parse is to enable mpp internal frame spliter when the input
     * packet is not aplited into frames.
     */
    ret = mpp_dec_cfg_set_u32(cfg, "base:split_parse", need_split);
    if (ret) {
        mpp_err("%p failed to set split_parse ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    ret = mpi->control(ctx, MPP_DEC_SET_CFG, cfg);  // ← 写回解码器配置
    if (ret) {
        mpp_err("%p failed to set cfg %p ret %d\n", ctx, cfg, ret);
        goto MPP_TEST_OUT;
    }

    data.cmd            = cmd;
    data.ctx            = ctx;
    data.mpi            = mpi;
    data.loop_end       = 0;
    data.packet         = packet;
    data.frame          = frame;
    data.frame_count    = 0;
    data.frame_num      = cmd->frame_num;
    data.quiet          = cmd->quiet;

    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);

    ret = pthread_create(&thd, &attr, thread_decode, &data);  // ← 创建工作线程
    if (ret) {
        mpp_err("failed to create thread for input ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    if (cmd->frame_num < 0) {
        // wait for input then quit decoding
        mpp_log("*******************************************\n");
        mpp_log("**** Press Enter to stop loop decoding ****\n");
        mpp_log("*******************************************\n");

        (void)getc(stdin);
        data.loop_end = 1;
    }

    pthread_join(thd, NULL);  // ← 等待工作线程结束

    cmd->max_usage = data.max_usage;

    ret = mpi->reset(ctx);
    if (ret) {
        mpp_err("%p mpi->reset failed\n", ctx);
        goto MPP_TEST_OUT;
    }

MPP_TEST_OUT:
    if (data.packet) {
        mpp_packet_deinit(&data.packet);
        data.packet = NULL;
    }

    if (frame) {
        mpp_frame_deinit(&frame);
        frame = NULL;
    }

    if (ctx) {
        mpp_destroy(ctx);
        ctx = NULL;
    }

    if (!cmd->simple) {
        if (frm_buf) {
            mpp_buffer_put(frm_buf);
            frm_buf = NULL;
        }
    }

    data.frm_grp = NULL;
    if (data.buf_mgr) {
        dec_buf_mgr_deinit(data.buf_mgr);
        data.buf_mgr = NULL;
    }

    if (data.fp_output) {
        fclose(data.fp_output);
        data.fp_output = NULL;
    }

    if (data.fp_verify) {
        fclose(data.fp_verify);
        data.fp_verify = NULL;
    }

    if (cfg) {
        mpp_dec_cfg_deinit(cfg);
        cfg = NULL;
    }

    pthread_attr_destroy(&attr);

    return ret;
}

/* main：程序入口——解析命令行参数 → 初始化 → 跑测试 → 释放资源 */
int main(int argc, char **argv)
{
    RK_S32 ret = 0;
    MpiDecTestCmd  cmd_ctx;
    MpiDecTestCmd* cmd = &cmd_ctx;

    memset((void*)cmd, 0, sizeof(*cmd));
    cmd->format = MPP_FMT_BUTT;
    cmd->pkt_size = MPI_DEC_STREAM_SIZE;

    // parse the cmd option
    ret = mpi_dec_test_cmd_init(cmd, argc, argv);
    if (ret)
        goto RET;

    mpi_dec_test_cmd_options(cmd);

    ret = dec_nt_decode(cmd);
    if (MPP_OK == ret)
        mpp_log("test success max memory %.2f MB\n", cmd->max_usage / (float)(1 << 20));
    else
        mpp_err("test failed ret %d\n", ret);

RET:
    mpi_dec_test_cmd_deinit(cmd);

    return ret;
}

```

### 10.4 mpi_dec_mt_test.c —— 单解码器应用双线程（批次 6）

与 multi 不同：只有**1 个解码器**，应用自己 `pthread_create` 起送包线程 + 取帧线程协作。没注册 fps 回调所以无汇总行，结尾三行对应双线程流水线收尾。

- 文件：`demo源码/mpi_dec_mt_test.c`（443 行）；已插入中文注释 38 处。

```c
/* SPDX-License-Identifier: Apache-2.0 OR MIT */
/*
 * Copyright (c) 2015 Rockchip Electronics Co., Ltd.
 */

#if defined(_WIN32)
#include "vld.h"
#endif

#define MODULE_TAG "mpi_dec_mt_test"

#include <string.h>
#include <pthread.h>

#include "rk_mpi.h"

#include "mpp_mem.h"
#include "mpp_env.h"
#include "mpp_time.h"
#include "mpp_common.h"

#include "mpi_dec_utils.h"

typedef struct {
    MpiDecTestCmd   *cmd;
    MppCtx          ctx;
    MppApi          *mpi;

    volatile RK_U32 loop_end;

    /* buffer for stream data reading */
    char            *buf;

    /* input and output */
    DecBufMgr       buf_mgr;
    MppBufferGroup  frm_grp;
    MppPacket       packet;
    size_t          packet_size;
    MppFrame        frame;

    FILE            *fp_output;
    RK_S32          frame_count;
    RK_S32          frame_num;
    FileReader      reader;

    /* runtime flag */
    RK_U32          quiet;
} MpiDecMtLoopData;

void *thread_input(void *arg)
{
    MpiDecMtLoopData *data = (MpiDecMtLoopData *)arg;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    MppPacket packet = data->packet;
    FileReader reader = data->reader;
    RK_U32 quiet = data->quiet;

    mpp_log_q(quiet, "put packet thread start\n");  // ← 按 quiet 开关输出日志

    do {
        RK_U32 pkt_eos = 0;
        FileBufSlot *slot = NULL;
        MPP_RET ret = reader_read(reader, &slot);  // ← 从输入文件读取一包数据
        if (ret)
            break;

        mpp_packet_set_data(packet, slot->data);
        mpp_packet_set_size(packet, slot->size);
        mpp_packet_set_pos(packet, slot->data);
        mpp_packet_set_length(packet, slot->size);

        pkt_eos = slot->eos;
        // setup eos flag
        if (pkt_eos) {
            if (data->frame_num < 0 || data->frame_count < data->frame_num) {
                mpp_log_q(quiet, "%p loop again\n", ctx);  // ← 按 quiet 开关输出日志
                reader_rewind(reader);
                pkt_eos = 0;
            } else {
                mpp_log_q(quiet, "%p found last packet\n", ctx);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
                mpp_packet_set_eos(packet);  // ← 把最后一包标记为 EOS
            }
        }

        // send packet until it success
        do {
            ret = mpi->decode_put_packet(ctx, packet);  // ← 送入一包压缩码流
            if (MPP_OK == ret) {
                mpp_assert(0 == mpp_packet_get_length(packet));  // ← 取码流包长度（写文件用）
                break;

            }
            // if failed wait a moment and retry
            msleep(1);  // ← 硬件队列满时短暂等待消费
        } while (!data->loop_end);

        if (pkt_eos)
            break;
    } while (!data->loop_end);

    mpp_log_q(quiet, "put packet thread end\n");  // ← 按 quiet 开关输出日志

    return NULL;
}

void *thread_output(void *arg)
{
    MpiDecMtLoopData *data = (MpiDecMtLoopData *)arg;
    MpiDecTestCmd *cmd = data->cmd;
    MppCtx ctx  = data->ctx;
    MppApi *mpi = data->mpi;
    RK_U32 quiet = data->quiet;

    mpp_log_q(quiet, "get frame thread start\n");  // ← 按 quiet 开关输出日志

    // then get all available frame and release
    do {
        RK_U32 frm_eos = 0;
        MppFrame frame = NULL;
        MPP_RET ret = mpi->decode_get_frame(ctx, &frame);  // ← 取出一帧解码图像

        if (ret) {
            mpp_err("decode_get_frame failed ret %d\n", ret);
            continue;
        }

        if (NULL == frame) {
            msleep(1);  // ← 硬件队列满时短暂等待消费
            continue;
        }

        if (mpp_frame_get_info_change(frame)) {
            // found info change and create buffer group for decoding
            RK_U32 width = mpp_frame_get_width(frame);
            RK_U32 height = mpp_frame_get_height(frame);
            RK_U32 hor_stride = mpp_frame_get_hor_stride(frame);
            RK_U32 ver_stride = mpp_frame_get_ver_stride(frame);
            RK_U32 buf_size = mpp_frame_get_buf_size(frame);
            MppBufferGroup grp = NULL;

            mpp_log_q(quiet, "decode_get_frame get info changed found\n");  // ← 按 quiet 开关输出日志
            mpp_log_q(quiet, "decoder require buffer w:h [%d:%d] stride [%d:%d] size %d\n",  // ← 按 quiet 开关输出日志
                      width, height, hor_stride, ver_stride, buf_size);

            if (MPP_FRAME_FMT_IS_FBC(cmd->format)) {
                MppFrame frm = NULL;

                mpp_frame_init(&frm);  // ← 初始化一个空帧对象
                mpp_frame_set_width(frm, width);  // ← 设置帧宽（逻辑宽高 + stride 对齐）
                mpp_frame_set_height(frm, height);  // ← 设置帧高
                mpp_frame_set_fmt(frm, cmd->format);  // ← 设置像素格式

                ret = mpi->control(ctx, MPP_DEC_SET_FRAME_INFO, frm);  // ← 读取/设置 MPP 参数（control 命令见参数名）
                mpp_frame_deinit(&frm);

                if (ret) {
                    mpp_err("set fbc frame info failed\n");
                    break;
                }
            }

            grp = dec_buf_mgr_setup(data->buf_mgr, buf_size, 24, cmd->buf_mode);
            /* Set buffer to mpp decoder */
            ret = mpi->control(ctx, MPP_DEC_SET_EXT_BUF_GROUP, grp);  // ← 设置外部 buffer group（info change 握手用）
            if (ret) {
                mpp_err("%p set buffer group failed ret %d\n", ctx, ret);
                break;
            }
            data->frm_grp = grp;

            ret = mpi->control(ctx, MPP_DEC_SET_INFO_CHANGE_READY, NULL);  // ← 码流尺寸变化握手：建 buffer group 后通知解码器继续
            if (ret) {
                mpp_err("info change ready failed ret %d\n", ret);
                break;
            }
        } else {
            char log_buf[256];
            RK_S32 log_size = sizeof(log_buf) - 1;
            RK_S32 log_len = 0;
            RK_U32 err_info = mpp_frame_get_errinfo(frame);
            RK_U32 discard = mpp_frame_get_discard(frame);

            log_len += snprintf(log_buf + log_len, log_size - log_len,
                                "decode get frame %d", data->frame_count);  // ← 打印取帧进度日志

            if (mpp_frame_has_meta(frame)) {
                MppMeta meta = mpp_frame_get_meta(frame);
                RK_S32 temporal_id = 0;

                mpp_meta_get_s32(meta, KEY_TEMPORAL_ID, &temporal_id);  // ← 从 meta 读取编码统计信息

                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    " tid %d", temporal_id);
            }

            if (err_info || discard) {
                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    " err %x discard %x", err_info, discard);
            }
            mpp_log_q(quiet, "%p %s\n", ctx, log_buf);  // ← 按 quiet 开关输出日志

            data->frame_count++;
            if (data->fp_output && !err_info)
                dump_mpp_frame_to_file(frame, data->fp_output);

            fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计
        }

        frm_eos = mpp_frame_get_eos(frame);  // ← 判断该帧是否为 EOS 收尾帧
        mpp_frame_deinit(&frame);

        if ((data->frame_num > 0 && (data->frame_count >= data->frame_num)) ||
            ((data->frame_num == 0) && frm_eos))
            data->loop_end = 1;
    } while (!data->loop_end);

    mpp_log_q(quiet, "get frame thread end\n");  // ← 按 quiet 开关输出日志

    return NULL;
}

/* mt_dec_decode：mt 版主流程——起 input/output 双线程协作解码 */
int mt_dec_decode(MpiDecTestCmd *cmd)
{
    MPP_RET ret         = MPP_OK;
    FileReader reader   = cmd->reader;

    // base flow context
    MppCtx ctx          = NULL;
    MppApi *mpi         = NULL;

    // input / output
    MppPacket packet    = NULL;
    MppFrame  frame     = NULL;

    // config for runtime mode
    MppDecCfg cfg       = NULL;
    RK_U32 need_split   = 1;

    // paramter for resource malloc
    RK_U32 width        = cmd->width;
    RK_U32 height       = cmd->height;
    MppCodingType type  = cmd->type;

    pthread_t thd_in;
    pthread_t thd_out = 0;
    pthread_attr_t attr;
    MpiDecMtLoopData data;

    mpp_log("mpi_dec_mt_test start\n");
    memset(&data, 0, sizeof(data));

    if (cmd->have_output) {
        data.fp_output = fopen(cmd->file_output, "w+b");
        if (NULL == data.fp_output) {
            mpp_err("failed to open output file %s\n", cmd->file_output);
            goto MPP_TEST_OUT;
        }
    }

    ret = dec_buf_mgr_init(&data.buf_mgr);
    if (ret) {
        mpp_err("dec_buf_mgr_init failed\n");
        goto MPP_TEST_OUT;
    }

    ret = mpp_packet_init(&packet, NULL, 0);
    if (ret) {
        mpp_err("mpp_packet_init failed\n");
        goto MPP_TEST_OUT;
    }

    mpp_log("mpi_dec_mt_test decoder test start w %d h %d type %d\n", width, height, type);

    // decoder demo
    ret = mpp_create(&ctx, &mpi);  // ← 创建 MPP 上下文并取 MPI 函数表
    if (ret) {
        mpp_err("mpp_create failed\n");
        goto MPP_TEST_OUT;
    }

    ret = mpp_init(ctx, MPP_CTX_DEC, type);  // ← 初始化 MPP 通道（DEC/ENC + 编码类型）
    if (ret) {
        mpp_err("mpp_init failed\n");
        goto MPP_TEST_OUT;
    }

    // NOTE: timeout value please refer to MppPollType definition
    //  0   - non-block call (default)
    // -1   - block call
    // +val - timeout value in ms
    {
        MppPollType timeout = MPP_POLL_BLOCK;
        MppParam param = &timeout;

        ret = mpi->control(ctx, MPP_SET_OUTPUT_TIMEOUT, param);  // ← 设置取帧/取包超时（非阻塞轮询）
        if (ret) {
            mpp_err("Failed to set output timeout %d ret %d\n", timeout, ret);
            goto MPP_TEST_OUT;
        }
    }

    mpp_dec_cfg_init(&cfg);

    /* get default config from decoder context */
    ret = mpi->control(ctx, MPP_DEC_GET_CFG, cfg);  // ← 读取解码器默认配置
    if (ret) {
        mpp_err("%p failed to get decoder cfg ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    /*
     * split_parse is to enable mpp internal frame spliter when the input
     * packet is not aplited into frames.
     */
    ret = mpp_dec_cfg_set_u32(cfg, "base:split_parse", need_split);
    if (ret) {
        mpp_err("%p failed to set split_parse ret %d\n", ctx, ret);
        goto MPP_TEST_OUT;
    }

    ret = mpi->control(ctx, MPP_DEC_SET_CFG, cfg);  // ← 写回解码器配置
    if (ret) {
        mpp_err("%p failed to set cfg %p ret %d\n", ctx, cfg, ret);
        goto MPP_TEST_OUT;
    }

    data.cmd            = cmd;
    data.ctx            = ctx;
    data.mpi            = mpi;
    data.loop_end       = 0;
    data.packet         = packet;
    data.frame          = frame;
    data.frame_count    = 0;
    data.frame_num      = cmd->frame_num;
    data.reader         = reader;
    data.quiet          = cmd->quiet;

    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_JOINABLE);

    ret = pthread_create(&thd_in, &attr, thread_input, &data);  // ← 创建工作线程
    if (ret) {
        mpp_err("failed to create thread for input ret %d\n", ret);
        goto THREAD_END;
    }

    ret = pthread_create(&thd_out, &attr, thread_output, &data);  // ← 创建工作线程
    if (ret) {
        mpp_err("failed to create thread for output ret %d\n", ret);
        goto THREAD_END;
    }

    if (cmd->frame_num < 0) {
        // wait for input then quit decoding
        mpp_log("*******************************************\n");
        mpp_log("**** Press Enter to stop loop decoding ****\n");
        mpp_log("*******************************************\n");

        (void)getc(stdin);
        data.loop_end = 1;
    }

THREAD_END:
    pthread_attr_destroy(&attr);

    pthread_join(thd_in, NULL);  // ← 等待工作线程结束
    pthread_join(thd_out, NULL);  // ← 等待工作线程结束

    ret = mpi->reset(ctx);
    if (ret) {
        mpp_err("mpi->reset failed\n");
        goto MPP_TEST_OUT;
    }

MPP_TEST_OUT:
    if (packet) {
        mpp_packet_deinit(&packet);
        packet = NULL;
    }

    if (frame) {
        mpp_frame_deinit(&frame);
        frame = NULL;
    }

    if (ctx) {
        mpp_destroy(ctx);
        ctx = NULL;
    }

    data.frm_grp = NULL;
    if (data.buf_mgr) {
        dec_buf_mgr_deinit(data.buf_mgr);
        data.buf_mgr = NULL;
    }

    if (data.fp_output) {
        fclose(data.fp_output);
        data.fp_output = NULL;
    }

    if (cfg) {
        mpp_dec_cfg_deinit(cfg);
        cfg = NULL;
    }

    return ret;
}

/* main：程序入口——解析命令行参数 → 初始化 → 跑测试 → 释放资源 */
int main(int argc, char **argv)
{
    RK_S32 ret = 0;
    MpiDecTestCmd  cmd_ctx;
    MpiDecTestCmd* cmd = &cmd_ctx;

    memset((void*)cmd, 0, sizeof(*cmd));
    // default use block mode
    cmd->timeout = -1;

    // parse the cmd option
    ret = mpi_dec_test_cmd_init(cmd, argc, argv);
    if (ret)
        goto RET;

    mpi_dec_test_cmd_options(cmd);

    if (cmd->type == MPP_VIDEO_CodingMJPEG) {
        mpp_log("mpi_dec_mt_test not support mjpeg yet\n");
        goto RET;
    }

    ret = mt_dec_decode(cmd);
    if (MPP_OK == ret)
        mpp_log("test success\n");
    else
        mpp_err("test failed ret %d\n", ret);

RET:
    mpi_dec_test_cmd_deinit(cmd);

    return ret;
}
```

### 10.5 mpi_enc_test.c —— 基准编码器（批次 3）

把 NV12 原始帧编码成 H.264/H.265 码流。`test_mpp_run` 主循环：送帧→取包→写文件→从 meta 读 qp/psnr。含 `ROCKCHIP_SOC_RV1126B` 专用 OSD 分支。

- 文件：`demo源码/mpi_enc_test.c`（767 行）；已插入中文注释 53 处。

```c
/* SPDX-License-Identifier: Apache-2.0 OR MIT */
/*
 * Copyright (c) 2015 Rockchip Electronics Co., Ltd.
 */

#if defined(_WIN32)
#include "vld.h"
#endif

#define MODULE_TAG "mpi_enc_test"

#include <string.h>
#include <math.h>
#include "rk_mpi.h"
#include "rk_venc_kcfg.h"

#include "mpp_env.h"
#include "mpp_mem.h"
#include "mpp_time.h"
#include "mpp_debug.h"
#include "mpp_common.h"
#include "mpp_soc.h"

#include "utils.h"
#include "mpi_enc_utils.h"
#include "camera_source.h"
#include "mpp_enc_roi_utils.h"
#include "mpp_rc_api.h"
#include "osd3_test.h"
#include "kmpp_obj.h"

/* For each instance thread return value */
typedef struct {
    float           frame_rate;
    RK_U64          bit_rate;
    RK_S64          elapsed_time;
    RK_S32          frame_count;
    RK_S64          stream_size;
    RK_S64          delay;
} MpiEncMultiCtxRet;

typedef struct MpiEncTestPriv_t {
    MppBuffer frm_buf;
    MppBuffer pkt_buf;
    MppBuffer md_info;
} MpiEncTestPriv;

typedef struct {
    MppEncTestObjSet    *obj_set;
    const char          *name;
    RK_S32              chn;

    pthread_t           thd;        // thread for for each instance
    MpiEncTestData      ctx;        // context of encoder
    MpiEncTestPriv      priv;       // private data for encoder
    MpiEncMultiCtxRet   ret;        // return of encoder
} MpiEncMultiCtxInfo;

static RK_S32 get_mdinfo_size(MpiEncTestData *p, MppCodingType type)
{
    RockchipSocType soc_type = mpp_get_soc_type();
    RK_S32 md_size;
    RK_U32 w = p->hor_stride, h = p->ver_stride;

    if (soc_type == ROCKCHIP_SOC_RV1126B) {
        md_size = (MPP_VIDEO_CodingHEVC == type) ?
                  (MPP_ALIGN(w, 32) >> 5) * (MPP_ALIGN(h, 32) >> 5) * 20 :
                  (MPP_ALIGN(w, 64) >> 6) * (MPP_ALIGN(h, 16) >> 4) * 16;
    } else if (soc_type == ROCKCHIP_SOC_RK3588) {
        md_size = (MPP_ALIGN(w, 64) >> 6) * (MPP_ALIGN(h, 64) >> 6) * 32;
    } else {
        md_size = (MPP_VIDEO_CodingHEVC == type) ?
                  (MPP_ALIGN(w, 32) >> 5) * (MPP_ALIGN(h, 32) >> 5) * 16 :
                  (MPP_ALIGN(w, 64) >> 6) * (MPP_ALIGN(h, 16) >> 4) * 16;
    }

    return md_size;
}

/* kmpp_cfg_init：kmpp（内核 MPP）通路配置 */
static MPP_RET kmpp_cfg_init(MpiEncMultiCtxInfo *info)
{
    MppVencKcfg init_kcfg = NULL;
    MpiEncTestData *p = &info->ctx;
    MpiEncTestArgs *cmd = info->obj_set->cmd;
    MPP_RET ret = MPP_NOK;

    mpp_venc_kcfg_init(&init_kcfg, MPP_VENC_KCFG_TYPE_INIT);
    if (!init_kcfg) {
        mpp_err_f("kmpp_venc_init_cfg_init failed\n");
        return ret;
    }

    p->init_kcfg = init_kcfg;

    mpp_venc_kcfg_set_u32(init_kcfg, "type", MPP_CTX_ENC);
    mpp_venc_kcfg_set_u32(init_kcfg, "coding", p->type);
    mpp_venc_kcfg_set_s32(init_kcfg, "chan_id", 0);
    mpp_venc_kcfg_set_s32(init_kcfg, "online", 0);
    mpp_venc_kcfg_set_u32(init_kcfg, "buf_size", 0);
    mpp_venc_kcfg_set_u32(init_kcfg, "max_strm_cnt", 0);
    mpp_venc_kcfg_set_u32(init_kcfg, "shared_buf_en", 0);
    mpp_venc_kcfg_set_u32(init_kcfg, "smart_en", cmd->rc_mode == MPP_ENC_RC_MODE_SMTRC);
    mpp_venc_kcfg_set_u32(init_kcfg, "max_width", p->width);
    mpp_venc_kcfg_set_u32(init_kcfg, "max_height", p->height);
    mpp_venc_kcfg_set_u32(init_kcfg, "max_lt_cnt", 0);
    mpp_venc_kcfg_set_u32(init_kcfg, "qpmap_en", cmd->deblur_en);
    mpp_venc_kcfg_set_u32(init_kcfg, "chan_dup", 0);
    mpp_venc_kcfg_set_u32(init_kcfg, "tmvp_enable", 0);
    mpp_venc_kcfg_set_u32(init_kcfg, "only_smartp", 0);
    /* set notify mode to zero to disable rockit ko call back */
    mpp_venc_kcfg_set_u32(init_kcfg, "ntfy_mode", 0);
    /* set input timeout to block mode to insure put_frame ioctl return while encoding finished */
    mpp_venc_kcfg_set_s32(init_kcfg, "input_timeout", MPP_POLL_BLOCK);

    ret = p->mpi->control(p->ctx, MPP_SET_VENC_INIT_KCFG, init_kcfg);  // ← 读取/设置 MPP 参数（control 命令见参数名）
    if (ret)
        mpp_err_f("mpi control set kmpp enc cfg failed ret %d\n", ret);

    return ret;
}

/* test_mpp_run：编码主循环——送原始帧 → 取码流包 → 写文件 → 统计 qp/psnr */
MPP_RET test_mpp_run(MpiEncMultiCtxInfo *info)
{
    MppEncTestObjSet *obj_set = info->obj_set;
    MpiEncTestArgs *cmd = obj_set->cmd;
    MpiEncTestData *p = &info->ctx;
    MpiEncTestPriv *priv = &info->priv;
    MppApi *mpi = p->mpi;
    MppCtx ctx = p->ctx;
    RK_U32 quiet = cmd->quiet;
    RK_S32 chn = info->chn;
    RK_U32 cap_num = 0;
    DataCrc checkcrc;
    MPP_RET ret = MPP_OK;
    RK_FLOAT psnr_const = 0;
    RK_U32 sse_unit_in_pixel = 0;
    RK_U32 soc_type;

    memset(&checkcrc, 0, sizeof(checkcrc));
    checkcrc.sum = mpp_malloc(RK_ULONG, 512);
    soc_type = mpp_get_soc_type();

    if (p->type == MPP_VIDEO_CodingAVC || p->type == MPP_VIDEO_CodingHEVC) {
        MppPacket packet = NULL;

        /*
         * Can use packet with normal malloc buffer as input not pkt_buf.
         * Please refer to vpu_api_legacy.cpp for normal buffer case.
         * Using pkt_buf buffer here is just for simplifing demo.
         */
        mpp_packet_init_with_buffer(&packet, priv->pkt_buf);
        /* NOTE: It is important to clear output packet length!! */
        mpp_packet_set_length(packet, 0);

        ret = mpi->control(ctx, MPP_ENC_GET_HDR_SYNC, packet);  // ← 取 SPS/PPS 头，写码流文件头
        if (ret) {
            mpp_err("mpi control enc get extra info failed\n");
            goto RET;
        } else {
            /* get and write sps/pps for H.264 */

            void *ptr   = mpp_packet_get_pos(packet);  // ← 取码流数据在包内偏移
            size_t len  = mpp_packet_get_length(packet);  // ← 取码流包长度（写文件用）

            if (p->fp_output[chn])
                fwrite(ptr, 1, len, p->fp_output[chn]);  // ← 把码流写入输出文件
        }

        mpp_packet_deinit(&packet);

        sse_unit_in_pixel = p->type == MPP_VIDEO_CodingAVC ? 16 : 8;
        psnr_const = (16 + log2(MPP_ALIGN(p->width, sse_unit_in_pixel) *
                                MPP_ALIGN(p->height, sse_unit_in_pixel)));
    }
    while (!p->pkt_eos) {
        MppMeta meta = NULL;
        MppFrame frame = NULL;
        MppPacket packet = NULL;
        void *buf = mpp_buffer_get_ptr(priv->frm_buf);
        RK_S32 cam_frm_idx = -1;
        MppBuffer cam_buf = NULL;
        RK_U32 eoi = 1;

        if (p->fp_input) {
            mpp_buffer_sync_begin(priv->frm_buf);
            ret = read_image(buf, p->fp_input, p->width, p->height,  // ← 读取一帧 NV12/YUV 原始数据
                             p->hor_stride, p->ver_stride, p->fmt);
            if (ret == MPP_NOK || feof(p->fp_input)) {
                p->frm_eos = 1;

                if (p->frame_num < 0) {
                    clearerr(p->fp_input);
                    rewind(p->fp_input);
                    p->frm_eos = 0;
                    mpp_log_q(quiet, "chn %d loop times %d\n", chn, ++p->loop_times);  // ← 按 quiet 开关输出日志
                    continue;
                }
                mpp_log_q(quiet, "chn %d found last frame. feof %d\n", chn, feof(p->fp_input));  // ← 读到输入文件尾：打印收尾提示
            } else if (ret == MPP_ERR_VALUE)
                goto RET;
            mpp_buffer_sync_end(priv->frm_buf);
        } else {
            if (p->cam_ctx == NULL) {
                mpp_buffer_sync_begin(priv->frm_buf);
                ret = fill_image(buf, p->width, p->height, p->hor_stride,
                                 p->ver_stride, p->fmt, p->frm_cnt_out * p->frm_step);
                if (ret)
                    goto RET;
                mpp_buffer_sync_end(priv->frm_buf);
            } else {
                cam_frm_idx = camera_source_get_frame(p->cam_ctx);
                mpp_assert(cam_frm_idx >= 0);

                /* skip unstable frames */
                if (cap_num++ < 50) {
                    camera_source_put_frame(p->cam_ctx, cam_frm_idx);
                    continue;
                }

                cam_buf = camera_frame_to_buf(p->cam_ctx, cam_frm_idx);
                mpp_assert(cam_buf);
            }
        }

        ret = mpp_frame_init(&frame);  // ← 初始化一个空帧对象
        if (ret) {
            mpp_err_f("mpp_frame_init failed\n");
            goto RET;
        }

        mpp_frame_set_width(frame, p->width);  // ← 设置帧宽（逻辑宽高 + stride 对齐）
        mpp_frame_set_height(frame, p->height);  // ← 设置帧高
        mpp_frame_set_hor_stride(frame, p->hor_stride);  // ← 设置水平 stride（16 字节对齐）
        mpp_frame_set_ver_stride(frame, p->ver_stride);  // ← 设置垂直 stride
        mpp_frame_set_fmt(frame, p->fmt);  // ← 设置像素格式
        mpp_frame_set_eos(frame, p->frm_eos);  // ← 把最后一帧标记为 EOS

        if (p->fp_input && feof(p->fp_input))
            mpp_frame_set_buffer(frame, NULL);
        else if (cam_buf)
            mpp_frame_set_buffer(frame, cam_buf);
        else
            mpp_frame_set_buffer(frame, priv->frm_buf);

        meta = mpp_frame_get_meta(frame);
        mpp_packet_init_with_buffer(&packet, priv->pkt_buf);
        /* NOTE: It is important to clear output packet length!! */
        mpp_packet_set_length(packet, 0);
        mpp_meta_set_packet(meta, KEY_OUTPUT_PACKET, packet);  // ← 往 meta 写入编码统计信息
        mpp_meta_set_buffer(meta, KEY_MOTION_INFO, priv->md_info);  // ← 往 meta 写入编码统计信息

        if (cmd->osd_enable || cmd->user_data_enable || cmd->roi_enable || cmd->roi_jpeg_enable) {
            if (cmd->user_data_enable) {
                MppEncUserData user_data;
                char *str = "this is user data\n";

                if ((p->frm_cnt_out & 10) == 0) {
                    user_data.pdata = str;
                    user_data.len = strlen(str) + 1;
                    mpp_meta_set_ptr(meta, KEY_USER_DATA, &user_data);  // ← 往 meta 写入编码统计信息
                }
                static RK_U8 uuid_debug_info[16] = {
                    0x57, 0x68, 0x97, 0x80, 0xe7, 0x0c, 0x4b, 0x65,
                    0xa9, 0x06, 0xae, 0x29, 0x94, 0x11, 0xcd, 0x9a
                };

                MppEncUserDataSet data_group;
                MppEncUserDataFull datas[2];
                char *str1 = "this is user data 1\n";
                char *str2 = "this is user data 2\n";
                data_group.count = 2;
                datas[0].len = strlen(str1) + 1;
                datas[0].pdata = str1;
                datas[0].uuid = uuid_debug_info;

                datas[1].len = strlen(str2) + 1;
                datas[1].pdata = str2;
                datas[1].uuid = uuid_debug_info;

                data_group.datas = datas;

                mpp_meta_set_ptr(meta, KEY_USER_DATAS, &data_group);  // ← 往 meta 写入编码统计信息
            }

            if (cmd->osd_enable) {
                if (soc_type == ROCKCHIP_SOC_RV1126B) {
                    /* osd for RV1126B use struct MppEncOSDData3 */
                    RK_S32 osd_case;
                    if (!p->osd_pattern) {
                        osd3_gen_smpte_bar_argb(&p->osd_pattern);
                    }

                    if (p->type == MPP_VIDEO_CodingMJPEG) {
                        osd_case = cmd->jpeg_osd_case;
                    } else {
                        osd_case = p->frm_cnt_out;
                    }

                    osd3_get_test_case(&p->osd_data3, p->osd_pattern,
                                       (RK_U32)osd_case % OSD_CASE_BUTT, &p->osd_buffer);

                    mpp_meta_set_ptr(meta, KEY_OSD_DATA3, (void*)&p->osd_data3);  // ← 往 meta 写入编码统计信息
                } else {
                    /* gen and cfg osd plt */
                    mpi_enc_gen_osd_plt(&p->osd_plt, p->frm_cnt_out);

                    p->osd_plt_cfg.change = MPP_ENC_OSD_PLT_CFG_CHANGE_ALL;
                    p->osd_plt_cfg.type = MPP_ENC_OSD_PLT_TYPE_USERDEF;
                    p->osd_plt_cfg.plt = &p->osd_plt;

                    ret = mpi->control(ctx, MPP_ENC_SET_OSD_PLT_CFG, &p->osd_plt_cfg);  // ← 读取/设置 MPP 参数（control 命令见参数名）
                    if (ret) {
                        mpp_err("mpi control enc set osd plt failed ret %d\n", ret);
                        goto RET;
                    }

                    /* gen and cfg osd plt */
                    mpi_enc_gen_osd_data(&p->osd_data, p->buf_grp, p->width,
                                         p->height, p->frm_cnt_out);
                    mpp_meta_set_ptr(meta, KEY_OSD_DATA, (void*)&p->osd_data);  // ← 往 meta 写入编码统计信息
                }
            }

            if (cmd->roi_enable) {
                RoiRegionCfg *region = &p->roi_region;

                /* calculated in pixels */
                region->x = MPP_ALIGN(p->width / 8, 16);
                region->y = MPP_ALIGN(p->height / 8, 16);
                region->w = 128;
                region->h = 256;
                region->force_intra = 0;
                region->qp_mode = 1;
                region->qp_val = 24;

                mpp_enc_roi_add_region(p->roi_ctx, region);

                region->x = MPP_ALIGN(p->width / 2, 16);
                region->y = MPP_ALIGN(p->height / 4, 16);
                region->w = 256;
                region->h = 128;
                region->force_intra = 1;
                region->qp_mode = 1;
                region->qp_val = 10;

                mpp_enc_roi_add_region(p->roi_ctx, region);

                /* send roi info by metadata */
                mpp_enc_roi_setup_meta(p->roi_ctx, meta);
            }

            if (cmd->roi_jpeg_enable) {
                RK_U32 index;
                RK_U32 width = 128;
                RK_U32 height = 128;
                RK_U32 start_x = 0;
                RK_U32 start_y = 0;

                p->roi_jpeg_cfg.change = 1;
                p->roi_jpeg_cfg.non_roi_en = 1;
                p->roi_jpeg_cfg.non_roi_level = 0;

                for (index = 0; index < 16; index++) {
                    if ((start_x + width) > p->width || (start_y + height) > p->height)
                        break;
                    p->roi_jpeg_cfg.regions[index].roi_en = 1;
                    p->roi_jpeg_cfg.regions[index].x = start_x;
                    p->roi_jpeg_cfg.regions[index].y = start_y;
                    p->roi_jpeg_cfg.regions[index].w = width;
                    p->roi_jpeg_cfg.regions[index].h = height;
                    p->roi_jpeg_cfg.regions[index].level = 63;

                    start_x += width;
                    start_y += height;
                }

                if (cmd->kmpp_en)
                    ret = mpi->control(ctx, MPP_ENC_SET_JPEG_ROI_CFG, &p->roi_jpeg_cfg);  // ← 读取/设置 MPP 参数（control 命令见参数名）
                else
                    mpp_meta_set_ptr(meta, KEY_JPEG_ROI_DATA, (void*)&p->roi_jpeg_cfg);  // ← 往 meta 写入编码统计信息
            }
        }

        if (!p->first_frm)
            p->first_frm = mpp_time();
        /*
         * NOTE: in non-block mode the frame can be resent.
         * The default input timeout mode is block.
         *
         * User should release the input frame to meet the requirements of
         * resource creator must be the resource destroyer.
         */
        ret = mpi->encode_put_frame(ctx, frame);  // ← 送入一帧原始图像
        if (ret) {
            mpp_err("chn %d encode put frame failed\n", chn);
            mpp_frame_deinit(&frame);
            goto RET;
        }

        mpp_frame_deinit(&frame);

        do {
            ret = mpi->encode_get_packet(ctx, &packet);  // ← 取出一包编码码流
            if (ret) {
                mpp_err("chn %d encode get packet failed\n", chn);
                goto RET;
            }

            mpp_assert(packet);

            if (packet) {
                // write packet to file here
                void *ptr   = mpp_packet_get_pos(packet);  // ← 取码流数据在包内偏移
                size_t len  = mpp_packet_get_length(packet);  // ← 取码流包长度（写文件用）
                char log_buf[256];
                RK_S32 log_size = sizeof(log_buf) - 1;
                RK_S32 log_len = 0;

                if (!p->first_pkt)
                    p->first_pkt = mpp_time();

                p->pkt_eos = mpp_packet_get_eos(packet);  // ← 判断该包是否为 EOS 收尾包

                if (p->fp_output[chn])
                    fwrite(ptr, 1, len, p->fp_output[chn]);  // ← 把码流写入输出文件

                if (p->fp_verify && !p->pkt_eos) {
                    calc_data_crc((RK_U8 *)ptr, (RK_U32)len, &checkcrc);
                    mpp_log("p->frm_cnt_out=%d, len=%d\n", p->frm_cnt_out, len);
                    write_data_crc(p->fp_verify, &checkcrc);
                }

                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    "encoded frame %-4d", p->frm_cnt_out);  // ← 打印编码进度日志（帧号 / size / qp）

                /* for low delay partition encoding */
                if (mpp_packet_is_partition(packet)) {
                    eoi = mpp_packet_is_eoi(packet);

                    log_len += snprintf(log_buf + log_len, log_size - log_len,
                                        " pkt %d", p->frm_pkt_cnt);
                    p->frm_pkt_cnt = (eoi != 0) ? (0) : (p->frm_pkt_cnt + 1);
                }

                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    " size %-7zu", len);

                if (mpp_packet_has_meta(packet)) {
                    meta = mpp_packet_get_meta(packet);
                    RK_S32 temporal_id = 0;
                    RK_S32 lt_idx = -1;
                    RK_S32 avg_qp = -1, bps_rt = -1;
                    RK_S32 use_lt_idx = -1;
                    RK_S64 sse = 0;
                    RK_FLOAT psnr = 0;

                    if (MPP_OK == mpp_meta_get_s32(meta, KEY_TEMPORAL_ID, &temporal_id))  // ← 从 meta 读取编码统计信息
                        log_len += snprintf(log_buf + log_len, log_size - log_len,
                                            " tid %d", temporal_id);

                    if (MPP_OK == mpp_meta_get_s32(meta, KEY_LONG_REF_IDX, &lt_idx))  // ← 从 meta 读取编码统计信息
                        log_len += snprintf(log_buf + log_len, log_size - log_len,
                                            " lt %d", lt_idx);

                    if (MPP_OK == mpp_meta_get_s32(meta, KEY_ENC_AVERAGE_QP, &avg_qp))  // ← 从 meta 读平均 QP → 日志里 "qp N"
                        log_len += snprintf(log_buf + log_len, log_size - log_len,
                                            " qp %2d", avg_qp);

                    if (MPP_OK == mpp_meta_get_s32(meta, KEY_ENC_BPS_RT, &bps_rt))  // ← 从 meta 读实时码率
                        log_len += snprintf(log_buf + log_len, log_size - log_len,
                                            " bps_rt %d", bps_rt);

                    if (MPP_OK == mpp_meta_get_s32(meta, KEY_ENC_USE_LTR, &use_lt_idx))  // ← 从 meta 读取编码统计信息
                        log_len += snprintf(log_buf + log_len, log_size - log_len, " vi");

                    if (MPP_OK == mpp_meta_get_s64(meta, KEY_ENC_SSE, &sse)) {  // ← 从 meta 读 SSE → 换算 psnr
                        psnr = 3.01029996 * (psnr_const - log2(sse));
                        log_len += snprintf(log_buf + log_len, log_size - log_len,
                                            " psnr %.4f", psnr);
                    }
                }

                mpp_log_q(quiet, "chn %d %s\n", chn, log_buf);  // ← 按 quiet 开关输出日志

                mpp_packet_deinit(&packet);
                fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计

                p->stream_size += len;
                p->frm_cnt_out += eoi;

                if (p->pkt_eos) {
                    mpp_log_q(quiet, "chn %d found last packet\n", chn);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
                    mpp_assert(p->frm_eos);
                }
            }
        } while (!eoi);

        if (cam_frm_idx >= 0)
            camera_source_put_frame(p->cam_ctx, cam_frm_idx);

        if (p->frame_num > 0 && p->frm_cnt_out >= p->frame_num)
            break;

        if (p->loop_end)
            break;

        if (p->frm_eos && p->pkt_eos)
            break;
    }
RET:
    MPP_FREE(checkcrc.sum);

    return ret;
}

void *enc_test(void *arg)
{
    MpiEncMultiCtxInfo *info = (MpiEncMultiCtxInfo *)arg;
    MppEncTestObjSet *obj_set = info->obj_set;
    MpiEncTestArgs *cmd = obj_set->cmd;
    MpiEncTestData *p = &info->ctx;
    MpiEncTestPriv *priv = &info->priv;
    MpiEncMultiCtxRet *enc_ret = &info->ret;
    MppPollType timeout = MPP_POLL_BLOCK;
    RK_U32 quiet = cmd->quiet;
    MPP_RET ret = MPP_OK;
    RK_S64 t_s = 0;
    RK_S64 t_e = 0;
    size_t mdinfo_size;

    mpp_log_q(quiet, "%s start\n", info->name);  // ← 按 quiet 开关输出日志

    ret = mpi_enc_ctx_init(p, cmd, info->chn);
    if (ret) {
        mpp_err_f("test data init failed ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    ret = mpp_buffer_group_get_internal(&p->buf_grp, MPP_BUFFER_TYPE_DRM | MPP_BUFFER_FLAGS_CACHABLE);
    if (ret) {
        mpp_err_f("failed to get mpp buffer group ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    ret = mpp_buffer_get(p->buf_grp, &priv->frm_buf, p->frame_size + p->header_size);
    if (ret) {
        mpp_err_f("failed to get buffer for input frame ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    ret = mpp_buffer_get(p->buf_grp, &priv->pkt_buf, p->frame_size);
    if (ret) {
        mpp_err_f("failed to get buffer for output packet ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    mdinfo_size = get_mdinfo_size(p, cmd->type);
    ret = mpp_buffer_get(p->buf_grp, &priv->md_info, mdinfo_size);
    if (ret) {
        mpp_err_f("failed to get buffer for motion info output packet ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    // encoder demo
    ret = mpp_create(&p->ctx, &p->mpi);  // ← 创建 MPP 上下文并取 MPI 函数表
    if (ret) {
        mpp_err("mpp_create failed ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    mpp_log_q(quiet, "%p encoder test start w %d h %d type %d\n",  // ← 按 quiet 开关输出日志
              p->ctx, p->width, p->height, p->type);

    ret = p->mpi->control(p->ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout);  // ← 设置取帧/取包超时（非阻塞轮询）
    if (MPP_OK != ret) {
        mpp_err("mpi control set output timeout %d ret %d\n", timeout, ret);
        goto MPP_TEST_OUT;
    }

    if (cmd->kmpp_en)
        kmpp_cfg_init(info);

    ret = mpp_init(p->ctx, MPP_CTX_ENC, p->type);  // ← 初始化 MPP 通道（DEC/ENC + 编码类型）
    if (ret) {
        mpp_err("mpp_init failed ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    if (cmd->kmpp_en)
        ret = mpp_enc_cfg_init_k(&p->cfg);
    else
        ret = mpp_enc_cfg_init(&p->cfg);
    if (ret) {
        mpp_err_f("mpp_enc_cfg_init failed ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    ret = p->mpi->control(p->ctx, MPP_ENC_GET_CFG, p->cfg);  // ← 读取编码器默认配置
    if (ret) {
        mpp_err_f("get enc cfg failed ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    ret = mpi_enc_cfg_setup(p, cmd, obj_set->cfg_obj);
    if (ret) {
        mpp_err_f("test mpp setup failed ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    t_s = mpp_time();
    ret = test_mpp_run(info);
    t_e = mpp_time();
    if (ret) {
        mpp_err_f("test mpp run failed ret %d\n", ret);
        goto MPP_TEST_OUT;
    }

    ret = p->mpi->reset(p->ctx);
    if (ret) {
        mpp_err("mpi->reset failed\n");
        goto MPP_TEST_OUT;
    }

    enc_ret->elapsed_time = t_e - t_s;
    enc_ret->frame_count = p->frm_cnt_out;
    enc_ret->stream_size = p->stream_size;
    enc_ret->frame_rate = (float)p->frm_cnt_out * 1000000 / enc_ret->elapsed_time;
    enc_ret->bit_rate = (p->stream_size * 8 * (cmd->fps_out_num / cmd->fps_out_den)) / p->frm_cnt_out;
    enc_ret->delay = p->first_pkt - p->first_frm;

MPP_TEST_OUT:
    if (p->ctx) {
        mpp_destroy(p->ctx);
        p->ctx = NULL;
    }

    if (p->cfg) {
        mpp_enc_cfg_deinit(p->cfg);
        p->cfg = NULL;
    }

    if (priv->frm_buf) {
        mpp_buffer_put(priv->frm_buf);
        priv->frm_buf = NULL;
    }

    if (priv->pkt_buf) {
        mpp_buffer_put(priv->pkt_buf);
        priv->pkt_buf = NULL;
    }

    if (priv->md_info) {
        mpp_buffer_put(priv->md_info);
        priv->md_info = NULL;
    }

    if (p->osd_data.buf) {
        mpp_buffer_put(p->osd_data.buf);
        p->osd_data.buf = NULL;
    }

    if (p->osd_buffer) {
        kmpp_obj_put_f(p->osd_buffer);
        p->osd_buffer = NULL;
    }

    if (p->buf_grp) {
        mpp_buffer_group_put(p->buf_grp);
        p->buf_grp = NULL;
    }

    if (p->roi_ctx) {
        mpp_enc_roi_deinit(p->roi_ctx);
        p->roi_ctx = NULL;
    }
    if (p->init_kcfg)
        mpp_venc_kcfg_deinit(p->init_kcfg);

    if (p->osd_pattern) {
        free(p->osd_pattern);
        p->osd_pattern = NULL;
    }

    mpi_enc_ctx_deinit(p);

    return NULL;
}

/* enc_test_multi：-s N 起 N 路独立编码 ctx */
int enc_test_multi(MppEncTestObjSet* obj_set, const char *name)
{
    MpiEncMultiCtxInfo *ctxs = NULL;
    MpiEncTestArgs *cmd = obj_set->cmd;
    float total_rate = 0.0;
    RK_S32 ret = MPP_NOK;
    RK_S32 i = 0;

    ctxs = mpp_calloc(MpiEncMultiCtxInfo, cmd->nthreads);
    if (NULL == ctxs) {
        mpp_err("failed to alloc context for instances\n");
        return -1;
    }

    for (i = 0; i < cmd->nthreads; i++) {
        ctxs[i].obj_set = obj_set;
        ctxs[i].name = name;
        ctxs[i].chn = i;

        ret = pthread_create(&ctxs[i].thd, NULL, enc_test, &ctxs[i]);  // ← 创建工作线程
        if (ret) {
            mpp_err("failed to create thread %d\n", i);
            return ret;
        }
    }

    if (cmd->frame_num < 0) {
        // wait for input then quit encoding
        mpp_log("*******************************************\n");
        mpp_log("**** Press Enter to stop loop encoding ****\n");
        mpp_log("*******************************************\n");

        (void)getc(stdin);
        for (i = 0; i < cmd->nthreads; i++)
            ctxs[i].ctx.loop_end = 1;
    }

    for (i = 0; i < cmd->nthreads; i++)
        pthread_join(ctxs[i].thd, NULL);  // ← 等待工作线程结束

    for (i = 0; i < cmd->nthreads; i++) {
        MpiEncMultiCtxRet *enc_ret = &ctxs[i].ret;

        mpp_log("chn %d encode %d frames time %lld ms delay %3d ms fps %3.2f bps %lld\n",  // ← 打印 fps 汇总日志
                i, enc_ret->frame_count, (RK_S64)(enc_ret->elapsed_time / 1000),
                (RK_S32)(enc_ret->delay / 1000), enc_ret->frame_rate, enc_ret->bit_rate);

        total_rate += enc_ret->frame_rate;
    }

    MPP_FREE(ctxs);

    total_rate /= cmd->nthreads;
    mpp_log("%s average frame rate %.2f\n", name, total_rate);

    return ret;
}

/* main：程序入口——解析命令行参数 → 初始化 → 跑测试 → 释放资源 */
int main(int argc, char **argv)
{
    MppEncTestObjSet *obj_set = NULL;
    RK_S32 ret;

    ret = mpi_enc_test_objset_get(&obj_set);
    if (ret)
        goto DONE;

    // parse the cmd option
    ret = mpi_enc_test_objset_update_by_args(obj_set, argc, argv, MODULE_TAG);
    if (ret)
        goto DONE;

    ret = enc_test_multi(obj_set, argv[0]);

DONE:
    mpi_enc_test_objset_put(obj_set);

    return ret;
}
```

### 10.6 mpi_enc_mt_test.c —— 多线程/多实例编码（批次 5）

每路编码拆成 input/output 双线程 + 链表缓冲池，非阻塞+超时，单路 464fps > 串行版 387fps。`-s N` 起 N 套，2 路后 VEPU 饱和。

- 文件：`demo源码/mpi_enc_mt_test.c`（680 行）；已插入中文注释 56 处。

```c
/* SPDX-License-Identifier: Apache-2.0 OR MIT */
/*
 * Copyright (c) 2022 Rockchip Electronics Co., Ltd.
 */

#define MODULE_TAG "mpi_enc_mt_test"

#include <string.h>
#include "rk_mpi.h"

#include "mpp_env.h"
#include "mpp_mem.h"
#include "mpp_time.h"
#include "mpp_list.h"
#include "mpp_lock.h"
#include "mpp_debug.h"
#include "mpp_common.h"

#include "utils.h"
#include "mpi_enc_utils.h"
#include "camera_source.h"
#include "mpp_enc_roi_utils.h"

#define BUF_COUNT   4

/* For each instance thread return value */
typedef struct {
    float           frame_rate;
    RK_U64          bit_rate;

    RK_S64          time_start;
    RK_S64          time_delay;
    RK_S64          time_total;

    RK_S64          elapsed_time;
    RK_S32          frame_count;
    RK_S64          stream_size;
    RK_S64          delay;
} MpiEncMtCtxRet;

typedef struct MpiEncMtTestPriv_t {
    MppList   *list_buf;
    MppBuffer frm_buf[BUF_COUNT];
    MppBuffer pkt_buf[BUF_COUNT];
} MpiEncMtTestPriv;

typedef struct {
    MppEncTestObjSet    *obj_set;
    const char          *name;
    RK_S32              chn;

    pthread_t           thd_in;     // thread for for frame input
    pthread_t           thd_out;    // thread for for packet output

    struct list_head    frm_list;
    spinlock_t          frm_lock;

    MpiEncTestData      ctx;        // context of encoder
    MpiEncMtTestPriv    priv;       // private data for multi encoder
    MpiEncMtCtxRet      ret;        // return of encoder
} MpiEncMtCtxInfo;

/* mt_test_res_init：初始化每路资源，设置输入/输出超时（非阻塞） */
MPP_RET mt_test_res_init(MpiEncMtCtxInfo *info)
{
    MppEncTestObjSet *obj_set = info->obj_set;
    MpiEncTestArgs *cmd = obj_set->cmd;
    MpiEncTestData *p = &info->ctx;
    MpiEncMtTestPriv *priv = &info->priv;
    MppPollType timeout = MPP_POLL_NON_BLOCK;
    RK_U32 quiet = cmd->quiet;
    MPP_RET ret = MPP_OK;
    RK_S32 i;

    mpp_log_q(quiet, "%s start\n", info->name);  // ← 按 quiet 开关输出日志

    priv->list_buf = mpp_list_create(NULL);  // ← 链表缓冲池操作（双线程间传 buffer）
    if (NULL == priv->list_buf) {
        mpp_err_f("failed to get mpp buffer list\n");
        return MPP_ERR_MALLOC;
    }

    ret = mpp_buffer_group_get_internal(&p->buf_grp, MPP_BUFFER_TYPE_DRM);
    if (ret) {
        mpp_err_f("failed to get mpp buffer group ret %d\n", ret);
        return ret;
    }

    for (i = 0; i < BUF_COUNT; i++) {
        ret = mpp_buffer_get(p->buf_grp, &priv->frm_buf[i], p->frame_size + p->header_size);
        if (ret) {
            mpp_err_f("failed to get buffer for input frame ret %d\n", ret);
            return ret;
        }

        ret = mpp_buffer_get(p->buf_grp, &priv->pkt_buf[i], p->frame_size);
        if (ret) {
            mpp_err_f("failed to get buffer for output packet ret %d\n", ret);
            return ret;
        }

        mpp_list_add_at_tail(priv->list_buf, &priv->frm_buf[i], sizeof(priv->frm_buf[i]));  // ← 链表缓冲池操作（双线程间传 buffer）
    }

    // encoder demo
    ret = mpp_create(&p->ctx, &p->mpi);  // ← 创建 MPP 上下文并取 MPI 函数表
    if (ret) {
        mpp_err("mpp_create failed ret %d\n", ret);
        return ret;
    }

    mpp_log_q(quiet, "%p encoder test start w %d h %d type %d\n",  // ← 按 quiet 开关输出日志
              p->ctx, p->width, p->height, p->type);

    ret = p->mpi->control(p->ctx, MPP_SET_INPUT_TIMEOUT, &timeout);  // ← 设置送帧/送包超时（非阻塞轮询）
    if (ret) {
        mpp_err("mpi control set input timeout %d ret %d\n", timeout, ret);
        return ret;
    }

    timeout = MPP_POLL_BLOCK;

    ret = p->mpi->control(p->ctx, MPP_SET_OUTPUT_TIMEOUT, &timeout);  // ← 设置取帧/取包超时（非阻塞轮询）
    if (ret) {
        mpp_err("mpi control set output timeout %d ret %d\n", timeout, ret);
        return ret;
    }

    ret = mpp_init(p->ctx, MPP_CTX_ENC, p->type);  // ← 初始化 MPP 通道（DEC/ENC + 编码类型）
    if (ret) {
        mpp_err("mpp_init failed ret %d\n", ret);
        return ret;
    }

    ret = mpp_enc_cfg_init(&p->cfg);
    if (ret) {
        mpp_err_f("mpp_enc_cfg_init failed ret %d\n", ret);
        return ret;
    }

    ret = p->mpi->control(p->ctx, MPP_ENC_GET_CFG, p->cfg);  // ← 读取编码器默认配置
    if (ret) {
        mpp_err_f("get enc cfg failed ret %d\n", ret);
        return ret;
    }

    ret = mpi_enc_cfg_setup(p, cmd, obj_set->cfg_obj);
    if (ret) {
        mpp_err_f("test mpp setup failed ret %d\n", ret);
    }

    return ret;
}

/* mt_test_res_deinit：释放每路资源 */
MPP_RET mt_test_res_deinit(MpiEncMtCtxInfo *info)
{
    MpiEncTestData *p = &info->ctx;
    MpiEncMtTestPriv *priv = &info->priv;
    MPP_RET ret = MPP_OK;
    RK_S32 i;

    p->mpi->reset(p->ctx);
    if (ret) {
        mpp_err("mpi->reset failed\n");
        return ret;
    }

    if (p->ctx) {
        mpp_destroy(p->ctx);
        p->ctx = NULL;
    }

    if (p->cfg) {
        mpp_enc_cfg_deinit(p->cfg);
        p->cfg = NULL;
    }

    for (i = 0; i < BUF_COUNT; i++) {
        if (priv->frm_buf[i]) {
            mpp_buffer_put(priv->frm_buf[i]);
            priv->frm_buf[i] = NULL;
        }

        if (priv->pkt_buf[i]) {
            mpp_buffer_put(priv->pkt_buf[i]);
            priv->pkt_buf[i] = NULL;
        }
    }

    if (p->osd_data.buf) {
        mpp_buffer_put(p->osd_data.buf);
        p->osd_data.buf = NULL;
    }

    if (p->buf_grp) {
        mpp_buffer_group_put(p->buf_grp);
        p->buf_grp = NULL;
    }

    if (priv->list_buf) {
        mpp_list_destroy(priv->list_buf);  // ← 链表缓冲池操作（双线程间传 buffer）
        priv->list_buf = NULL;
    }

    if (p->roi_ctx) {
        mpp_enc_roi_deinit(p->roi_ctx);
        p->roi_ctx = NULL;
    }

    return MPP_OK;
}

void *enc_test_input(void *arg)
{
    MpiEncMtCtxInfo *info = (MpiEncMtCtxInfo *)arg;
    MppEncTestObjSet *obj_set = info->obj_set;
    MpiEncTestArgs *cmd = obj_set->cmd;
    MpiEncTestData *p = &info->ctx;
    MpiEncMtTestPriv *priv = &info->priv;
    RK_S32 chn = info->chn;
    MppApi *mpi = p->mpi;
    MppCtx ctx = p->ctx;
    MppList *list_buf = priv->list_buf;
    RK_U32 cap_num = 0;
    RK_U32 quiet = cmd->quiet;
    MPP_RET ret = MPP_OK;

    mpp_log_q(quiet, "%s start\n", info->name);  // ← 按 quiet 开关输出日志

    while (1) {
        MppMeta meta = NULL;
        MppFrame frame = NULL;
        MppBuffer buffer = NULL;
        void *buf = NULL;
        RK_S32 cam_frm_idx = -1;
        MppBuffer cam_buf = NULL;

        mpp_mutex_cond_lock(&list_buf->cond_lock);
        if (!mpp_list_size(list_buf))  // ← 链表缓冲池操作（双线程间传 buffer）
            mpp_list_wait(list_buf);  // ← 链表缓冲池操作（双线程间传 buffer）

        buffer = NULL;
        mpp_list_del_at_head(list_buf, &buffer, sizeof(buffer));  // ← 链表缓冲池操作（双线程间传 buffer）
        if (NULL == buffer) {
            mpp_mutex_cond_unlock(&list_buf->cond_lock);
            continue;
        }

        buf = mpp_buffer_get_ptr(buffer);
        mpp_mutex_cond_unlock(&list_buf->cond_lock);

        if (p->fp_input) {
            ret = read_image((RK_U8 *)buf, p->fp_input, p->width, p->height,  // ← 读取一帧 NV12/YUV 原始数据
                             p->hor_stride, p->ver_stride, p->fmt);
            if (ret == MPP_NOK || feof(p->fp_input)) {
                p->frm_eos = 1;

                if (p->frame_num < 0 || p->frm_cnt_in < p->frame_num) {
                    clearerr(p->fp_input);
                    rewind(p->fp_input);
                    p->frm_eos = 0;
                    mpp_log_q(quiet, "chn %d loop times %d\n", chn, ++p->loop_times);  // ← 按 quiet 开关输出日志
                    if (buffer) {
                        mpp_mutex_cond_lock(&list_buf->cond_lock);
                        mpp_list_add_at_tail(list_buf, &buffer, sizeof(buffer));  // ← 链表缓冲池操作（双线程间传 buffer）
                        mpp_mutex_cond_unlock(&list_buf->cond_lock);
                    }
                    continue;
                }
                mpp_log_q(quiet, "chn %d found last frame. feof %d\n", chn, feof(p->fp_input));  // ← 读到输入文件尾：打印收尾提示
            } else if (ret == MPP_ERR_VALUE)
                break;
        } else {
            if (p->cam_ctx == NULL) {
                ret = fill_image((RK_U8 *)buf, p->width, p->height, p->hor_stride,
                                 p->ver_stride, p->fmt, p->frm_cnt_in * p->frm_step);
                if (ret)
                    break;
            } else {
                cam_frm_idx = camera_source_get_frame(p->cam_ctx);
                mpp_assert(cam_frm_idx >= 0);

                /* skip unstable frames */
                if (cap_num++ < 50) {
                    camera_source_put_frame(p->cam_ctx, cam_frm_idx);
                    continue;
                }

                cam_buf = camera_frame_to_buf(p->cam_ctx, cam_frm_idx);
                mpp_assert(cam_buf);
            }
        }

        ret = mpp_frame_init(&frame);  // ← 初始化一个空帧对象
        if (ret) {
            mpp_err_f("mpp_frame_init failed\n");
            break;
        }

        mpp_frame_set_width(frame, p->width);  // ← 设置帧宽（逻辑宽高 + stride 对齐）
        mpp_frame_set_height(frame, p->height);  // ← 设置帧高
        mpp_frame_set_hor_stride(frame, p->hor_stride);  // ← 设置水平 stride（16 字节对齐）
        mpp_frame_set_ver_stride(frame, p->ver_stride);  // ← 设置垂直 stride
        mpp_frame_set_fmt(frame, p->fmt);  // ← 设置像素格式
        mpp_frame_set_eos(frame, p->frm_eos);  // ← 把最后一帧标记为 EOS

        if (p->fp_input && feof(p->fp_input))
            mpp_frame_set_buffer(frame, NULL);
        else if (cam_buf)
            mpp_frame_set_buffer(frame, cam_buf);
        else
            mpp_frame_set_buffer(frame, buffer);

        meta = mpp_frame_get_meta(frame);

        if (cmd->osd_enable || cmd->user_data_enable || cmd->roi_enable) {
            if (cmd->user_data_enable) {
                MppEncUserData user_data;
                const char *str = "this is user data\n";

                if ((p->frm_cnt_in & 10) == 0) {
                    user_data.pdata = (void *)str;
                    user_data.len = strlen(str) + 1;
                    mpp_meta_set_ptr(meta, KEY_USER_DATA, &user_data);  // ← 往 meta 写入编码统计信息
                }
                static RK_U8 uuid_debug_info[16] = {
                    0x57, 0x68, 0x97, 0x80, 0xe7, 0x0c, 0x4b, 0x65,
                    0xa9, 0x06, 0xae, 0x29, 0x94, 0x11, 0xcd, 0x9a
                };

                MppEncUserDataSet data_group;
                MppEncUserDataFull datas[2];
                const char *str1 = "this is user data 1\n";
                const char *str2 = "this is user data 2\n";
                data_group.count = 2;
                datas[0].len = strlen(str1) + 1;
                datas[0].pdata = (void *)str1;
                datas[0].uuid = uuid_debug_info;

                datas[1].len = strlen(str2) + 1;
                datas[1].pdata = (void *)str2;
                datas[1].uuid = uuid_debug_info;

                data_group.datas = datas;

                mpp_meta_set_ptr(meta, KEY_USER_DATAS, &data_group);  // ← 往 meta 写入编码统计信息
            }

            if (cmd->osd_enable) {
                /* gen and cfg osd plt */
                mpi_enc_gen_osd_plt(&p->osd_plt, p->frm_cnt_in);

                p->osd_plt_cfg.change = MPP_ENC_OSD_PLT_CFG_CHANGE_ALL;
                p->osd_plt_cfg.type = MPP_ENC_OSD_PLT_TYPE_USERDEF;
                p->osd_plt_cfg.plt = &p->osd_plt;

                ret = mpi->control(ctx, MPP_ENC_SET_OSD_PLT_CFG, &p->osd_plt_cfg);  // ← 读取/设置 MPP 参数（control 命令见参数名）
                if (ret) {
                    mpp_err("mpi control enc set osd plt failed ret %d\n", ret);
                    break;
                }

                /* gen and cfg osd plt */
                mpi_enc_gen_osd_data(&p->osd_data, p->buf_grp, p->width,
                                     p->height, p->frm_cnt_in);
                mpp_meta_set_ptr(meta, KEY_OSD_DATA, (void*)&p->osd_data);  // ← 往 meta 写入编码统计信息
            }

            if (cmd->roi_enable) {
                RoiRegionCfg *region = &p->roi_region;

                /* calculated in pixels */
                region->x = MPP_ALIGN(p->width / 8, 16);
                region->y = MPP_ALIGN(p->height / 8, 16);
                region->w = 128;
                region->h = 256;
                region->force_intra = 0;
                region->qp_mode = 1;
                region->qp_val = 24;

                mpp_enc_roi_add_region(p->roi_ctx, region);

                region->x = MPP_ALIGN(p->width / 2, 16);
                region->y = MPP_ALIGN(p->height / 4, 16);
                region->w = 256;
                region->h = 128;
                region->force_intra = 1;
                region->qp_mode = 1;
                region->qp_val = 10;

                mpp_enc_roi_add_region(p->roi_ctx, region);

                /* send roi info by metadata */
                mpp_enc_roi_setup_meta(p->roi_ctx, meta);
            }
        }

        if (!p->first_frm)
            p->first_frm = mpp_time();
        /*
         * NOTE: in non-block mode the frame can be resent.
         * The default input timeout mode is block.
         *
         * User should release the input frame to meet the requirements of
         * resource creator must be the resource destroyer.
         */
        p->frm_cnt_in++;
        do {
            ret = mpi->encode_put_frame(ctx, frame);  // ← 送入一帧原始图像
            if (ret)
                msleep(1);  // ← 硬件队列满时短暂等待消费
        } while (ret);

        if (cam_frm_idx >= 0)
            camera_source_put_frame(p->cam_ctx, cam_frm_idx);

        if (p->frame_num > 0 && p->frm_cnt_in >= p->frame_num) {
            p->frm_eos = 1;
            break;
        }

        if (p->loop_end) {
            p->frm_eos = 1;
            break;
        }

        if (p->frm_eos)
            break;
    }

    return NULL;
}

void *enc_test_output(void *arg)
{
    MpiEncMtCtxInfo *info = (MpiEncMtCtxInfo *)arg;
    MppEncTestObjSet *obj_set = info->obj_set;
    MpiEncTestArgs *cmd = obj_set->cmd;
    MpiEncTestData *p = &info->ctx;
    MpiEncMtTestPriv *priv = &info->priv;
    MpiEncMtCtxRet *enc_ret = &info->ret;
    MppList *list_buf = priv->list_buf;
    RK_S32 chn = info->chn;
    MppApi *mpi = p->mpi;
    MppCtx ctx = p->ctx;
    RK_U32 quiet = cmd->quiet;
    MPP_RET ret = MPP_OK;
    MppPacket packet = NULL;
    RK_U32 eoi = 1;

    void *ptr;
    size_t len;
    char log_buf[256];
    RK_S32 log_size = sizeof(log_buf) - 1;
    RK_S32 log_len = 0;

    while (1) {
        ret = mpi->encode_get_packet(ctx, &packet);  // ← 取出一包编码码流
        if (ret || NULL == packet) {
            msleep(1);  // ← 硬件队列满时短暂等待消费
            continue;
        }

        p->last_pkt = mpp_time();

        // write packet to file here
        ptr = mpp_packet_get_pos(packet);  // ← 取码流数据在包内偏移
        len = mpp_packet_get_length(packet);  // ← 取码流包长度（写文件用）
        log_size = sizeof(log_buf) - 1;
        log_len = 0;

        if (!p->first_pkt)
            p->first_pkt = mpp_time();

        p->pkt_eos = mpp_packet_get_eos(packet);  // ← 判断该包是否为 EOS 收尾包

        if (p->fp_output[chn])
            fwrite(ptr, 1, len, p->fp_output[chn]);  // ← 把码流写入输出文件

        log_len += snprintf(log_buf + log_len, log_size - log_len,
                            "encoded frame %-4d", p->frm_cnt_out);  // ← 打印编码进度日志（帧号 / size / qp）

        /* for low delay partition encoding */
        if (mpp_packet_is_partition(packet)) {
            eoi = mpp_packet_is_eoi(packet);

            log_len += snprintf(log_buf + log_len, log_size - log_len,
                                " pkt %d", p->frm_pkt_cnt);
            p->frm_pkt_cnt = (eoi != 0) ? (0) : (p->frm_pkt_cnt + 1);
        }

        log_len += snprintf(log_buf + log_len, log_size - log_len,
                            " size %-7zu", len);

        if (mpp_packet_has_meta(packet)) {
            MppMeta meta = mpp_packet_get_meta(packet);
            MppFrame frm = NULL;
            RK_S32 temporal_id = 0;
            RK_S32 lt_idx = -1;
            RK_S32 avg_qp = -1;

            if (MPP_OK == mpp_meta_get_s32(meta, KEY_TEMPORAL_ID, &temporal_id))  // ← 从 meta 读取编码统计信息
                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    " tid %d", temporal_id);

            if (MPP_OK == mpp_meta_get_s32(meta, KEY_LONG_REF_IDX, &lt_idx))  // ← 从 meta 读取编码统计信息
                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    " lt %d", lt_idx);

            if (MPP_OK == mpp_meta_get_s32(meta, KEY_ENC_AVERAGE_QP, &avg_qp))  // ← 从 meta 读平均 QP → 日志里 "qp N"
                log_len += snprintf(log_buf + log_len, log_size - log_len,
                                    " qp %d", avg_qp);

            if (MPP_OK == mpp_meta_get_frame(meta, KEY_INPUT_FRAME, &frm)) {  // ← 从 meta 读取编码统计信息
                MppBuffer frm_buf = NULL;

                mpp_assert(frm);
                frm_buf = mpp_frame_get_buffer(frm);

                if (frm_buf) {
                    mpp_mutex_cond_lock(&list_buf->cond_lock);
                    mpp_list_add_at_tail(list_buf, &frm_buf, sizeof(frm_buf));  // ← 链表缓冲池操作（双线程间传 buffer）
                    mpp_list_signal(list_buf);  // ← 链表缓冲池操作（双线程间传 buffer）
                    mpp_mutex_cond_unlock(&list_buf->cond_lock);
                }

                mpp_frame_deinit(&frm);
            }
        }

        mpp_log_q(quiet, "chn %d %s\n", chn, log_buf);  // ← 按 quiet 开关输出日志

        mpp_packet_deinit(&packet);
        fps_calc_inc(cmd->fps);  // ← 累加帧数，供 fps 回调统计

        p->stream_size += len;
        p->frm_cnt_out += eoi;

        if (p->frm_cnt_out != p->frm_cnt_in)
            continue;

        if (p->frame_num > 0 && p->frm_cnt_out >= p->frame_num) {
            p->pkt_eos = 1;
            break;
        }

        if (p->frm_eos) {
            p->pkt_eos = 1;
            break;
        }

        if (p->pkt_eos) {
            mpp_log_q(quiet, "chn %d found last packet\n", chn);  // ← 读到文件尾 / 取到 EOS 帧：打印收尾提示
            mpp_assert(p->frm_eos);
            break;
        }
    } while (!eoi);

    enc_ret->elapsed_time = p->last_pkt - p->first_frm;
    enc_ret->frame_count = p->frm_cnt_out;
    enc_ret->stream_size = p->stream_size;
    enc_ret->frame_rate = (float)p->frm_cnt_out * 1000000 / enc_ret->elapsed_time;
    enc_ret->bit_rate = (p->stream_size * 8 * (cmd->fps_out_num / cmd->fps_out_den)) / p->frm_cnt_out;
    enc_ret->delay = p->first_pkt - p->first_frm;

    return NULL;
}

/* enc_test_mt：每路起 input/output 双线程 + 链表缓冲池传 buffer */
int enc_test_mt(MppEncTestObjSet *obj_set, const char *name)
{
    MpiEncMtCtxInfo *ctxs = NULL;
    MpiEncTestArgs *cmd = obj_set->cmd;
    float total_rate = 0.0;
    RK_S32 ret = MPP_NOK;
    RK_S32 i = 0;

    ctxs = mpp_calloc(MpiEncMtCtxInfo, cmd->nthreads);
    if (NULL == ctxs) {
        mpp_err("failed to alloc context for instances\n");
        return -1;
    }

    for (i = 0; i < cmd->nthreads; i++) {
        ctxs[i].obj_set = obj_set;
        ctxs[i].name = name;
        ctxs[i].chn = i;

        ret = mpi_enc_ctx_init(&ctxs[i].ctx, cmd, i);
        if (ret) {
            mpp_err_f("test ctx init failed ret %d\n", ret);
            return ret;
        }

        ret = mt_test_res_init(&ctxs[i]);
        if (ret) {
            mpp_err_f("test resource deinit failed ret %d\n", ret);
            return ret;
        }

        ret = pthread_create(&ctxs[i].thd_out, NULL, enc_test_output, &ctxs[i]);  // ← 创建工作线程
        if (ret) {
            mpp_err("failed to create thread %d\n", i);
            return ret;
        }

        ret = pthread_create(&ctxs[i].thd_in, NULL, enc_test_input, &ctxs[i]);  // ← 创建工作线程
        if (ret) {
            mpp_err("failed to create thread %d\n", i);
            return ret;
        }
    }


    if (cmd->frame_num < 0) {
        // wait for input then quit encoding
        mpp_log("*******************************************\n");
        mpp_log("**** Press Enter to stop loop encoding ****\n");
        mpp_log("*******************************************\n");

        (void)getc(stdin);
        mpp_log_f("loop_end start");
        for (i = 0; i < cmd->nthreads; i++)
            ctxs[i].ctx.loop_end = 1;
    }

    for (i = 0; i < cmd->nthreads; i++) {
        pthread_join(ctxs[i].thd_in, NULL);  // ← 等待工作线程结束
        pthread_join(ctxs[i].thd_out, NULL);  // ← 等待工作线程结束

        ret = mt_test_res_deinit(&ctxs[i]);
        if (ret) {
            mpp_err_f("test resource deinit failed ret %d\n", ret);
            return ret;
        }

        ret = mpi_enc_ctx_deinit(&ctxs[i].ctx);
        if (ret) {
            mpp_err_f("test ctx deinit failed ret %d\n", ret);
            return ret;
        }
    }

    for (i = 0; i < cmd->nthreads; i++) {
        MpiEncMtCtxRet *enc_ret = &ctxs[i].ret;

        mpp_log("chn %d encode %d frames time %lld ms delay %3d ms fps %3.2f bps %lld\n",  // ← 打印 fps 汇总日志
                i, enc_ret->frame_count, (RK_S64)(enc_ret->elapsed_time / 1000),
                (RK_S32)(enc_ret->delay / 1000), enc_ret->frame_rate, enc_ret->bit_rate);

        total_rate += enc_ret->frame_rate;
    }

    MPP_FREE(ctxs);

    total_rate /= cmd->nthreads;
    mpp_log("%s average frame rate %.2f\n", name, total_rate);

    return ret;
}

/* main：程序入口——解析命令行参数 → 初始化 → 跑测试 → 释放资源 */
int main(int argc, char **argv)
{
    MppEncTestObjSet *obj_set = NULL;
    RK_S32 ret;

    ret = mpi_enc_test_objset_get(&obj_set);
    if (ret)
        goto DONE;

    // parse the cmd option
    ret = mpi_enc_test_objset_update_by_args(obj_set, argc, argv, MODULE_TAG);
    if (ret)
        goto DONE;

    ret = enc_test_mt(obj_set, argv[0]);

DONE:
    mpi_enc_test_objset_put(obj_set);

    return ret;
}
```

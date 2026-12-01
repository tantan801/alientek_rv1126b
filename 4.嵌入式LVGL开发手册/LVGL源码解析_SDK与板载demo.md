# LVGL 源码解析 · SDK 移植层 + 板载 lv_demo

> **源码来源**：SSH 从 Ubuntu SDK `/home/alientek/atk_dlrv1126b_linux6.1_sdk/app/lvgl_demo/` 拉取，本地副本存于同目录 `lvgl源码\`（板级适配层 lvgl8/、主程序 lv_demo/、工具层 sys/、gallery/、CMakeLists.txt）。
> **对应在线文档**：概念部分见 `LVGL8.4在线文档_知识笔记.md`；本篇把文档概念落到 SDK 真实代码行号。
> **板载实测探查**（2026-12-01）：板子 `172.18.152.155` 上 `/usr/bin/lv_demo`（46968 字节，2026-04-25）、`/usr/lib/liblvgl.so`、`/etc/init.d/S10lv_demo`（默认 `lv_demo &` 但注释 "disabled by default"）。`strings` 显示板载二进制链接 `libdrm.so.2` + `libevdev.so.2`、含 `lv_demo_music`、`drm_disp_drv_init`，内嵌编译路径 `/home/alientek/rk/ATK-DLRV1126B/.../lvgl8/lv_port_disp.c`——**与当前 SDK 同源，跑的是 music demo，显示走 DRM，输入走 libevdev**。

---

## 目录

1. [整体架构与启动链路](#一整体架构与启动链路)
2. [编译系统：CMakeLists 开关体系](#二编译系统cmakelists-开关体系)
3. [板级适配层 lv_port_init.c](#三板级适配层-lv_port_initc—四行代码的总入口)
4. [显示移植 lv_port_disp.c（DRM）](#四显示移植-lv_port_dispc—drm-后端)
5. [输入移植 lv_port_indev.c + evdev.c](#五输入移植-lv_port_indevc--evdevc)
6. [主程序 lv_demo/main.c](#六主程序-lv_demomainc—板载可执行文件源码)
7. [工具层 sys/](#七工具层-sys)
8. [gallery demo 与官方 demos](#八gallery-demo-与官方-demos)
9. [与在线文档的对应关系](#九与在线文档的对应关系—关键差异)
10. [移植到自己项目的实操要点](#十移植到自己项目的实操要点)

---

## 一、整体架构与启动链路

一颗命令 `lv_demo` 敲下去，SDK 里的完整调用链：

```
 main()                          lv_demo/main.c:38
   ├─ signal(SIGINT, sigterm_handler)       :40   注册退出信号
   ├─ lv_port_init(0,0,0)                   :41   → 板级初始化总入口
   │    ├─ lv_init()                        lv_port_init.c:17   LVGL 内核初始化
   │    ├─ lv_port_disp_init(0,0,0)         :19   → 显示
   │    │    └─ drm_disp_drv_init(0,0,0)    lv_port_disp.c:37   DRM 后端初始化
   │    └─ lv_port_indev_init(0)            :20   → 输入
   │         ├─ evdev_init(disp->driver,0)  lv_port_indev.c:134 → 触摸(/dev/input/event*)
   │         └─ key_init()                  :144  按键输入
   ├─ lv_demo_music()                       main.c:48   拉起官方 music demo UI
   └─ while(!quit) { lv_task_handler(); usleep(100); }   :51-55  心跳循环
```

**核心结论**：板子能直接跑 `lv_demo`，是因为 SDK 已经把在线文档第三章（Porting）的四根线全部接好了——显示 `drm_disp_drv_init`、输入 `evdev_init`、tick（DRM 后端内部处理）、心跳 `lv_task_handler`。你的 `sys/` 目录就是支撑这些的日志/时间戳/CPU 信息工具层。

---

## 二、编译系统：CMakeLists 开关体系

### 2.1 顶层 `app/lvgl_demo/CMakeLists.txt`（本地副本可查）

关键开关（`#` 后为行号）：

| CMake 变量 | 加的宏 | 作用 |
|---|---|---|
| `LV_DRV_USE_SDL_GPU`(25) | `-DUSE_SDL_GPU=1` + 链 SDL2 | PC 模拟器后端（SDL 窗口 + 鼠标） |
| `LV_DRV_USE_RKADK`(30) | `-DUSE_RKADK=1 -DUSE_EVDEV=1` | Rockchip RKADK 多媒体后端 |
| `LV_DRV_USE_DRM`(38) | `-DUSE_DRM=1 -DUSE_EVDEV=1` | **DRM 后端（板载用的就是这个）** |
| `LV_USE_RGA`(43) | RGA 硬件 2D 加速 | 用 RGA 做 blit/旋转 |
| `LV_USE_MIMALLOC_MALLOC`(47) | mimalloc 替换 malloc | 内存分配优化 |
| `LV_USE_DRAW_RK_TRANSFORM`(51) | RK 图形变换加速 | — |
| `LVGL_DEMO_RK3506`(55) | `-DUSE_RK3506=1` | RK3506 专用适配 |
| `LV_USE_RK_DEMO`(77) | rk_demo 全家桶 | 语音/对讲/空调面板等 |

**注意 `LV_DRV_USE_DRM` 会同时打开 `-DUSE_EVDEV=1`**——DRM 显示后端强制配 evdev 输入，这解释了为什么板载二进制里 `libdrm.so.2` 和 `libevdev.so.2` 总是成对出现。

### 2.2 Buildroot 侧（`buildroot/package/rockchip/lvgl_demo/lvgl_demo.mk`）

Buildroot 把 `BR2_LVGL_DEMO_*` 配置翻译成 CMake 变量：

```
BR2_LVGL_DEMO_WIDGETS   → -DLVGL_DEMO_WIDGETS=1    → main.c 里 USE_DEMO_WIDGETS
BR2_LVGL_DEMO_BENCHMARK → -DLVGL_DEMO_BENCHMARK=1  → USE_DEMO_BENCHMARK
BR2_LVGL_DEMO_MUSIC     → -DLVGL_DEMO_MUSIC=1      → USE_DEMO_MUSIC
BR2_LVGL_DEMO_BACKEND_DRM → -DLV_DRV_USE_DRM=1，依赖 libdrm + libevdev
BR2_LV_DRM_USE_RGA      → -DLV_USE_RGA=1，依赖 rockchip-rga
```

`lv_demo/lv_demo/CMakeLists.txt` 里：`LVGL_DEMO_WIDGETS` → `-DUSE_DEMO_WIDGETS=1` + `LINK_LVGL_DEMOS ON`；benchmark/music 同理（互斥的 `elseif` 链）。

**板载到底编了哪个 demo？** 用 `strings /usr/bin/lv_demo | grep -i demo` 看到 `lv_demo_music` → **编译配置是 `BR2_LVGL_DEMO_MUSIC=y`**，`main.c` 走 `#elif USE_DEMO_MUSIC` 分支调 `lv_demo_music()`。

> 想换 demo 不用改源码，改 Buildroot 配置（menuconfig 里 `BR2_LVGL_DEMO_*` 三选一）重新编译即可。

---

## 三、板级适配层 lv_port_init.c — 四行代码的总入口

`lvgl8/lv_port_init.c` 全文只有 21 行，核心 4 行：

```c
void lv_port_init(int width, int height, int rotation)   // L15
{
    lv_init();                                  // L17 ← LVGL 内核初始化（在线文档 2.1）
    lv_port_disp_init(width, height, rotation); // L19 ← 显示注册（在线文档 3.2）
    lv_port_indev_init(g_indev_rotation + rotation); // L20 ← 输入注册（在线文档 3.3）
}
```

- `g_indev_rotation`（L13，初值 0）：输入设备单独的旋转补偿，与显示旋转叠加。
- 注意 `main.c` 传的是 `lv_port_init(0, 0, 0)`——宽高传 0，让 DRM 后端自己从 connector 读实际分辨率；旋转 0。

---

## 四、显示移植 lv_port_disp.c — DRM 后端

`lvgl8/lv_port_disp.c` 全文 55 行，是"在线文档 3.2 显示接口"的 SDK 落地：

```c
void lv_port_disp_init(lv_coord_t hor_res, lv_coord_t ver_res, int rot)  // L12
{
    lv_disp_rot_t lvgl_rot = LV_DISP_ROT_NONE;
    switch (rot) {  // L17-34：把 0/90/180/270 转成 LVGL 旋转枚举
        case 0:   lvgl_rot = LV_DISP_ROT_NONE;  break;
        case 90:  lvgl_rot = LV_DISP_ROT_90;   break;
        case 180: lvgl_rot = LV_DISP_ROT_180;  break;
        case 270: lvgl_rot = LV_DISP_ROT_270;  break;
        default:  LV_LOG_ERROR("Unsupported rotation %d", rot); break;
    }
#if USE_DRM
    drm_disp_drv_init(hor_res, ver_res, rot);    // L37 ← 板载走的分支
#endif
#if USE_SDL_GPU                                  // L40-48：PC 模拟器分支
    static lv_disp_drv_t disp_drv;               // 注意 static！文档要求
    monitor_init();
    disp_drv.rotated = lvgl_rot;
    sdl_disp_drv_init(&disp_drv, hor_res, ver_res);
    disp = lv_disp_drv_register(&disp_drv);      // L47
#endif
#if USE_RKADK
    rkadk_disp_drv_init(lvgl_rot);               // L51
#endif
}
```

### 关键解读

1. **三种后端互斥**：`USE_DRM`（板载）/`USE_SDL_GPU`（PC 调试）/`USE_RKADK`（多媒体方案），由 CMake 宏选择。板载二进制 `strings` 里有 `drm_disp_drv_init` → 编译的是 `USE_DRM` 分支。
2. **DRM 分支一行搞定**：`drm_disp_drv_init()` 来自 `lv_drivers/display/drm.h`（L8 引入），它内部封装了在线文档讲的 `lv_disp_draw_buf_init` + `lv_disp_drv_init`（填 `flush_cb`/`hor_res`/`ver_res`）+ `lv_disp_drv_register` 全套，还处理 DRM 的 CRTC/connector/framebuffer 管理与双缓冲。
3. **`disp_drv` 必须 static**（SDL 分支 L41）——这正是官方 FAQ 第 4 条："`lv_disp_drv_t` 必须是全局/static，否则随机崩溃"。SDK 代码严格遵守。
4. **旋转在驱动层做**：DRM 分支把 `rot` 直接传给 `drm_disp_drv_init`（原始角度），SDL 分支转 `lv_disp_rot_t` 后赋给 `disp_drv.rotated`。

### 为什么是 DRM 而不是 /dev/fb0？

在线文档 FAQ 说 Linux 上用 `/dev/fb0` 即可，但 RV1126B 走的是现代 **DRM/KMS**（`libdrm.so.2`）：
- DRM 支持多平面（plane）、原子提交（atomic commit）、VSYNC，适合 RK 的显示流水线；
- `lv_drivers` 里 Rockchip 定制的 `drm_disp_drv_init` 已经对接好 DRM，还叠加了 RGA 硬件加速（`LV_USE_RGA`）；
- 你笔记 7.x 里"+RK 的 DRM 双缓冲/分辨率/帧率补丁"就是这一层。

---

## 五、输入移植 lv_port_indev.c + evdev.c

### 5.1 lv_port_indev.c：输入设备注册中枢

`lvgl8/lv_port_indev.c`（182 行）核心函数：

**`lv_port_indev_init(int rot)`（L107-180）**——对照在线文档 3.3：

```c
static lv_indev_drv_t indev_drv, key_drv, sdl_drv;   // L121-123 全是 static
#if USE_EVDEV != 0 || USE_BSD_EVDEV
    disp = lv_disp_get_default();                     // L133 拿到已注册的 display
    if (evdev_init(disp->driver, rot) == 0) {         // L134 初始化触摸（传显示驱动和旋转）
        lv_indev_drv_init(&indev_drv);                // L137
        indev_drv.type = LV_INDEV_TYPE_POINTER;       // L138 ← 触摸=指针类
        indev_drv.read_cb = evdev_read;               // L139 ← 读回调
        indev_touchpad = lv_indev_drv_register(&indev_drv); // L140
    }
#endif
#if USE_KEY
    if (key_init() == 0) {
        key_drv.type = LV_INDEV_TYPE_KEYPAD;          // L147 ← 按键=键盘类
        key_drv.read_cb = key_read;                   // L148
        indev_key = lv_indev_drv_register(&key_drv);  // L149
        lv_port_indev_group_create();                 // L150 建 group（键盘导航必需）
    }
#endif
```

**关键点**：
- **触摸注册成 `LV_INDEV_TYPE_POINTER`**（文档 3.3 表格第一类），`read_cb = evdev_read`。
- **按键注册成 `LV_INDEV_TYPE_KEYPAD`** 并立即建 group——对应文档 3.3"Group"概念：键盘/编码器不能直接指向对象，必须靠 group 焦点导航。`lv_port_indev_group_create()`（L44-66）维护一个 group 链表（支持多页面各一个 group），`lv_group_set_default()` 设默认组。
- `USE_SENSOR` 分支（L161-179）：光线/接近传感器注册成 `LV_INDEV_TYPE_NONE` 且**不注册进 LVGL**（注释 L168 "just handled by applications"），这是 Rockchip 特有的传感器支持。

### 5.2 evdev.c：触摸屏驱动的增强实现

`lvgl8/evdev.c`（20KB）是 Linux input subsystem 的触摸读取，比文档示例复杂得多，有 4 个 Rockchip 增强：

**① 自动探测触摸设备**（`evdev_get_tp_event()` L138-219）：遍历 `/sys/class/input/input*/name`（L155-190），按名字关键字匹配——含 `"ts"` 或 `"gsl"` 的当触摸屏（L204），自动设 `tp_event = "/dev/input/event%d"`；含 `"lightsensor"` 的跳过（L199-201，避免误判为触摸）。默认设备名 `EVDEV_NAME = "/dev/input/event2"`（evdev.h L34）。

**② evdev_read() 读回调（L665-796）**——对照文档 3.3 的 read_cb：
- 从 `evdev_val[]` 环形缓冲取原始坐标/按键状态（L678-680），用**互斥锁**保护（`pthread_mutex_lock`，L685）——多线程采集与 LVGL 主循环的同步。
- **touch-up 防丢失**（L700-711）：注释明确说"渲染周期与触摸上报周期不同，可能丢失抬起事件"，加全局 `touch_up` 标志补发——这是实战坑，官方文档没讲。
- **旋转变换**（L710-745）：按 `evdev_rot`（0/90/180/270）对 raw_x/raw_y 做坐标变换。
- **校准映射**（L747-750）：`evdev_calibrate` 时用 `map(raw_x, min, max, 0, hor_res)` 把触摸原始值映射到屏幕分辨率（evdev.h 默认 0~720×0~1280，竖屏配置）。
- **Kalman 滤波**（L752-757，`KALMAN_FILTER_EN`）：对触摸坐标做卡尔曼滤波去抖，减少抖动。
- **触摸裁剪**（L760-777，`touch_crop`）：把坐标限制在 `crop_x1/x2`、`crop_y1/y2` 有效区域内。
- **边界钳制**（L783-790）：最终坐标 clamp 到 `[0, hor_res-1]` / `[0, ver_res-1]`。
- 支持 `LV_INDEV_TYPE_KEYPAD` 分支（L676-682）直接返回键值。

**③ 事件采集线程**：evdev.c 内部起 pthread 持续 `read(/dev/input/eventN)` 填缓冲，LVGL 主循环只调 `evdev_read()` 取走——生产者/消费者模型，与 LVGL 单线程渲染解耦。

**④ FILE_DEBUG**（L792-798）：可把 raw/fix 坐标写文件，用于触摸屏校准调试。

> **移植到新板注意**：换触摸屏时，要么让 `evdev_get_tp_event()` 自动探测（名字含 ts/gsl），要么手改 `EVDEV_NAME`；分辨率不符改 `DEFAULT_EVDEV_HOR_MAX/VER_MAX`；触摸方向反了调 `EVDEV_SWAP_AXES` 或旋转；抖动大开 Kalman。

---

## 六、主程序 lv_demo/main.c — 板载可执行文件源码

`lv_demo/main.c` 全文 58 行，就是 `/usr/bin/lv_demo` 的源码：

```c
static int quit = 0;                              // L22
#if USE_DEMO_WIDGETS
extern void lv_demo_widgets(void);                // L25
#elif USE_DEMO_BENCHMARK
extern void lv_demo_benchmark(void);              // L27
#elif USE_DEMO_MUSIC
extern void lv_demo_music(void);                  // L29  ← 板载编的这个
#endif

static void sigterm_handler(int sig) {            // L32-36
    fprintf(stderr, "signal %d\n", sig);
    quit = 1;                                     // 优雅退出标志
}

int main(int argc, char **argv) {                 // L38
    signal(SIGINT, sigterm_handler);              // L40 Ctrl+C 退出
    lv_port_init(0, 0, 0);                        // L41 板级初始化（宽高0=自动探测）
#if USE_DEMO_WIDGETS
    lv_demo_widgets();                            // L44
#elif USE_DEMO_BENCHMARK
    lv_demo_benchmark();                          // L46
#elif USE_DEMO_MUSIC
    lv_demo_music();                              // L48 板载跑 music demo
#endif
    while (!quit) {                               // L51-55
        lv_task_handler();                        // L53 心跳（文档 3.5）
        usleep(100);                              // L54 睡眠 100 微秒
    }
    return 0;
}
```

### 与在线文档的差异点（重要）

1. **主循环间隔 100us 而非文档建议的 5ms**：`usleep(100)` = 0.1ms，比文档快 50 倍。原因：DRM 后端渲染较快且 `lv_task_handler()` 内部有脏区判断，没脏区时很快返回；高频轮询换来更低延迟。这不是错误，但 CPU 占用更高——你若自己做产品，按文档 5ms 足够，省电。
2. **`lv_task_handler()` 是老名字**：v8.4 里 `lv_task_handler` 是 `lv_timer_handler` 的兼容别名（在线文档 timer-handler 页用的是 `lv_timer_handler`）。两者等价。
3. **tick 没在 main.c 里显式调 `lv_tick_inc`**：因为 DRM 后端（`lv_drivers`）内部已起 tick 线程（在线文档 3.4 的 Linux 线程方案），main.c 不用管。
4. **优雅退出**：`signal(SIGINT)` + `quit` 标志，Ctrl+C 能干净退出（S10lv_demo 脚本 kill 时不会留残留 DRM 状态）。

### 板载启动脚本 `/etc/init.d/S10lv_demo`

```
echo "Starting lv_demo..."
lv_demo &
echo "lv_demo is disabled by default"
```

第三行说明默认是**禁用**状态（虽然后台启动了？实际要接屏+确认没有注释掉才会显示）。你笔记里"接屏就能跑"——接屏后手动 `lv_demo` 或按需启用此脚本即可。

---

## 七、工具层 sys/

支撑 demo 运行的工具（4 组）：

| 文件 | 功能 | 关键函数 |
|---|---|---|
| `timestamp.c` | 时间戳/性能测量 | `clock_ms()`/`clock_us()` 用 `gettimeofday()`（L6/L12）；`timestamp(fmt,index,start)` 打点计时（L19），start=1 记录起点，start=0 打印耗时 |
| `trace.c` | 日志系统 | 自定义 trace 输出（板端调试用） |
| `cpu.c/.h` | CPU 信息 | 读 CPU 频率/占用 |
| `soc.c/.h` | SoC 信息 | 读芯片型号/ID |

这些是 Rockchip 例程的通用工具，LVGL 官方文档没有，但做产品时性能调优（`timestamp` 测渲染耗时）很有用。

---

## 八、gallery demo 与官方 demos

### 8.1 `app/lvgl_demo/gallery/`（Rockchip 定制 demo）

- `main.c`：启动图库界面；
- `helloworld.c`：**4.14 MB** 的 C 数组（图片资源，raw RGB 数据）——这就是为什么拉下来的源码里它占 99% 体积；
- `gallery.c/h`（13KB）：图库界面逻辑——多张图片切换 + 动画（anims/ 子目录有 cube_flip/cube_rotate/photo_stream 等 8 种转场动画）。

### 8.2 官方 demos（`lvgl-8.4.0/demos/`，SDK buildroot 里）

- **music**：板载实际跑的，播放器 UI（专辑封面/进度条/播放控制），源码 `demos/music/lv_demo_music*.c` + 30+ 图片资源；
- **widgets**：控件展示厅，所有控件的样式示例；
- **benchmark**：性能跑分，测 FPS/各绘制操作耗时；
- **stress**：压力测试，随机创建/删除对象测稳定性。

配合在线文档第九节 examples 索引，这些是学写界面的最佳模板。

---

## 九、与在线文档的对应关系 — 关键差异

| 在线文档讲的 | SDK 实现 | 差异/增强 |
|---|---|---|
| 显示：手动调 `lv_disp_draw_buf_init`+`drv_init`+`register` | `drm_disp_drv_init()` 一行封装 | Rockchip 把 30 行模板封装成 1 行，还加了 DRM/双缓冲/RGA |
| 输入：`read_cb` 简单读坐标 | `evdev_read()` + 采集线程 + Kalman + 校准 + 裁剪 + 旋转 | 生产级触摸处理（文档是教学示例） |
| tick：`lv_tick_inc()` 中断/线程 | DRM 后端内部起 tick 线程 | main.c 看不到，但存在 |
| `lv_timer_handler()` 每 5ms | `lv_task_handler()` + usleep(100) | 老名字 + 高频轮询（0.1ms） |
| FAQ：`disp_drv` 必须 static | SDL 分支 `static lv_disp_drv_t disp_drv`（L41） | 严格遵守 |
| FAQ：中文/图片 | gallery 用 4MB C 数组图 | 大图直接编译进二进制，简单粗暴 |

---

## 十、移植到自己项目的实操要点

基于源码解析，把 LVGL 跑到你自己的 RTSP/AI 项目里：

1. **初始化照抄 `lv_port_init.c`**：`lv_init()` → `lv_port_disp_init()` → `lv_port_indev_init()`，四行直接复用。
2. **显示**：接 DRM 就保留 `drm_disp_drv_init`；若无屏调试，用 `USE_SDL_GPU` 在 PC 上跑（不需要开发板）。
3. **输入**：不需要触摸就跳过 `lv_port_indev_init` 里的 evdev 分支；纯 UI 展示（如监控屏）可以不注册任何输入设备。
4. **心跳循环**：按文档用 `lv_timer_handler()` + 5ms 延时即可；别照抄 `usleep(100)`，那是 demo  aggressively 的写法。
5. **多线程注意**：你的 RTSP 项目若多线程，参考 evdev.c 用 `pthread_mutex_lock` 保护——LVGL 对象操作必须加锁或放到主循环线程（在线文档 3.6 OS 章节）。
6. **换屏/校准**：改 evdev.h 的 `EVDEV_NAME`、`DEFAULT_EVDEV_*_MAX`、`EVDEV_SWAP_AXES`；触摸抖动开 `KALMAN_FILTER_EN`。
7. **换 demo**：Buildroot menuconfig 里 `BR2_LVGL_DEMO_*` 三选一（widgets/benchmark/music），不用改 main.c。
8. **自定义界面**：基于在线文档第六节控件 API + 第九节 examples 索引写 main.c 里的 UI 代码；图片用官方在线转换工具生成 C 数组（参考 `helloworld.c`）。

---

## 附：源码文件清单（本地副本 `lvgl源码\`）

```
lvgl8/    lv_port_disp.c/.h  lv_port_indev.c/.h  lv_port_init.c/.h  evdev.c/.h  key.c/.h   ← 板级适配层
lv_demo/  main.c  main.h                                                        ← 板载可执行文件源码
sys/      trace.c/.h  timestamp.c/.h  cpu.c/.h  soc.c/.h                        ← 工具层
gallery/  main.c  helloworld.c(4MB图)  gallery.c/.h                             ← Rockchip 图库 demo
CMakeLists.txt  version.in                                                       ← 构建配置
```

> 源码均为 SDK `app/lvgl_demo/` 原样副本（未修改），行号与本篇解析一一对应。

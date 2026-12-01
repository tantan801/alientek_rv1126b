# LVGL 8.4 官方文档 · 知识笔记

> **来源**：LVGL 官方在线文档 `https://lvgl.io/docs/open/8.4/`（页面标注 "This is an older version"，最后更新 2024-12-22）。
> **抓取范围**：8 大板块共 85 个正文页（含 examples 全文 6 万余行），本地纯文本副本存于 `%TEMP%\lvgl84_docs\`。
> **版本对应**：与你板载 `liblvgl.so` / SDK `lvgl-8.4.0` **同版本（v8.4）**。看控件/样式/API 用这份，不要去看 v9——API 不兼容。
> **本笔记定位**：知识层（概念 + API 体系 + 官方示例索引）。操作层（三条路径、抢屏根因、init.d 机制、编译推板）见同目录 `LVGL开发实例_操作笔记.md`。板级适配源码解析见后续 SDK/板载 demo 源码解析笔记。
> **阅读约定**：`lv_xxx()` 为 LVGL API；代码片段为官方文档示例的整理版；凡是"板端"字样均指 ATK-DLRV1126B（Buildroot + DRM/framebuffer + evdev 输入）。

---

## 目录

1. [Introduction 与 FAQ](#一introduction-与-faq)
2. [Get started 上手](#二get-started-上手)
3. [Porting 移植层](#三porting-移植层最重要)
4. [Overview 核心概念](#四overview-核心概念)
5. [Layouts 布局](#五layouts-布局)
6. [Widgets 控件](#六widgets-控件)
7. [3rd party libraries 第三方库](#七3rd-party-libraries-第三方库)
8. [Others 其他模块](#八others-其他模块)
9. [Examples 官方示例索引](#九examples-官方示例索引)
10. [API 速查总表](#十api-速查总表)

---

## 一、Introduction 与 FAQ

### 1.1 LVGL 是什么

LVGL（Light and Versatile Graphics Library）是免费开源的嵌入式图形库，纯 C 编写（C++ 兼容），MIT 许可（**可商用**）。提供创建嵌入式 GUI 所需的一切：图形元素、视觉效果、输入设备抽象、多语言（UTF-8）。

**核心特性**（官方 Key features）：
- 强大的构件：按钮、图表、列表、滑块、图像等
- 高级图形：动画、抗锯齿、不透明度、平滑滚动
- 多种输入设备：触摸板、鼠标、键盘、编码器等
- 多语言 UTF-8；多显示器（多个 TFT/单色屏同时用）
- CSS 风格的完全可定制样式
- 硬件无关：任何 MCU/显示器都能用
- 可扩展：最低 64 kB Flash / 16 kB RAM 也能跑
- OS、外部内存、GPU 支持但**非必需**；单帧缓冲也能做高级特效
- PC 模拟器，无硬件即可设计 GUI；MicroPython 绑定

### 1.2 最低硬件要求（Requirements）

| 项 | 最低 | 推荐 |
|---|---|---|
| CPU | 16/32/64 位 | > 16 MHz |
| Flash/ROM | > 64 kB（核心组件） | > 180 kB |
| RAM 静态 | ~2 kB（随特性/对象类型变化） | — |
| RAM 栈 | > 2 kB | > 8 kB |
| RAM 堆（动态） | > 4 kB | > 48 kB（多对象时） |
| 显示缓冲 | > 1 行水平分辨率像素 | > 10 × 水平分辨率 |
| 编译器 | C99+ | — |
| 知识 | 指针、结构体、回调 | — |

堆大小由 `lv_conf.h` 的 `LV_MEM_SIZE` 设置。**板端提示**：RV1126B 是 Linux + 外部 DDR，这些 MCU 级约束不构成瓶颈，`LV_MEM_SIZE` 可放宽；真正要调的是显示缓冲与 DRM 双缓冲。

### 1.3 版本与支持策略

- 语义化版本：主版本 = 不兼容 API 变更；次版本 = 向后兼容新功能；补丁 = 兼容的 bug 修复。
- 从 v8 起每个次版本支持 1 年。v8.0~v8.3 均标 Yes（表格抓取时为 In progress）。
- 仓库布局：`lvgl`（库本体+examples+demos）、`lv_drivers`（显示/输入驱动）、`sim`（在线模拟器）、`lv_port_*`（板级移植）、`lv_binding_*`（语言绑定）。
- **v8 与 v9 差异巨大**：v8 用 `lv_disp_drv_t`/`lv_disp_draw_buf_t`/`lv_obj_create(lv_scr_act())`；v9 改为 `lv_display_t`/`lv_obj_create(NULL)` 等。本笔记与板端均为 v8.4。

### 1.4 官方 FAQ（精简 + 板端注解）

| 问题 | 官方解答要点 | 板端注解 |
|---|---|---|
| 在哪提问 | 论坛 `forum.lvgl.io`；开发相关用 GitHub issues | — |
| MCU/硬件支持吗 | 凡能驱动显示器且满足要求者都支持，含 Linux `/dev/fb0`（树莓派等 SBC） | RV1126B 走 DRM/KMS，属"Linux with frame buffer"同类 |
| 显示器支持吗 | 只要能实现一个"把像素数组拷到显示区域"的驱动函数即可 | 板端 `lv_port_disp.c` 的 `flush_cb` 干的就是这事 |
| **不启动/随机崩/什么都不画** | ①增大 `LV_MEM_SIZE`；②`lv_disp_drv_t`/`lv_indev_drv_t`/`lv_fs_drv_t` 必须是全局/static；③先确认屏脱离 LVGL 能工作（如开机涂红）；④开 Logging 与 `LV_USE_ASSERT_*`；⑤RTOS 调大调 `lv_timer_handler()` 的栈；⑥加互斥锁 | 板端这几个 driver 结构体在 `lv_port_*.c` 里都是 static 全局，别改成局部变量 |
| **显示驱动不调用** | 检查是否在中断里调 `lv_tick_inc(x)`、在主 while(1) 里调 `lv_timer_handler()` | 板端这些在 `lv_demo/main.c` 主循环里 |
| **只刷上半屏/只调一次** | 在 flush 回调**末尾**调 `lv_disp_flush_ready(drv)` | 最常见坑；DRM 异步提交尤其要注意提交完成再 ready |
| **屏幕乱码（garbage）** | 显示驱动有 bug；官方给了一个脱离 LVGL 画红蓝渐变方块的测试代码 | 板端可用 DRM 直接写 framebuffer 验证 |
| **颜色乱（nonsense colors）** | 颜色格式不匹配：查 `LV_COLOR_DEPTH`；16 位 + SPI 等字节序接口要设 `LV_COLOR_16_SWAP 1` | 板端 RGB888/ARGB8888 要与 DRM framebuffer 格式一致 |
| **加速 UI** | 开编译优化+cache；加大显示缓冲；双缓冲+DMA 后台刷；提高 SPI/并口时钟；显示缓冲放内部 RAM | 板端用 DRM 双缓冲 + `clean_dcache_cb`，缓冲放 CMA |
| **减 Flash/ROM** | `lv_conf.h` 关掉不用特性和对象类型；GCC/CLANG 加 `-fdata-sections -ffunction-sections` + `--gc-sections`，可选 `-flto` | 板端 Buildroot 已配好 |
| **减 RAM** | 减小显示缓冲；减小 `LV_MEM_SIZE`；按需创建/删除对象 | — |
| **配合 OS** | 抢占式 OS 里 LVGL 相关调用要用互斥锁保护 | 板端单线程主循环，暂不需要；若接 RTSP 多线程要加锁 |

---

## 二、Get started 上手

### 2.1 Quick overview：最小完整程序

官方 quick-overview 给的最小骨架（对应你板端 `lv_demo/main.c` 的结构）：

```c
#include "lvgl.h"

int main(void)
{
    lv_init();                      /* 初始化 LVGL 内核 */

    /* —— 以下三步是移植层，板端已封装在 lv_port_* / sys 里 —— */
    /* 1. 显示：lv_disp_draw_buf_init() + lv_disp_drv_init() + lv_disp_drv_register() */
    /* 2. 输入：lv_indev_drv_init() + lv_indev_drv_register() */
    /* 3. tick：定时器周期性调 lv_tick_inc(period_ms) */

    /* 创建一个按钮 + 标签（v8 写法） */
    lv_obj_t *btn = lv_btn_create(lv_scr_act());
    lv_obj_set_size(btn, 100, 50);
    lv_obj_center(btn);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, "Button");
    lv_obj_center(label);

    /*LVGL 事件回调*/
    lv_obj_add_event_cb(btn, my_event_cb, LV_EVENT_ALL, NULL);

    while (1) {
        lv_timer_handler();         /* 周期调用，约每 5ms */
        usleep(5000);
    }
}
```

事件回调示例：

```c
static void my_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED) {
        LV_LOG_USER("Clicked");
    }
}
```

### 2.2 核心心智模型（v8）

quick-overview 与 Overview 反复强调：

1. **一切皆对象（lv_obj_t \*）**：按钮/标签/滑块都是对象，用统一的 `lv_obj_set_*`/`lv_obj_get_*` 设通用属性（位置、大小、父对象、样式、事件），用控件专属 `lv_xxx_set_*` 设专属属性（如 `lv_slider_set_range`）。
2. **父子结构**：每个对象（除屏幕）恰有一个父对象；父移动子跟随，坐标相对父；子只在父的范围内可见。
3. **部件（Parts）+ 状态（States）**：一个控件由多个部件组成（如按钮的 `LV_PART_MAIN`、滑块的 `LV_PART_KNOB`），每个部件有状态（`DEFAULT`/`PRESSED`/`CHECKED`/`FOCUSED`/`DISABLED` 等）。样式是"部件 × 状态"的组合。
4. **样式层叠（Cascading）**：后加的样式覆盖先加的；样式可继承（如字体颜色从父继承）；本地样式（local style）优先级最高。
5. **事件冒泡（Bubbling）**：事件先发给目标对象，再逐级向父对象冒泡；`lv_event_get_target()` 拿原始目标，`lv_event_get_current_target()` 拿当前处理者。
6. **主题（Theme）**：全局默认样式集，`lv_disp_set_theme()` 可换。

### 2.3 其他上手途径

- **PC 模拟器**：Eclipse CDT + SDL2（Linux `sudo apt install libsdl2-dev`），官方预配置工程导入即可编译运行；无硬件学 API 最快的方式。板端没屏时，可先在 PC 模拟器把界面调好再移植。
- **CMake**：`lv_conf_template.h` 拷成 `lv_conf.h` 并置 1；`LV_CONF_PATH` 指定配置；`LV_BUILD_EXAMPLES`/`LV_BUILD_DEMOS`/`LV_USE_GPU_*` 等开关；可 `BUILD_SHARED_LIBS=ON` 编动态库（板端 liblvgl.so 即此路径）。
- **MicroPython / C++ 绑定**：MicroPython 用 `lv_binding_micropython`（IoT 快速原型）；C++ 用 `lv_binding_cpp`（`lvgl` 命名空间封装）。

---

## 三、Porting 移植层（最重要）

> 这一层直接对应板端 `app/lvgl_demo/lvgl8/` 里的 `lv_port_disp.c`、`lv_port_indev.c`、`lv_port_init.c`、`evdev.c`、`key.c`，以及 `sys/` 目录。你笔记 7.4 说 "`sys/` 是板级适配"——本章就是解释它到底适配了什么。

LVGL 本身不碰硬件，移植就是给它接 **4 根线**：显示输出、输入设备、系统 tick、心跳 handler。

### 3.1 建立工程（project）

1. 获取库：`lvgl`、`lv_drivers` 两个仓库（板端 SDK 已集成 `lvgl-8.4.0`）。
2. 配置文件：`lv_conf_template.h` → 改名 `lv_conf.h` 并置 `#if 1` 启用；Larger 参数如 `LV_COLOR_DEPTH`、`LV_MEM_SIZE`、`LV_USE_*`。
3. 初始化序列：`lv_init()` → 注册显示 → 注册输入 → 启动 tick → 主循环 `lv_timer_handler()`。
4. Demos/Examples：`LV_BUILD_DEMOS`/`LV_USE_DEMO_*` 宏开关（板端 gallery/music/benchmark 等即由此编译）。

### 3.2 显示接口（display）

**必须初始化的两个结构体**：

| 结构体 | 作用 | 生命周期 |
|---|---|---|
| `lv_disp_draw_buf_t` | 存放绘制缓冲区（1 个或 2 个） | 必须 static/全局/动态分配，**不可局部变量** |
| `lv_disp_drv_t` | 显示驱动回调与参数 | 同上 |

**初始化流程**：

```c
static lv_disp_draw_buf_t disp_buf;                       /* 全局！不能局部 */
static lv_color_t buf_1[MY_DISP_HOR_RES * 10];            /* 1/10 屏大小 */
static lv_color_t buf_2[MY_DISP_HOR_RES * 10];            /* 第二缓冲可选 */
lv_disp_draw_buf_init(&disp_buf, buf_1, buf_2, MY_DISP_HOR_RES * 10);

static lv_disp_drv_t disp_drv;                            /* 全局！ */
lv_disp_drv_init(&disp_drv);                              /* 先填默认值 */
disp_drv.draw_buf   = &disp_buf;                          /* 必填 */
disp_drv.hor_res    = MY_DISP_HOR_RES;                    /* 必填：水平分辨率 */
disp_drv.ver_res    = MY_DISP_VER_RES;                    /* 必填：垂直分辨率 */
disp_drv.flush_cb   = my_flush_cb;                        /* 必填：刷屏回调 */
lv_disp_drv_register(&disp_drv);                          /* 注册 */
```

**`flush_cb` 是核心**——LVGL 把渲染好的像素区域交给它：

```c
static void my_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p)
{
    /* 把 color_p 指向的区域数据送到显示器的 (area->x1,y1)~(x2,y2) */
    my_display_flush(area->x1, area->y1, area->x2, area->y2, color_p);
    lv_disp_flush_ready(drv);   /* 关键！忘了这句 → 只刷一次/只刷上半屏 */
}
```

- LVGL 可能分多次 chunk 渲染并多次调用 `flush_cb`；用 `lv_disp_flush_is_last(drv)` 判断是不是最后一个 chunk。
- **异步刷新**：若用 DMA 后台传输，不能在 flush_cb 里立刻 `lv_disp_flush_ready()`，要等传输完成中断里再调。板端 DRM 提交也属异步——注意提交完成时机。

**三种缓冲模式**（`porting/display.html`）：

| 模式 | 配置 | 行为 | 适用 |
|---|---|---|---|
| 单缓冲 | 只给 buf_1 | 渲染→发送→等待发完→再渲染下一帧；串行 | RAM 紧张 |
| 双缓冲 | buf_1 + buf_2 | 一边渲染一边后台发送（DMA），渲染/刷新并行 | 推荐，帧率高 |
| Full refresh | `full_refresh=1`，两个整屏缓冲 | 每次重画整屏，等同"传统双缓冲"，flush_cb 只需换 framebuffer 地址 | **带 LCD 控制器的 SoC（RV1126B 的 DRM 属此类）** |
| Direct mode | `direct_mode=1`，整屏缓冲 | LVGL 直接画进 framebuffer，所有脏区画完才调一次 flush_cb | LCD 控制器 + 想省一次拷贝 |

- 缓冲大小建议 ≥ 1/10 屏；超过 1/10 后性能提升不明显。
- **可选回调**：`rounder_cb`（区域坐标对齐，单色屏常用）、`set_px_cb`（自定义像素存储，非标准颜色格式）、`monitor_cb`（性能统计）、`clean_dcache_cb`（刷 cache，DMA 场景必配）、`render_start_cb`（等 VSYNC）。
- **旋转**：`rotated=1` + `sw_rotate=1` 软件旋转，或交给显示控制器硬件旋转（`LV_DISP_ROT_*`）。

**板端对应**：`lv_port_disp.c` 里初始化 draw_buf + disp_drv，flush_cb 里走 DRM/KMS 提交（`drmModeSetCrtc`/atomic commit）；`full_refresh`/双缓冲策略与 RK DRM 补丁相关。

### 3.3 输入设备接口（indev）

**支持的输入类型**（`lv_indev_type_t`）：

| 类型 | 典型设备 | read_cb 需上报 |
|---|---|---|
| `LV_INDEV_TYPE_POINTER` | 触摸板、鼠标 | 坐标 x/y + 按下/释放状态 |
| `LV_INDEV_TYPE_KEYPAD` | 键盘、矩阵键盘 | 按键值（`LV_KEY_*`） |
| `LV_INDEV_TYPE_ENCODER` | 旋钮编码器 | 旋转方向 + 按键 |
| `LV_INDEV_TYPE_BUTTON` | 独立按键 | 哪个按键按下 |

**初始化骨架**：

```c
static lv_indev_drv_t indev_drv;
lv_indev_drv_init(&indev_drv);                  /* 全局/static */
indev_drv.type = LV_INDEV_TYPE_POINTER;        /* 或 KEYPAD/ENCODER/BUTTON */
indev_drv.read_cb = my_input_read;             /* 读输入回调 */
lv_indev_t *indev = lv_indev_drv_register(&indev_drv);
```

**read_cb 原型**：`void my_input_read(lv_indev_drv_t *drv, lv_indev_data_t *data)`；填充 `data->point.x/y`、`data->state`（`LV_INDEV_STATE_PRESSED`/`RELEASED`）；支持缓冲读取时 `data->continue_reading = 1` 让 LVGL 立即再读一次。

**关键概念**：
- **Group（组）**：键盘/编码器无法直接"指向"对象，需把对象加入 group（`lv_group_add_obj(g, obj)`），用 `lv_group_focus_next/prev()` 切换焦点；`lv_indev_set_group(indev, g)` 绑定。
- **Cursor**：指针类输入可设 `lv_indev_set_cursor(indev, cursor_img)` 显示自定义光标。
- **Feedback**：可给输入设备设反馈回调（如按键蜂鸣）。
- **关联显示**：`lv_disp_set_default()` 决定输入作用于哪个 display。

**板端对应**：`lv_port_indev.c` + `evdev.c` 通过 Linux input subsystem（`/dev/input/event*`）读触摸屏；`key.c` 处理按键。触摸坐标需按屏分辨率做校准/映射。

### 3.4 Tick 接口

LVGL 用 tick 计算动画/超时等时间：

```c
lv_tick_inc(5);     /* 每 5ms 调一次，参数是"过去了多少毫秒" */
```

- **必须在比 `lv_timer_handler()` 更高优先级的上下文调用**（如中断、独立高优先级线程），这样即使 handler 执行慢，时间仍准确。
- FreeRTOS：在 `vApplicationTickHook()` 里调。
- **Linux（板端）**：起独立线程，官方示例：

```c
void *tick_thread(void *args)
{
    while (1) {
        usleep(5 * 1000);   /* 睡 5ms */
        lv_tick_inc(5);     /* 告诉 LVGL 过了 5ms */
    }
}
```

- 相关 API：`lv_tick_get()`（自启动以来毫秒数）、`lv_tick_elaps(prev_tick)`（距某时间戳的毫秒数）。

### 3.5 Timer handler（心跳）

`lv_timer_handler()` 驱动 LVGL 所有任务（渲染、动画、输入处理）：

```c
while (1) {
    lv_timer_handler();
    my_delay_ms(5);         /* 约 5ms 调一次，保持响应 */
}
```

- 辅助函数 `lv_timer_handler_run_in_period(5)`：自动保证每 5ms 执行一次，简化超级循环移植。
- OS 环境：配合 `delay/sleep` 释放 CPU；RTOS 中要加互斥锁保护 LVGL 调用。
- ** Timing 不敏感但建议 ~5ms**。

### 3.6 OS 与中断

- 抢占式 OS 中，LVGL 调用要用互斥锁：一个任务调 `lv_timer_handler()`，其他任务操作对象前先拿锁。
- **中断里只能调 `lv_tick_inc()` 和 `lv_disp_flush_ready()`**，不要碰对象 API。

### 3.7 Logging / Sleep / GPU

- **Logging**：`lv_conf.h` 设 `LV_USE_LOG=1`，`lv_log_register_print_cb(my_print)` 自定义打印函数（板端可接到串口）。日志级别：`LV_LOG_LEVEL_TRACE/INFO/WARN/ERROR/USER/NONE`。
- **Sleep 管理**：无事件时用 `lv_disp_get_inactive_time()` + `lv_anim_count_running()` 判断空闲，进入低功耗。
- **GPU**：LVGL 内置多种 GPU 支持（`lv_conf.h` 的 `LV_USE_GPU_*`），可自定义 `gpu_fill_cb`/`gpu_wait_cb`；板端 RK 有 2D 加速（RGA）路径可接。

---

## 四、Overview 核心概念

> 这一层是"写自己界面必须懂"的心智模型。控件 API 都在它之上。

### 4.1 Objects（对象）

- 所有 UI 构件都是对象，句柄 `lv_obj_t *`。
- **通用属性**（`lv_obj_set_*`/`lv_obj_get_*`）：位置、大小、父对象、样式、事件处理、标志（flags）。
- **专属属性**：每种控件有自己的 API，如 `lv_slider_set_range(slider, 0, 100)`、`lv_slider_set_value(slider, 40, LV_ANIM_ON)`。
- **父子结构**：父是子的容器；子相对父定位；父移动子跟随；子被裁剪在父范围内；屏幕（screen）是根，无父。
- **创建/删除**：`lv_obj_create(parent)`、`lv_obj_del(obj)`（立即）、`lv_obj_del_async(obj)`（延迟到下一轮，事件回调中删除必须用它）、`lv_obj_clean(parent)`（删所有子）。
- **屏幕**：`lv_scr_act()` 当前屏；`lv_obj_create(NULL)` 创建新屏；`lv_scr_load(scr)` 切换；`lv_scr_load_anim(scr, anim_type, time, delay, auto_del)` 带动画切换（`LV_SCR_LOAD_ANIM_*`）；`lv_disp_get_scr_act()`/`lv_disp_get_scr_prev()`。
- **Layers**：`lv_layer_top()`（顶层，永远在最上）和 `lv_layer_sys()`（系统层，如弹窗）。层级顺序 = 创建顺序；`lv_obj_move_foreground/background()` 可改。

### 4.2 Coordinates / Size / Position（坐标、尺寸、位置）

- **单位**：像素、`lv_pct(x)` 百分比（相对父）、`LV_SIZE_CONTENT`（自适应内容）。
- **盒模型**：内容区 + padding + border + outline；`lv_obj_set_width/height()`、`lv_obj_set_size()`、`lv_obj_set_x/y()`、`lv_obj_set_pos()`。
- **对齐**：`lv_obj_align(obj, align, x, y)`（相对父）、`lv_obj_align_to(obj, ref, align, x, y)`（相对另一对象）、`lv_obj_center(obj)`；对齐枚举 `LV_ALIGN_TOP_MID`/`CENTER`/`BOTTOM_RIGHT` 等。
- **变换**：`lv_obj_set_style_transform_zoom/angle()`（缩放/旋转）、`translate_x/y`（平移）、`transform_pivot_x/y`（支点）。
- **延迟计算**：坐标变更先标脏，下一轮 `lv_timer_handler()` 统一重算；`lv_obj_update_layout(obj)` 强制立即更新。
- **Flags**：`LV_OBJ_FLAG_HIDDEN`（隐藏）、`CLICKABLE`（可点击）、`SCROLLABLE`、`FLOAT`（脱离布局）等，`lv_obj_add_flag/clear_flag`。

### 4.3 Styles（样式）

LVGL 最强大的部分，CSS 风格。

- **样式对象**：`lv_style_t`（必须 static/全局/动态分配），`lv_style_init(&style)` 后 `lv_style_set_<prop>(&style, value)` 设置属性，如 `lv_style_set_bg_color(&s, lv_color_hex(0x008000))`。
- **加到对象**：`lv_obj_add_style(obj, &style, selector)`；selector 是"部件 | 状态"组合，如 `LV_PART_MAIN | LV_STATE_PRESSED`。**可叠加多个样式，后加的覆盖先加的（层叠）**。
- **移除**：`lv_obj_remove_style(obj, &style, selector)`、`lv_obj_remove_style_all(obj)`。
- **本地样式**：`lv_obj_set_style_<prop>(obj, value, selector)` 直接设到对象上，优先级最高（等价创建一个私有样式）。
- **状态（States）**：`LV_STATE_DEFAULT`、`PRESSED`、`CHECKED`、`FOCUSED`、`DISABLED`、`HOVER` 等，可组合。对象当前状态由 `lv_obj_add_state/clear_state/has_state()` 管理。
- **部件（Parts）**：`LV_PART_MAIN`（主体）、`KNOB`（滑块旋钮）、`INDICATOR`（指示条）、`SCROLLBAR`、`SELECTED`、`ITEMS` 等，控件文档各有列举。
- **继承（Inheritance）**：某些属性（字体、文字颜色）从父继承；`lv_style_set_<prop>` 可通过 `LV_PART_MAIN` 传递。
- **Transition（过渡动效）**：状态切换时属性渐变，`lv_style_transition_dsc_t` + `lv_style_set_transition()`。
- **主题（Theme）**：`lv_disp_get_theme(disp)`、`lv_disp_set_theme()`；扩展主题用 `lv_theme_set_apply_cb()`。
- **属性全集**（`style-props`，约 60+ 项）：尺寸位置（width/x/y/align/transform_*）、padding（pad_top/...）、border（width/color/side）、outline、shadow、bg（color/opa/image）、text（font/color/align/letter_space/line_space）、image（opa/recolor）、line（width/color/rounded）、blend/opa 等。查 `lv_style_set_*` 系列函数即可。

**官方示例索引**（style 页）：size styles / background / border / outline / shadow / image / text / line styles / transition / multiple styles / local styles / parts & states / extending theme。

### 4.4 Events（事件）

- **注册**：`lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, user_data)`；第二个参数填事件码过滤，或 `LV_EVENT_ALL` 收全部。
- **回调签名**：`void cb(lv_event_t *e)`；用 `lv_event_get_code(e)` 取事件码、`lv_event_get_target(e)` 取原始目标、`lv_event_get_current_target(e)` 取当前冒泡到的对象、`lv_event_get_user_data(e)` 取注册时的 user_data。
- **常用事件码**：
  - 输入类：`LV_EVENT_PRESSED`（按下）、`PRESSING`（持续按住）、`CLICKED`（释放且未滚动，**最常用**）、`RELEASED`、`LONG_PRESSED`、`VALUE_CHANGED`（值变化，滑块/开关/下拉）。
  - 绘制类：`LV_EVENT_DRAW_MAIN/POST`、`DRAW_PART_BEGIN/END`、`COVER_CHECK`、`REFR_EXT_DRAW_SIZE`。
  - 其他：`LV_EVENT_DELETE`、`SIZE_CHANGED`、`SCROLL_BEGIN/END`、`FOCUSED/DEFOCUSED`、`READY`。
- **发送事件**：`lv_event_send(obj, code, param)`；自定义事件码用 `lv_event_register_id()`。
- **冒泡**：事件从目标向父逐级传播，直到某回调调用 `lv_event_stop_bubbling(e)`；`lv_event_stop_processing(e)` 停止后续回调。
- **Refresh 事件**：`LV_EVENT_REFRESH` 由 `lv_obj_invalidate()` 触发，用于自绘刷新。

### 4.5 Animations（动画）

```c
lv_anim_t a;
lv_anim_init(&a);
lv_anim_set_var(&a, obj);                        /* 操作对象 */
lv_anim_set_exec_cb(&a, my_set_value_cb);        /* 每帧回调 */
lv_anim_set_values(&a, 0, 100);                  /* 起止值 */
lv_anim_set_time(&a, 1000);                      /* 时长 ms */
lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);/* 路径（缓动曲线） */
lv_anim_set_ready_cb(&a, my_ready_cb);           /* 完成回调（可选） */
lv_anim_start(&a);
```

- **路径（Path）**：`lv_anim_path_linear`（线性）、`ease_in`、`ease_out`、`ease_in_out`、`overshoot`（回弹过头）、`bounce`（弹跳）、`step`（阶跃）。
- **控制**：`lv_anim_set_delay/time/playback_time/repeat_count/repeat_delay/early_apply()`；`lv_anim_del(var, exec_cb)` 删除、`lv_anim_del_all()`、`lv_anim_count_running()`。
- **Timeline**：`lv_anim_timeline_create()` + `lv_anim_timeline_add()` 编排多个动画的先后，`lv_anim_timeline_start/stop/set_progress()`。

### 4.6 Timers（定时器）

```c
lv_timer_t *t = lv_timer_create(my_timer_cb, 500, user_data);  /* 每 500ms */
lv_timer_set_period(t, 1000);       /* 改周期 */
lv_timer_pause(t); / lv_timer_resume(t);
lv_timer_del(t);
```

- `lv_timer_ready(t)` 让 timer 下次 handler 立即执行一次；`lv_timer_reset(t)` 重置计时；`lv_timer_set_repeat_count(t, n)`（n 次后自动暂停）。
- `lv_timer_get_idle()` 测空闲时间（休眠用）；`lv_async_call(cb, data)` 异步调用（下一轮 handler 执行，可从中断/其他线程安全地调度 LVGL 操作）。

### 4.7 Display / Screens（显示器与屏幕）

- 多显示器：`lv_disp_set_default(disp)` 选择目标；`lv_disp_get_next()` 遍历。
- 镜像/分割显示：`mirror` 显示、`split image` 把一幅图分给两个屏（官方示例）。
- **Screens**：`lv_scr_act()` 当前屏；`lv_scr_load_anim()` 切换动画（`LV_SCR_LOAD_ANIM_MOVE_LEFT`/`FADE_IN`/`OVER_LEFT` 等）。
- **透明屏**：`LV_COLOR_SCREEN_TRANP` + `LV_COLOR_DEPTH=32` + `screen_transp=1`。
- **Inactivity**：`lv_disp_get_inactive_time(disp)` 距上次输入的时间；`lv_disp_trig_activity(disp)` 手动触发活动（休眠唤醒）。
- **背景**：`lv_disp_set_bg_color/bg_image/bg_opa()`。

### 4.8 Color / Font / Image / File system

**颜色**：`lv_color_hex(0xRRGGBB)`、`lv_color_hex3(0xRGB)`、`lv_color_make(r,g,b)`；HSV 互转 `lv_color_rgb_to_hsv/hsv_to_rgb`；调色板 `lv_palette_main(LV_PALETTE_BLUE)` / `lv_palette_lighten/darken()`；混合 `lv_color_mix(c1,c2,weight)`、`lv_color_lighten/darken()`；不透明度 `LV_OPA_TRANSP/0/.../100/COVER`。

**字体**：
- 内置 Montserrat 系列（`lv_font_montserrat_14/16/.../48`）；`lv_font_t` 描述字体。
- `lv_conf.h` 用 `LV_FONT_*` 开关裁剪；`lv_style_set_text_font(&s, &lv_font_montserrat_24)` 设字体。
- 中文/大字库：用 `lv_font_conv` 离线生成子集 C 文件，或运行时 `lv_font_load()`；第三方引擎 FreeType / tiny_ttf（见第七节）。
- 特殊特性：双向文本（BiDi）、阿拉伯语/波斯语、亚像素渲染、压缩字体、字体回退（fallback）。

**图像**：
- 来源：C 数组（`lv_img_dsc_t`）、文件（需文件系统驱动）、符号字体。
- 颜色格式 `lv_img_cf_t`：`LV_IMG_CF_TRUE_COLOR`/`TRUE_COLOR_ALPHA`/`INDEXED`/`RAW`（需解码器）等。
- 使用：`lv_img_create(parent)` + `lv_img_set_src(img, &my_img_dsc)`；变换 `lv_img_set_angle/zoom/offset_x/offset_y()`；重着色 `lv_img_set_style_img_recolor()`；马赛克 `set_src` 配 `LV_IMG_SIZE_MODE`。
- 图片缓存：`lv_img_cache_set_size()` 设缓存条目数，`lv_img_cache_invalidate_src()` 失效。
- 在线转换工具：LVGL 官网 Image Converter，把 PNG/JPG 转成 C 数组。
- 自定义解码器：`lv_img_decoder_create()` + `set_info_cb/set_open_cb/set_close_cb` 支持新格式。

**文件系统**：
- 抽象层：`lv_fs_drv_t`（register 到 LVGL），统一 API `lv_fs_open/read/seek/close/dir_*()`。
- 内置驱动：FATFS、LittleFS、STDIO（POSIX `fopen`）、WIN32；板端 Linux 用 STDIO/POSIX。
- 用途：从文件加载图片、字体；路径格式 `S:/path`（字母 = 注册的 drive letter）。

### 4.9 Scroll / Layer / Drawing

**滚动**：
- 对象超内容自动可滚（`LV_OBJ_FLAG_SCROLLABLE`）；`lv_obj_scroll_to(obj, x, y, anim_en)`、`lv_obj_scroll_to_view(obj, anim_en)`。
- 滚动条样式：`LV_PART_SCROLLBAR`；模式 `LV_SCROLLBAR_MODE_AUTO/ON/OFF/ACTIVE`。
- 特性：滚动链（子滚到底传给父）、惯性（momentum）、弹性（elastic）、吸附（snap）、按焦点滚动。
- 事件：`LV_EVENT_SCROLL_BEGIN/END`。

**图层**：`lv_layer_top()` 置顶、`lv_layer_sys()` 系统层；`lv_obj_move_foreground/background()`、`lv_obj_set_parent()` 改层级。

**绘制机制（Drawing）**：
- 屏幕刷新：脏区（invalidated areas）→ 重绘 → flush。
- Masking：圆形/线形/角度/渐变/位图 mask，LVGL 内部用于抗锯齿、圆角、渐变。
- Hook drawing：通过事件拦截绘制过程做自定义绘制——`LV_EVENT_DRAW_MAIN_BEGIN/MAIN/MAIN_END`、`DRAW_POST_*`、`DRAW_PART_BEGIN/END`，配合 `lv_event_get_draw_part_dsc()` 拿绘制描述符。高级玩法（仪表自定义指针等）用得上。

---

## 五、Layouts 布局

LVGL 8 有两大自动布局，**替代手工 align**，做响应式界面必备。

### 5.1 Flex（弹性布局）

- 初始化：`lv_flex_init()`；设置到容器：`lv_obj_set_flex_flow(cont, LV_FLEX_FLOW_ROW/COLUMN/ROW_WRAP/COLUMN_WRAP/...)`。
- **排列**：`lv_obj_set_flex_align(cont, main_place, cross_place, track_cross_place)`，取值 `LV_FLEX_ALIGN_START/END/CENTER/SPACE_EVENLY/SPACE_BETWEEN/SPACE_AROUND`（主/交叉/轨道三处）。
- **Grow（伸展）**：`lv_obj_set_flex_grow(child, 1)` 让子对象瓜分剩余空间（如等分宽度）。
- **概念**：main axis（主轴）/ cross axis（交叉轴）/ track（行或列）/ wrap（换行）。
- **样式接口**：`lv_style_set_flex_flow/align/main_place/...`，可将布局写进样式复用。
- **Gap（间距）**：`lv_style_set_pad_row/pad_column` 设 track 间距。
- **RTL**：`LV_BASE_DIR_RTL` 下子对象顺序反转。
- 官方 6 个示例：行列布局、wrap+等距、flex grow（两个）、gap 样式、RTL 顺序。

### 5.2 Grid（网格布局）

- 初始化：`lv_grid_init()`；
- **描述符**：行/列用数组描述，每项 `LV_GRID_FR(n)`（按份数分配）、`LV_GRID_CONTENT`（按内容）、像素值；以 `LV_GRID_TEMPLATE_LAST` 结尾。
- `lv_obj_set_grid_dsc_array(cont, col_dsc, row_dsc)` 设置网格。
- **网格项定位**：`lv_obj_set_grid_cell(obj, col_align, col_pos, col_span, row_align, row_pos, row_span)`；对齐 `LV_GRID_ALIGN_START/CENTER/END/STRETCH/SPACE_EVENLY`。
- **样式接口**：`lv_style_set_grid_*` 系列，可复用。
- 官方 6 个示例：简单网格、单元格定位与跨格、free unit（FR）、track 定位、行列 gap、RTL。

**Flex vs Grid 选择**：一维排列（工具栏、列表行）用 Flex；二维表格/仪表盘用 Grid。两者可嵌套。

---

## 六、Widgets 控件

> 控件 API 有统一的命名规律：创建 `lv_<type>_create(parent)`，设置 `lv_<type>_set_<prop>(obj, ...)`，获取 `lv_<type>_get_<prop>(obj)`。掌握规律后查头文件 `lv_<type>.h` 即可。

### 6.1 Base object（lv_obj）

一切控件的基类。见 4.1/4.2。常用：`lv_obj_create()`、`lv_obj_set_size/pos/align/center()`、`lv_obj_add_flag/clear_flag()`、`lv_obj_add_state/clear_state()`、`lv_obj_add_style()`、`lv_obj_scroll_to()`、拖拽示例（`lv_obj_add_flag(obj, LV_OBJ_FLAG_DRAGGABLE)` + 事件里 `lv_obj_set_pos()`）。

### 6.2 Core widgets（15 个）

| 控件 | 创建 | 核心 API / 要点 |
|---|---|---|
| Button `lv_btn` | `lv_btn_create` | 本质是无额外绘制的 obj，靠样式表现；常配 label 子对象 |
| Label `lv_label` | `lv_label_create` | `set_text` / `set_text_fmt`（printf 格式）/ `set_text_static`；`LV_LABEL_LONG_WRAP/DOT/SCROLL/CROLL_CIRC` 长文本模式；文本重着色、符号、选择 |
| Image `lv_img` | `lv_img_create` | `set_src`（C 数组/文件/符号）；`set_angle/zoom/offset`；`LV_IMG_SIZE_MODE`；图像解码器/缓存 |
| Slider `lv_slider` | `lv_slider_create` | `set_range(min,max)`、`set_value(val, anim)`、`get_value`；模式 NORMAL/SYMMETRICAL/RANGE；knob-only 模式 |
| Bar `lv_bar` | `lv_bar_create` | 与 slider 类似但只读展示；`set_value/start_value/range`；模式 NORMAL/SYMMETRICAL/RANGE |
| Switch `lv_switch` | `lv_switch_create` | 状态机：`lv_obj_add_state(obj, LV_STATE_CHECKED)` / `clear_state`；`get_state` |
| Checkbox `lv_checkbox` | `lv_checkbox_create` | `set_text`、`check/uncheck`（本质是 CHECKED 状态）；可做单选组 |
| Dropdown `lv_dropdown` | `lv_dropdown_create` | `set_options("A\nB\nC")`、`set_selected(idx)`、`get_selected_str()`；`open/close`；方向 `LV_DIR_*` |
| Roller `lv_roller` | `lv_roller_create` | `set_options`、`set_visible_rows(n)`、模式 NORMAL/INFINITE；`get_selected_str` |
| Text area `lv_textarea` | `lv_textarea_create` | `add_text`、`set_placeholder`、`set_password_mode`、`set_one_line`、`set_max_length`、`set_accepted_chars`；配 keyboard 用 |
| Table `lv_table` | `lv_table_create` | `set_cell_value(row,col,str)`、`set_row_cnt/col_cnt`、`set_col_width`、单元格合并 `LV_TABLE_CELL_CTRL_MERGE_RIGHT` |
| Arc `lv_arc` | `lv_arc_create` | `set_value/range/angles`，模式 NORMAL/SYMMETRICAL/REVERSE；可把对象对齐到角度 `lv_arc_align_obj_to_angle` |
| Button matrix `lv_btnmatrix` | `lv_btnmatrix_create` | `set_map(map)`（字符串数组，行分隔）、`set_btn_ctrl(btn, ctrl)`、`get_selected_btn`；键盘/计算器底层 |
| Canvas `lv_canvas` | `lv_canvas_create` | `set_buffer(buf, dsc, w, h, cf)`；`draw_rect/line/arc/img/text/polygon`；`transform/blur` |
| Line `lv_line` | `lv_line_create` | `set_points(point_array, num)`、`set_y_invert()` |

### 6.3 Extra widgets（12 个）

| 控件 | 创建 | 核心 API / 要点 |
|---|---|---|
| Chart `lv_chart` | `lv_chart_create` | 类型 `LV_CHART_TYPE_LINE/COLUMN/BAR/POINT`；`add_series`、`set_y_array`/`set_point_value`、`set_point_count`、`set_axis_tick`、`add_cursor`、`set_zoom_x/y`；大数据量滚动 |
| LED `lv_led` | `lv_led_create` | `set_color`、`set_brightness`、`on/off/toggle` |
| List `lv_list` | `lv_list_create` | `add_text`、`add_btn`（返回按钮对象，挂事件） |
| Message box `lv_msgbox` | `lv_msgbox_create` | `create(title, txt, btns, add_close_btn)`；`get_active_btn_text`；`close/close_async` |
| Tabview `lv_tabview` | `lv_tabview_create` | `add_tab`、`set_tab_active`、`rename_tab`；tab 位置 `LV_DIR_TOP/LEFT/BOTTOM` |
| Tileview `lv_tileview` | `lv_tileview_create` | `add_tile(tile_id, dir)`；`lv_obj_set_tile_id()` 切页；滑动翻页 |
| Window `lv_win` | `lv_win_create` | `add_title`、`add_btn`、`get_content/header` |
| Keyboard `lv_keyboard` | `lv_keyboard_create` | `set_textarea(ta)` 绑定输入框；`set_mode(TEXT_LOWER/UPPER/NUMBER/SPECIAL/USER_x)`；自定义 keymap |
| Meter `lv_meter` | `lv_meter_create` | `add_scale`；指示器 `add_needle_line/needle_img/arc/scale_lines`；仪表盘/时钟 |
| Menu `lv_menu` | `lv_menu_create` | 侧边栏+主区；`lv_menu_page_create`、`load_page`、`set_sidebar`；`lv_menu_builder_variant_t` 简化构建 |
| Calendar `lv_calendar` | `lv_calendar_create` | `set_today_date`、`set_showed_date`、`set_highlighted_dates`；`get_pressed_date`；header arrow/dropdown 辅助创建 |
| Spinbox `lv_spinbox` | `lv_spinbox_create` | 数值输入增减（骨架有页面，正文未抓全） |

### 6.4 事件编程模板（万能套路）

```c
lv_obj_t *obj = lv_<type>_create(lv_scr_act());
lv_<type>_set_<prop>(obj, ...);          /* 设专属属性 */
lv_obj_align(obj, LV_ALIGN_..., 0, 0);   /* 定位 */
lv_obj_add_event_cb(obj, event_cb, LV_EVENT_CLICKED, NULL);  /* 挂事件 */

static void event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *target = lv_event_get_target(e);
    if (code == LV_EVENT_VALUE_CHANGED) {
        /* 读值：lv_<type>_get_value(target) */
    }
}
```

---

## 七、3rd party libraries 第三方库

> 这些在 `lv_conf.h` 里用 `LV_USE_<LIB>` 开关，按需启用。板端做产品界面时常用 PNG 解码、中文字体、二维码。

| 库 | 用途 | 关键 API / 配置 |
|---|---|---|
| **File system** | 文件系统驱动 | 内置 FATFS/LittleFS/STDIO/POSIX/WIN32 封装；`lv_fsdrv.h` |
| **PNG** | PNG 解码（lodepng） | `lv_png_init()`；之后 `lv_img_set_src(img, "S:/pic.png")`；`LV_USE_PNG` |
| **BMP** | BMP 解码 | `lv_img_set_src` 直接加载 .bmp；`LV_USE_BMP` |
| **GIF** | GIF 动画 | `lv_gif_create()` + `lv_gif_set_src(gif, "S:/a.gif")`；`lv_gif_restart()`；内置 timer 自动播；`LV_USE_GIF` |
| **SJPG** | 精简 JPEG 解码 | 小尺寸 JPEG；`LV_USE_SJPG` |
| **FreeType** | 矢量字体引擎 | `lv_freetype_init()`、`lv_ft_font_init(&info)`（`lv_ft_info_t{name,weight,style}`）；支持任意字号、粗细、斜体；`LV_USE_FREETYPE` |
| **tiny_ttf** | 轻量 TTF | `lv_tiny_ttf_create_file(path,size)` / `create_data()`；`lv_tiny_ttf_set_size()`；比 FreeType 小；`LV_USE_TINY_TTF` |
| **QR code** | 二维码生成 | `lv_qrcode_create(parent, size, dark, light)` + `lv_qrcode_update(qr, data, len)`；基于 qrcodegen；`LV_USE_QRCODE` |
| **FFmpeg** | 图片/视频解码 | `lv_ffmpeg_init()`、`lv_ffmpeg_player_create()` + `set_src/set_cmd`（START/PAUSE/STOP/RESUME）；可播视频作控件背景；`LV_USE_FFMPEG` |
| **RLottie** | Lottie 动画 | 矢量动画渲染；`LV_USE_RLOTTIE` |

**中文字体方案对比**（板端做中文界面必看）：
1. **离线子集**（推荐嵌入式）：`lv_font_conv` 把所需汉字生成 C 数组，`LV_FONT_*` 引入——体积可控、无运行时依赖。
2. **tiny_ttf**：运行时加载 TTF 文件，改动字号方便，体积比 FreeType 小。
3. **FreeType**：功能最全（任意字号/粗细），体积最大，适合有外部存储的 Linux（RV1126B 可用）。

---

## 八、Others 其他模块

| 模块 | 用途 | 关键 API |
|---|---|---|
| **Snapshot** | 屏幕截图为图像 | `lv_snapshot_take(obj, cf)` 返回 `lv_img_dsc_t`；可设已有 buffer；用完 `lv_img_buf_free()` |
| **Monkey** | 自动化测试（随机触摸/按键/编码器输入） | `lv_monkey_config_init()` + `lv_monkey_create(&cfg)`；`set_enable`；烧机/稳定性测试利器 |
| **Messaging** | 松耦合消息总线 | `lv_msg_init(id, name)`、`lv_msg_send(id, payload)`、`lv_msg_subscribe(id, cb, user_data)`、`lv_msg_subscribe_obj(id, obj, ...)`；跨模块解耦（如传感器数据→多个 UI 控件） |
| **Grid navigation** | 遥控器/键盘方向键导航 | `lv_gridnav_add(cont, ctrl)`（`LV_GRIDNAV_CTRL_ROLLOVER/SCROLL_FIRST`）；配合 group 用 |
| **Fragment** | 屏幕/应用切换管理（v8.3+） | 类似 Android Fragment 的生命周期管理 |
| **imgfont** | 图片字体（emoji 等） | `lv_imgfont_create()` 注册图片字体引擎 |
| **IME pinyin** | 拼音输入法 | 中文输入候选；`LV_USE_IME_PINYIN` |

---

## 九、Examples 官方示例索引

`examples.txt`（6 万行）是官方全部示例代码，按主题索引如下，写界面时直接抄对应示例改：

| 主题 | 示例数 | 内容 |
|---|---|---|
| Get started | 3 | 按钮+标签+点击事件 / 从零建按钮样式 / 滑块+标签 |
| Styles | 15 | size/background/border/outline/shadow/image/text/line 样式、transition、多样式、local style、部件+状态、扩展主题、opacity&transform |
| Animations | 3 | 事件启动动画 / playback / timeline |
| Events | 3+ | 按钮点击、多事件处理、事件冒泡 |
| Layouts | 12 | flex 6 + grid 6 |
| Widgets | 每个控件 1~6 个 | 见 6.2/6.3 各控件页 Example 段 |
| Porting | — | 见各 porting 页 |
| 3rd party | 各 1~2 | png/gif/freetype/qrcode/ffmpeg/tiny_ttf |
| Others | 各 1~4 | snapshot/monkey/msg/gridnav |

**用法**：示例源码在 SDK 的 `lvgl-8.4.0/examples/` 下（`lv_example_<主题>_<n>.c`），板端 buildroot 编译产物里也有；PC 模拟器里可直接跑。

---

## 十、API 速查总表

按功能归类常用 API（完整列表见各页 API 段或 `lvgl.h`）：

```text
初始化/心跳    lv_init  lv_tick_inc  lv_timer_handler  lv_timer_handler_run_in_period  lv_deinit
显示移植       lv_disp_draw_buf_init  lv_disp_drv_init  lv_disp_drv_register  lv_disp_flush_ready
              lv_disp_flush_is_last  lv_disp_drv_update  lv_disp_set_default  lv_disp_load_scr
输入移植       lv_indev_drv_init  lv_indev_drv_register  lv_indev_set_group  lv_indev_set_cursor
对象           lv_obj_create  lv_obj_del  lv_obj_del_async  lv_obj_clean  lv_obj_set_size/pos/align/center
              lv_obj_add_flag/clear_flag  lv_obj_add_state/clear_state  lv_obj_add_style
              lv_obj_move_foreground  lv_obj_set_parent  lv_obj_update_layout
屏幕           lv_scr_act  lv_scr_load  lv_scr_load_anim  lv_layer_top  lv_layer_sys
样式           lv_style_init  lv_style_set_<prop>  lv_obj_add_style  lv_obj_set_style_<prop>
              lv_style_transition_dsc_init  lv_disp_set_theme
事件           lv_obj_add_event_cb  lv_event_get_code/target/current_target/user_data
              lv_event_send  lv_event_stop_bubbling  lv_event_register_id
动画           lv_anim_init  lv_anim_set_var/exec_cb/values/time/path_cb  lv_anim_start
              lv_anim_del  lv_anim_timeline_create/add/start
定时器         lv_timer_create  lv_timer_set_period  lv_timer_pause/resume  lv_timer_del
              lv_timer_ready  lv_timer_reset  lv_async_call
布局           lv_flex_init  lv_obj_set_flex_flow/flex_align/flex_grow
              lv_grid_init  lv_obj_set_grid_dsc_array/grid_cell  lv_grid_fr
颜色图像       lv_color_hex  lv_color_mix  lv_palette_main  lv_img_create  lv_img_set_src
              lv_img_set_angle/zoom  lv_img_cache_set_size
字体文本       lv_label_create  lv_label_set_text/text_fmt  lv_style_set_text_font
              lv_font_load  lv_tiny_ttf_create_file  lv_ft_font_init
文件系统       lv_fs_drv_init  lv_fs_drv_register  lv_fs_open/read/seek/close
第三方         lv_png_init  lv_gif_create  lv_qrcode_create  lv_ffmpeg_player_create
              lv_monkey_create  lv_msg_send/subscribe  lv_snapshot_take
```

---

## 附：本笔记与板端的对应关系

| 官方文档概念 | 板端 SDK 对应文件 |
|---|---|
| Display interface（3.2） | `app/lvgl_demo/lvgl8/lv_port_disp.c` + DRM/KMS 提交 |
| Input device（3.3） | `app/lvgl_demo/lvgl8/lv_port_indev.c` + `evdev.c` + `key.c` |
| Tick（3.4） | `sys/timestamp.c` / 主程序定时器线程 |
| Timer handler（3.5） | `lv_demo/main.c` 主循环 |
| OS/互斥（3.6） | 板端单线程主循环；接 RTSP 多线程时需加锁 |
| Logging（3.7） | `sys/trace.c` |
| Widgets/Styles（四/六） | `gallery/`、`rk_demo/` 各 UI 源码；`lvgl-8.4.0/demos/` |
| Examples（九） | SDK `lvgl-8.4.0/examples/` |

> 下一步：SDK 源码解析笔记将逐行拆解 `lv_port_disp.c`/`lv_port_indev.c`/`lv_demo/main.c`，把本章概念落到具体代码行号上。

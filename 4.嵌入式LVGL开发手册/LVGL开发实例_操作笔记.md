# LVGL 开发实例 操作笔记（正点原子 ATK-DLRV1126B V1.1）

> **手册来源**：https://alientek.yuque.com/nfzuim/tsl6qb/rk5ptpva4vuiuc3k （V1.1，2025.12.10 适配 RV1126B）
> **性质**：这是**图形应用层**手册，不写内核驱动——它站在驱动手册第 10 章（Display）的 framebuffer/DRM 之上，用 LVGL v8.4 画 UI。
> **状态**：✅ 环境已双端实测就绪（2026-11-28）；⏳ 例程包待从网盘下载；⏳ 所有涉及屏幕的操作待接屏后执行
> **本次实测环境**：板 192.168.1.104 / Ubuntu 192.168.1.103（家庭网络）

---

## 1. 文档讲了什么（3 章速览）

| 章 | 内容 | 性质 |
|---|---|---|
| 第 1 章 | LVGL 简介、SDK 里的库配置、启动脚本、设为默认启动 | 配置类（改 init.d） |
| 第 2 章 | 第一个 LVGL 项目：装交叉编译器 → 项目模板 → 交叉编译 → 推板运行 | **实操主线** |
| 第 3 章 | 02_lvgl_button_led：LVGL 按钮控制板载 LED | GUI↔硬件联动示例 |

学习资源（手册 1.3~1.5）：
- SDK 内置 PDF：`<SDK>/docs/cn/Linux/Graphics/Rockchip_Developer_Guide_Linux_LVGL_CN.pdf` ✅ 实测存在
- 官方在线文档：https://docs.lvgl.io/8.4 （与板端 v8.4 配套，看控件/样式/代码首选）
- B 站视频：BV1CG4y157Px（STM32 版，部件与编程思想部分通用，看 1~2、15~64 讲）

## 2. 环境实测（2026-11-28，全部通过）

### 板端（192.168.1.104）

| 检查项 | 实测结果 | 意义 |
|---|---|---|
| `/usr/lib/liblvgl.so`（1.68MB）+ `/usr/lib/liblv_drivers.so` | ✅ 存在（2026-04-25，随出厂 rootfs） | 1.2 节：SDK 已把 LVGL v8.4 编成动态库，项目只需链接 |
| `/usr/bin/lv_demo`（46968 字节） | ✅ 存在 | 出厂 LVGL 音乐播放器 demo 可执行文件 |
| `/etc/init.d/S10lv_demo` | ✅ 存在，`lv_demo &` 被 `#` 注释（打印 disabled by default） | 1.6 节：LVGL 默认不启动 |
| `S49weston` + `S50systemui` | ✅ 都在 `/etc/init.d/`，ps 实测 **weston + systemui 正在运行** | 1.6 节冲突场景成立：现在 Qt(weston/systemui) 占屏 |
| `/dev/fb0` + `/dev/dri/card0、renderD128` | ✅ 存在 | 显示通路就绪（DSI-1 接口，接屏后 status=connected） |

### Ubuntu（192.168.1.103）

| 检查项 | 实测结果 | 意义 |
|---|---|---|
| `buildroot/configs/alientek_rv1126b_defconfig` | ✅ 含 `#include "gui/lvgl.config"` | LVGL 已进 buildroot 配置 |
| `buildroot/package/lvgl/` | ✅ 有 lvgl + lv_drivers 两个包 | buildroot 层面的库来源 |
| `buildroot/dl/lvgl/lvgl-8.4.0.tar.gz` | ✅ 存在 | **版本实证：8.4.0**，与手册 1.2 一致 |
| `output/alientek_rv1126b/target/usr/lib/` | ✅ liblvgl.so + liblv_drivers.so 已产出 | SDK 编过，target 有现成库 |
| 工具链 sysroot | ✅ `sysroot/usr/include/lvgl/` 头文件 + `sysroot/usr/lib/liblvgl.so` + `lvgl.pc` | **交叉编译 LVGL 项目开箱即用**，2.1 的"装交叉编译器"你已完成 |
| `<SDK>/docs/.../Rockchip_Developer_Guide_Linux_LVGL_CN.pdf` | ✅ 存在 | 官方参考文档 |

### 缺口

- ❌ **例程包不在本地**：`01_lvgl_button`、`02_lvgl_button_led` 在网盘 **A盘-基础资料/程序源码/lvgl开发实例/**，需要先下载
- ⏳ 屏幕未接：所有"看界面"的操作（跑 demo、跑项目）都依赖 MIPI 屏

## 3. 操作路径 A：体验出厂 LVGL demo（1.6 节）✅ 2026-11-28 板测通过

> ⚠️ 改变开机状态的操作。**必须接屏才能看到效果**；恢复方法在下面，可随时还原。

```bash
# TARGET（板端）：
# ① 让 LVGL 启动：去掉 S10lv_demo 里的注释
sed -i 's/#lv_demo &/lv_demo \&/' /etc/init.d/S10lv_demo
cat /etc/init.d/S10lv_demo | grep lv_demo   # 确认变成 lv_demo &

# ② 把 Qt/weston 的启动脚本移出 /etc/init.d/（移到 / 根目录，不删）
mv /etc/init.d/S49weston /
mv /etc/init.d/S50systemui /
sync          # init.d 在 rootfs 分区，必须 sync 落盘，否则重启丢失

# ③ 重启
reboot
```

**预期现象**：重启后不再进 Qt 桌面，屏幕显示 **LVGL 官方音乐播放器**界面（模拟 demo，无实际功能）。

> ✅ **2026-11-28 实测记录**：批 A1~A2 全部走通，音乐播放器正常显示、触摸可点。补充发现：①触摸内核注册名是 **`ts_goodix`**（event1），grep `gt911` 搜不到，要搜 `goodix`；②接屏后 GT911 自动上线（I2C 1-0014，Goodix-TS 驱动），同时验证了驱动手册第 7 章的 I2C 实验；③板端还有其他 S49/S50 服务（chronyd/ntp/nginx/sshd 等），grep 'S49|S50' 核对时别误判。

**恢复原状**（想回到 Qt 桌面时）：

```bash
# TARGET：
sed -i 's/^lv_demo &/#lv_demo \&/' /etc/init.d/S10lv_demo
mv /S49weston /etc/init.d/
mv /S50systemui /etc/init.d/
sync && reboot
```

## 4. 操作路径 B：设 LVGL 为出厂默认（1.7 节）⏳ 可选，属烧写类

思路 = 把路径 A 的改动**固化进 buildroot 的 fs-overlay**，以后每次烧写/重编 rootfs 都自带：

```bash
# HOST（Ubuntu）：
cd ~/atk_dlrv1126b_linux6.1_sdk/buildroot

# ① 打开 fs-overlay 里 S10lv_demo 的注释（同路径 A 的 sed，或手动编辑）
sed -i 's/#lv_demo &/lv_demo \&/' board/alientek/atk-dlrv1126b/fs-overlay/etc/init.d/S10lv_demo

# ② fs-overlay 里没有 S49weston，从编译产物拷进来再注释掉启动
cp output/alientek_rv1126b/target/etc/init.d/S49weston board/alientek/atk-dlrv1126b/fs-overlay/etc/init.d/
# 然后编辑该文件注释掉启动行；fs-overlay 里已有 S50systemui，同样注释启动行

# ③ 重编 rootfs
cd ~/atk_dlrv1126b_linux6.1_sdk && ./build.sh rootfs
```

> 📌 **fs-overlay 机制解析**：buildroot 打包 rootfs 时，会把 `board/<厂商>/<板>/fs-overlay/` 目录**整个覆盖到目标 rootfs 上**——放进去的任何文件都会原样出现在板端。这是 buildroot 定制出厂文件系统的标准手法，比"烧写后手动改板子"可维护得多（改动进了版本管理，重烧不丢）。⚠️ 前提：必须先编译过一次 SDK 才有 output/target 里的 S49weston 可拷（✅ 你已满足）。

## 5. 操作路径 C：第一个 LVGL 项目（第 2 章）⏳ 待下载例程包

### 5.1 前提盘点（已全部满足 ✅）

- 交叉编译器：`/opt/atk-dlrv1126b-toolchain/` ✅（2.1 节的安装步骤可跳过）
- 工具链 sysroot 里有 lvgl 头文件 + liblvgl.so + lvgl.pc ✅（项目链接库直接可用）

### 5.2 获取例程

从网盘 **A盘-基础资料/程序源码/lvgl开发实例/** 下载整个目录（含 `01_lvgl_button`、`02_lvgl_button_led` 和公共目录），传到 Ubuntu，例如 `~/lvgl/`。

### 5.3 建自己的项目（模板法）

```bash
# HOST（Ubuntu）：
cd ~/lvgl
cp -r 01_lvgl_button test          # 以 01_lvgl_button 为模板拷一份
```

要改/不改的目录（手册原文规则）：

| 目录 | 动作 | 原因 |
|---|---|---|
| `01_lvgl_button`（模板根） | 改名 `test`，改里面的 `main.c` | **你的代码全写在 main.c** |
| `CMakeLists.txt` | 把 `project(01_lvgl_button)` 改成 `project(test)` | 项目名必须同步 |
| `common/` `lvgl8/` `sys/` | **不动** | 瑞芯微适配公共代码（详见第 7 节解析），每个项目必须包含 |

### 5.4 交叉编译

```bash
# HOST（Ubuntu），进入 test 项目目录后（具体构建命令以项目内脚本/CMakeLists 为准，拿到例程后核对）：
mkdir -p build && cd build
cmake .. && make
file test            # 预期：ELF 64-bit LSB executable, ARM aarch64
```

### 5.5 推板运行 ⏳ 待接屏

```bash
# HOST：
scp test root@192.168.1.104:/userdata/
# TARGET：
cd /userdata
du -s test; sync     # 手册强调：核对大小与主机一致 + sync 落盘，防传输不完整
./test
```

> ⚠️ 手册两个初学者坑写进了原文：**传输后 `du -s` 核对大小**（二进制传一半运行必挂）、**每次传输后 `sync`**。另外运行前要先按路径 A 关掉 weston/systemui 占屏，否则 LVGL 画面会被桌面覆盖。

## 6. 第 3 章 02_lvgl_button_led（项目介绍）

智能家居控制面板风格：**按钮与屏幕同大小，点击控制板载 LED**。手册说 LVGL 与硬件交互的代码在 52~109 行。

⏳ 源码未拿到（例程包待下载），拿到后按第 3 章惯例补逐行解析。按手册描述 + LVGL 典型写法，预期结构是：

```c
// 典型模式（示意，非原文）：
lv_obj_add_event_cb(btn, btn_event_cb, LV_EVENT_CLICKED, NULL);
static void btn_event_cb(lv_event_t *e) {
    // 回调里直接写 sysfs 控制 LED：
    // echo 到 /sys/class/gpio/gpio21/value（work LED，见驱动手册第 6 章）
    // 或 /sys/class/leds/work/brightness
}
```

**与驱动手册的呼应点**：这里 GUI 点亮的 LED 就是第 6 章那个 work LED（gpio0 RK_PC5 = 编号 21）——应用层不碰寄存器，只写 sysfs，内核 LED 驱动代劳。这正是"分层"的实例：**LVGL(GUI) → 应用写 sysfs → 内核 LED 驱动 → GPIO 硬件**。

## 7. 深度解析

### 7.1 为什么 LVGL 和 weston/systemui 会"抢屏"（1.6 节冲突的根因）

- **weston 是 Wayland 合成器**：启动时成为 `/dev/dri/card0` 的 **DRM master**，对显示管线的访问是独占的；systemui（Qt demo）跑在 weston 之上。
- **LVGL 走的是 fbdev 路径**（`/dev/fb0`，lv_drivers 的 fb 适配）：fb0 在内核里最终也映射到同一显示控制器。weston 活着时，LVGL 写进 fb 的内容会被合成器每帧覆盖/抢占，于是出现手册说的"显示 1~2 秒后与 Weston 抢屏"。
- 结论：**fbdev 应用与 DRM 合成器互斥**，跑 LVGL 必须先让 weston/systemui 退出舞台——这就是 1.6 移走两个 S 脚本的原因。

### 7.2 init.d 的 S?? 序号机制（S10/S49/S50 为什么这么排）

出厂 rootfs 是 BusyBox 风格 rcS：开机时**按文件名字典序**依次执行 `/etc/init.d/S??*`。序号 = 启动优先级：

```
S10lv_demo   → 很早（LVGL 默认被注释，所以不生效）
S49weston    → 显示栈起来（合成器）
S50systemui  → Qt demo 最后跑
```

想让谁开机启动，就"留下它的 S 脚本并确保脚本里没有注释"；想让谁不启动，要么移走脚本（路径 A，可逆）要么在 fs-overlay 里注释（路径 B，固化）。**注意脚本必须 `sync`**——/etc/init.d 在 rootfs 分区，掉电前不 sync 改动会丢。

### 7.3 S10lv_demo 脚本逐行解析（板端实测原文）

```sh
#! /bin/sh                 # shebang：sh 解释执行
start() {
    echo "Starting lv_demo..."
    #lv_demo &              # ← 真正的启动行，被注释 = 出厂禁用；去掉 # 即启用
    echo "lv_demo is disabled by default"
}
case "$1" in               # rcS 传入的参数：开机时是 start
  start) start ;;
  *) echo "Usage: $0 {start}"; exit 1 ;;
esac
exit $?
```

要点：`lv_demo &` 的 **`&` 是后台运行**——init 脚本不能阻塞，否则开机卡在这里。`lv_demo` 本体在 `/usr/bin/lv_demo`（实测 46968 字节），链接的就是 1.2 节那两个 .so。

### 7.4 项目模板结构：为什么只写 main.c 就能跑

模板 = `01_lvgl_button` + 三个公共目录，角色分工：

| 目录 | 角色 | 解析 |
|---|---|---|
| `lvgl8/` | LVGL 库的**构建胶水** | 不重新编译 LVGL 源码（那两个 .so 已由 buildroot 产出），只负责让工程找到头文件和链接库。交叉编译时真正起作用的是工具链 sysroot：`sysroot/usr/include/lvgl/`（头文件）+ `sysroot/usr/lib/liblvgl.so`（库）+ `lvgl.pc`（pkg-config 元数据）——三者实测齐全 |
| `sys/` | 板级显示/输入适配 | 基于lv_drivers：fbdev 打开 `/dev/fb0` 并 flush、evdev 读触摸/按键输入，把 LVGL 的 `disp_drv/indev_drv` 挂到 Linux 设备上 |
| `common/` | Rockchip 公共代码 | 显示通路初始化等跨项目共享部分 |
| `main.c` | **唯一要写的文件** | `lv_init()` → 注册显示/输入驱动 → 创建控件 → `lv_timer_handler()` 循环 |

**预编库 vs 源码编译的取舍**：手册把 LVGL 编成 .so 放进 rootfs，项目只链接——好处是每个项目编译只要几秒、rootfs 里所有 LVGL 程序共享一份库；代价是库版本被 SDK 锁死在 8.4。对学习和产品定制这是合理选择，也是"buildroot 出库、项目出应用"的典型分层。

### 7.5 LVGL v8 心智模型（写 main.c 前只需要这一段）

- **一切皆对象**（`lv_obj_t`）：按钮、标签、开关都是 `lv_obj_create(parent)` 派生 + `lv_xxx_set_...` 配属性。
- **事件回调驱动**：`lv_obj_add_event_cb(obj, cb, LV_EVENT_CLICKED, user_data)`——第 3 章点 LED 就是在回调里写硬件。
- **两个"心跳"**：显示驱动注册后，LVGL 靠周期调用 `lv_timer_handler()` 处理渲染/输入/动画；渲染结果经 `flush_cb` 写进 fb0。**在 Linux 上这就是一个普通 main 循环，不需要 RTOS 任务**。
- 输入链路：触摸 → evdev → `indev_drv.read_cb` → LVGL 事件。**没接触摸屏时界面能显示但点不动**（本板 GT911 走 I2C，见驱动手册第 7 章）。

## 8. 已知坑汇总

| 坑 | 说明 |
|---|---|
| 抢屏 | 不关 weston/systemui 就跑 LVGL → 画面被覆盖（1.6 根因见 7.1） |
| 传输不完整 | 二进制拷一半运行必挂 → `du -s` 核对大小 + `sync` |
| 改 init.d 不 sync | rootfs 分区掉电丢改动 |
| fs-overlay 没有 S49weston | 必须先编译过 SDK，再从 output/target 拷入 fs-overlay（1.7） |
| 触摸不可用 | 未接屏/未接触摸时 demo 只能看不能点；GT911 依赖 I2C1-0014（驱动手册第 7 章） |
| 库版本锁定 | 链接 SDK 预编 .so = 锁定 LVGL 8.4，官方文档要看 8.4 版（docs.lvgl.io/8.4） |

## 9. 待办清单

- [x] ~~接 MIPI 屏后：跑路径 A 体验出厂音乐播放器 demo~~ ✅ 2026-11-28 通过（音乐播放器正常、触摸可点）
- [ ] 批 A3 恢复 Qt 桌面（或保留 LVGL 自启，二选一）
- [ ] 从网盘下载 **A盘-基础资料/程序源码/lvgl开发实例/**（01_lvgl_button + 02_lvgl_button_led + 公共目录），传 Ubuntu
- [ ] 按第 5 节流程交叉编译自己的 test 项目并板端运行（跑完把输出/现象发我，回填笔记）
- [ ] 02_lvgl_button_led 拿到源码后补逐行解析（对齐第 3 章规格）
- [ ] （可选）路径 B 固化默认启动 + `./build.sh rootfs`

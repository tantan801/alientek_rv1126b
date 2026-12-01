# ATK-DLRV1126B 嵌入式驱动开发手册 第1~3章 — 驱动开发准备/内核源码/字符设备驱动 操作笔记

> **来源**（正点原子语雀）：
> - [第一章 Linux驱动开发准备工作](https://alientek.yuque.com/nfzuim/tsl6qb/grabs3dpu56hp6xb)
> - [第二章 内核源码基础使用说明](https://alientek.yuque.com/nfzuim/tsl6qb/cd1wcatim6pwvtvf)
> - [第三章 嵌入式Linux内核驱动基础](https://alientek.yuque.com/nfzuim/tsl6qb/hfvf2aos235i3p3b)
> **整理日期**：2026-11-27　**标注**：【原文】=手册内容；【补充】=我的整理；【✅实测】=2026-11-27 SSH 实测结果
> **状态**：✅ 环境已实测就绪（SDK 已解压且编译过、板端四个模块命令齐全）；✅ 第 2 章 menuconfig 心跳灯实验已实测完成（CONFIG_LEDS_GPIO 已禁用，2026-11-27）；下一步 = 第 3 章 chrdevbase 实验

---

## 0. 我的驱动开发环境速查【✅实测 2026-11-27】

| 项 | 值 |
|---|---|
| Ubuntu | `alientek@172.18.30.212`（密码 1234），x86_64，磁盘 338G 可用 |
| 板子 | `root@172.18.152.155`（密码 root），ATK-DLRV1126B |
| 板端内核 | **6.1.141**（`#14 SMP Sat Apr 25 15:31:04 CST 2026`，与 SDK v1.2.2_20260425 配套） |
| SDK 位置 | `~/atk_dlrv1126b_linux6.1_sdk/`（已解压、**已编译过**：`kernel/.config` 和 `arch/arm64/boot/Image` 都在） |
| 内核源码 | `~/atk_dlrv1126b_linux6.1_sdk/kernel` → 软链接到 `kernel-6.1`（6.1.141） |
| defconfig | `kernel/arch/arm64/configs/alientek_rv1126b_defconfig`（另有 ipc 版） |
| 设备树 | `kernel/arch/arm64/boot/dts/rockchip/rv1126b-alientek*.dts`（mipi1080x1920/mipi720x1280 等） |
| **buildroot 工具链（GCC 13.4.0）** | `/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-gcc` ✅（**编内核、驱动、AI 例程统一用它**——2026-11-27 编译实证，见第 3 章笔记第 10 节纠错） |
| SDK 内置 arm-10.3（GCC 10.3） | `<SDK>/prebuilts/gcc/linux-x86/aarch64/gcc-arm-10.3-*/bin/aarch64-none-linux-gnu-gcc` ⚠️ 存在但**不能用来编驱动**（版本低于编内核的 13.4.0，报 `-ftrivial-auto-var-init=zero` 不识别） |
| 板端模块目录 | `/lib/modules/6.1.141/` ✅（modules.dep 等齐全） |
| 板端模块命令 | `depmod / modprobe / insmod / rmmod` 四个全在 ✅ |
| 传输方式 | 手册用 adb，**我统一用 scp**（Ubuntu↔板、Windows↔板都通），Ubuntu 未装 adb（不影响） |

**工具链统一用 buildroot 13.4.0**（2026-11-27 纠错，早期"驱动用 arm-10.3"的结论是错的）：
- 内核、驱动模块、AI 例程 demo **统一用** `/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-`；
- 原因：这份 kernel 6.1.141 就是 buildroot GCC 13.4.0 编的，驱动必须用同一个编译器；SDK 里的 arm-10.3 版本太低编不过（详见第 3 章笔记第 10 节证据）。

---

## 1. 第1章 Linux驱动开发准备工作【原文+实测】

### 1.1 根文件系统确认【原文】

- 编译出的驱动模块放板端 `/lib/modules/6.1.141/`（6.1.141 = 内核版本号）【✅实测：目录存在且 modules.dep/alias 等齐全】
- 必须存在的 4 个命令：`depmod`（生成依赖）、`modprobe`（智能加载）、`insmod`（手动加载）、`rmmod`（卸载）【✅实测：四个全在】

### 1.2 文件传输【原文用 adb → 补充：用 scp】

```bash
# 手册原文流程：Ubuntu adb push 文件 → 板 /lib/modules/6.1.141/
# 我的替代（不需要 USB OTG，网络直推）：
scp chrdevbase.ko root@172.18.152.155:/lib/modules/6.1.141/
```

【✅实测】Ubuntu 未装 adb，但不影响——scp 全程可替代（第 7~11 章已这么用）。

### 1.3 交叉编译器【原文+实测】

- 编译驱动用 **buildroot 工具链**（与编内核/AI 例程同一套）：`/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-`【✅2026-11-27 编译实证】
- ⚠️ 早期笔记写的是 SDK 内置 arm-10.3，**已推翻**：实测它编不过这份内核（GCC 10.3 不识别 `-ftrivial-auto-var-init=zero`），详见第 3 章笔记第 10 节。

---

## 2. 第2章 内核源码基础使用说明【原文摘编+实测】

### 2.1 内核源码目录【原文速记表】

常用五子目录（详细对照见手册表格）：`drivers`（驱动源码）、`arch`（架构相关，arm64 的 defconfig 和 dts 都在这）、`include`（内核头文件）、`Documentation`、`Makefile/Kbuild`（编译系统入口）。

### 2.2 编译内核【原文+实测路径】

```bash
# HOST（Ubuntu），SDK 顶层目录：
cd ~/atk_dlrv1126b_linux6.1_sdk
./build.sh                                    # 全量编译（新终端需先 ./build.sh lunch 选配置）
./build.sh kernel                             # 单编内核（前提：SDK 已完整编译过一次）
# 产物：kernel/arch/arm64/boot/Image + rockdev/ 下的 boot.img
# 设备树：kernel/arch/arm64/boot/dts/rockchip/rv1126b-alientek*.dts
```

【✅实测】SDK 已编译过（kernel/.config、boot/Image 都在），首次单编内核可直接跑。

### 2.3 内核模块 vs 编译进内核【原文要点】

- 模块（.ko）：动态加载卸载、独立开发、省内存、**开发调试首选**；
- 内建（y）：启动必需（根文件系统/网络启动）、性能、安全场景；
- 管理命令：`lsmod`（= /proc/modules 格式化输出）、`insmod`/`rmmod`/`modprobe`【✅实测：板端出厂已加载 8733bu（WiFi）、rtk_btusb（蓝牙）等模块】

### 2.4 menuconfig 与配置文件【原文核心流程 + ✅实测 2026-11-27】

**defconfig 与 .config 的关系**：
```
alientek_rv1126b_defconfig（预设模板，在 arch/arm64/configs/）
        │ make ARCH=arm64 alientek_rv1126b_defconfig
        ▼
.config（实际编译输入，在内核源码根目录）
        │ make ARCH=arm64 menuconfig 修改 → Save
        ▼
make ARCH=arm64 savedefconfig → 手动覆盖回 defconfig（固化默认配置）
```

**menuconfig 操作速记**：`Y`=内建 `<*>`、`M`=模块 `<M>`、`N`=禁用、`空格`=循环切换、`/`=搜索、`?`/`h`=帮助、`Esc Esc`=退出；终端至少 19 行×80 列。

#### 实操流程（✅ 已按此流程实测走通）

**① 进菜单**（已编译过、`.config` 已存在，直接进，**不需要**先跑 defconfig）：

```bash
# HOST（Ubuntu）
cd ~/atk_dlrv1126b_linux6.1_sdk/kernel
ls -l .config                       # 先确认配置文件在
make ARCH=arm64 menuconfig
```

**② `/` 搜索直达**（不要一层层翻菜单）：

- 按 `/` → 输入 `LEDS_GPIO` 回车
- 搜索结果里每项前面有编号（如 `12)`），**直接按数字键**光标自动跳到该项所在菜单
- 路径：`Device Drivers → LED Support → LED Support for GPIO connected LEDs`

**③ 改值**（在配置列表界面，不是帮助页！）：

| 按键 | 效果 | 适用 |
|---|---|---|
| `N` | `[ ]` / `<>` 禁用 | 关闭心跳灯，一次到位 |
| `M` | `<M>` 模块 | 开发调试常用 |
| 空格 | `*`→`M`→空 循环 | 慢慢看变化 |

**④ 保存**：移到底部 `< Save >` 回车 → 保持默认 `.config` 回车 → `< Exit >` 退出（`Esc Esc` 退出时问 "Do you wish to save..."，选 `< Yes >`）。

**⑤ 核对改动落到 .config**（验收标准）：

```bash
grep -n "LEDS_GPIO" .config
# 禁用成功：# CONFIG_LEDS_GPIO is not set
# 模块成功：CONFIG_LEDS_GPIO=m
# 内建：    CONFIG_LEDS_GPIO=y
```

【✅实测 2026-11-27】已将 `CONFIG_LEDS_GPIO` 改为禁用（`is not set`）并保存成功。

**⑥ 想让改动在板子上生效**（可选，改设备状态操作，默认不做）：

```bash
# HOST
cd ~/atk_dlrv1126b_linux6.1_sdk && ./build.sh kernel   # 重编内核 → rockdev/boot.img
# 烧写 boot.img 后板端验证：
# TARGET: cat /sys/class/leds/*/trigger   # 触发器列表看 heartbeat 是否还在
```

#### 心跳灯的两个配置项（别混）

| 配置项 | 位置 | 作用 |
|---|---|---|
| `CONFIG_LEDS_GPIO` | Device Drivers → LED Support | GPIO LED 驱动本身（关了 = LED 彻底不亮，效果最直观，手册实验用它） |
| `CONFIG_LEDS_TRIGGER_HEARTBEAT` | Device Drivers → LED Support → LED Trigger support | 心跳触发器（关了 = LED 还能用但不再心跳闪烁） |

#### 实测踩过的坑

1. **defconfig 文件名大小写敏感**：`alientek_rv1126B_defconfig`（大写 B）会报 `Can't find default configuration`，实际是小写 `alientek_rv1126b_defconfig`；
2. **`make xxx_defconfig` 不需要跑**：它作用是"用模板重新生成 .config"，.config 已存在时直接 menuconfig 即可；
3. **`?`/`h` 打开的是帮助页**（显示 Symbol/Type/Location 信息），在这个页面改不了配置，先 `Esc` 退出再改；
4. **改实验配置后要恢复**：下次全量编译前把 `LEDS_GPIO` 改回原值（原值 `=y`），或直接 `make ARCH=arm64 alientek_rv1126b_defconfig` 重置（⚠️ 会丢掉 .config 里其他手改项）；
5. **要固化回 defconfig** 才跑 `make ARCH=arm64 savedefconfig` → `cp defconfig arch/arm64/configs/alientek_rv1126b_defconfig`。

---

## 3. 第3章 嵌入式Linux内核驱动基础【原文摘编】

### 3.1 理论要点（第一遍了解，写驱动时回头查）

- **分层思想**：硬件层→驱动层→内核层→中间件层→应用层→UI层；
- **用户空间 vs 内核空间**：用户程序不能直接碰硬件；交互靠**系统调用**（open/read/write/ioctl）、**/proc 和 /sys 虚拟文件系统**、信号、设备驱动、共享内存；
- **sysfs**：`/sys/devices`（设备）、`/sys/bus /sys/class /sys/block`（驱动/类）；属性文件可读写；热插拔时动态增删——第 1 章 AI 定频用的 `/sys/kernel/debug/rknpu/load` 就是这个体系的 debugfs 分支；
- **设备模型**：device / device_driver / bus_type / class 四大结构，基于 kobject（引用计数+sysfs 集成+热插拔事件），内核自动完成设备-驱动匹配（match）；
- **Platform 平台驱动**：处理"没挂在 PCI/USB 这类真实总线上的板级集成外设"（时钟/GPIO 控制器等）；设备通过**设备树**注册，驱动用 `platform_driver_register()` 注册，按 compatible/name 匹配后 probe 被调用——后面章节的实际驱动全走这条路；
- **三类设备**：字符设备（字节流，串口/LED）、块设备（扇区，硬盘）、网络设备（网卡）。

### 3.2 chrdevbase 虚拟字符设备实验（第 3 章实操核心）

> 📌 本节是最早整理的**简版骨架**（`register_chrdev` + read/write 参数）。用户实际已按**手册原版**在 Ubuntu 上手打并编译通过：驱动用 **cdev 机制**（`alloc_chrdev_region`+`cdev_init`+`cdev_add`，更规范），App 参数是**数字 `1`=读 / `2`=写**。完整可编译版本、实测纠错见独立笔记《第3章_内核驱动基础_chrdevbase实验_操作笔记.md》，以那份为准。

例程路径（手册）：开发板光盘→01、程序源码→06、Linux 驱动例程→01_chrdevbase（本地资料盘暂无此目录，源码按手册手打即可，我在下面给出）。

**设备行为**：两个 100 字节缓冲区（readbuf/writebuf），应用 open→read/write→close。

#### ① 驱动 `chrdevbase.c` 核心骨架【补充整理，与手册一致】

```c
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/uaccess.h>      // copy_to_user / copy_from_user

#define CHRDEVBASE_MAJOR 0      // 0=动态申请设备号
#define CHRDEVBASE_NAME  "chrdevbase"

static char readbuf[100];  static char writebuf[100];
static char kernelbuf[100]; // 测试用内核态缓冲区

static int chrdevbase_open(struct inode *inode, struct file *filp) { /* 打印 */ return 0; }
static int chrdevbase_release(struct inode *inode, struct file *filp) { return 0; }
static ssize_t chrdevbase_read(struct file *filp, char __user *buf, size_t cnt, loff_t *ppos)
{   // 内核态 → 用户态 必须用 copy_to_user
    return copy_to_user(buf, kernelbuf, cnt) == 0 ? cnt : -EFAULT;
}
static ssize_t chrdevbase_write(struct file *filp, const char __user *buf, size_t cnt, loff_t *ppos)
{   // 用户态 → 内核态 必须用 copy_from_user（不能直接 memcpy 用户指针！）
    return copy_from_user(kernelbuf, buf, cnt) == 0 ? cnt : -EFAULT;
}

static const struct file_operations chrdevbase_fops = {
    .owner   = THIS_MODULE,
    .open    = chrdevbase_open,
    .release = chrdevbase_release,
    .read    = chrdevbase_read,
    .write   = chrdevbase_write,
};

static int __init chrdevbase_init(void)
{   // ① 动态申请设备号 ② cdev 初始化并注册 ③ 打印主设备号（mknod 要用）
    return register_chrdev(CHRDEVBASE_MAJOR, CHRDEVBASE_NAME, &chrdevbase_fops) < 0 ? -1 : 0;
}
static void __exit chrdevbase_exit(void) { unregister_chrdev(CHRDEVBASE_MAJOR, CHRDEVBASE_NAME); }

module_init(chrdevbase_init);
module_exit(chrdevbase_exit);
MODULE_LICENSE("GPL");
MODULE_AUTHOR("alientek");
MODULE_INFO(intree, "Y");
```

要点：**read/write 里必须 copy_to_user / copy_from_user**（用户指针不能直接解引用）；file_operations 就是"应用层 open/read/write → 驱动函数"的映射表。

#### ② 测试 App `chrdevbaseApp.c`（用户空间）

```c
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
int main(int argc, char *argv[]) {
    int fd = open(argv[1], O_RDWR);            // ./chrdevbaseApp /dev/chrdevbase
    if (argc == 3 && !strcmp(argv[2], "read")) { char buf[100]; read(fd, buf, 100); }
    if (argc == 3 && !strcmp(argv[2], "write")) { write(fd, argv[3], strlen(argv[3]) ...); }
    close(fd);
}
```

（App 就是最普通的用户态程序，只是 open 的对象是设备文件。）

#### ③ 驱动 Makefile【补充：已按我的实际路径改好】

```makefile
CROSS_COMPILE := /opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-
CC := $(CROSS_COMPILE)gcc
KDIR := /home/alientek/atk_dlrv1126b_linux6.1_sdk/kernel    # 内核源码（软链接→kernel-6.1）
PWD := $(shell pwd)

obj-m := chrdevbase.o

all:
	$(MAKE) ARCH=arm64 CROSS_COMPILE=$(CROSS_COMPILE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
```

⚠️ 关键三点：`KDIR` 必须是**编译过一次的内核源码**（✅已满足）；`CROSS_COMPILE` 用 **buildroot 13.4.0**（`/opt/atk-dlrv1126b-toolchain/`，和编内核一致）；`ARCH=arm64` 别漏。

#### ④ 编译与板端测试全流程

```bash
# ── HOST（Ubuntu）：编译模块
mkdir -p ~/drv/01_chrdevbase && cd ~/drv/01_chrdevbase
# （放入 chrdevbase.c、chrdevbaseApp.c、Makefile 后）
make                          # 生成 chrdevbase.ko

# App 用同一套 buildroot 工具链编（aarch64）：
/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-gcc chrdevbaseApp.c -o chrdevbaseApp
file chrdevbaseApp            # 确认 ARM aarch64

# ── 推板（scp 替代 adb push）
scp chrdevbase.ko chrdevbaseApp root@172.18.152.155:/lib/modules/6.1.141/

# ── TARGET（板端）：加载 + 建节点 + 测试
cd /lib/modules/6.1.141
insmod chrdevbase.ko          # 打印主设备号（手册示例 Major=510，以实际打印为准）
lsmod | grep chrdevbase       # 确认已加载
mknod /dev/chrdevbase c <主设备号> 0     # c=字符设备；用 insmod 打印的实际主设备号
ls -l /dev/chrdevbase

./chrdevbaseApp /dev/chrdevbase read     # 读测试（内核打印 open/read/release 日志）
./chrdevbaseApp /dev/chrdevbase write    # 写测试

rmmod chrdevbase              # 卸载（/dev/chrdevbase 节点需手动删：rm /dev/chrdevbase）
```

说明：
- `mknod` 手动建节点是因为这个驱动**没有实现自动创建设备节点**（class_create/device_create）；后面章节的驱动会自动生成 /dev 节点，就不用 mknod 了；
- `modprobe chrdevbase` 也能加载（会先 depmod 处理依赖，模块必须在 /lib/modules/6.1.141 下且已跑过 `depmod`）。

---

## 4. 建议执行顺序【补充】

1. ~~环境核实~~ ✅ 已完成（见第 0 节实测表）
2. **第 3 章 chrdevbase 实验**（第一次跑通"编驱动→推板→insmod→mknod→App 测试"闭环，最重要）
3. 回板后在 menuconfig 里做一次心跳灯配置实验（改 CONFIG_LEDS_GPIO → build.sh kernel → 烧写验证），体会 defconfig↔.config↔menuconfig 三者关系
4. 往后章节按例程逐个来

## 5. 待办/待确认清单

- [ ] 资料盘 A 盘 `06、Linux驱动例程` 不在本地（手打 chrdevbase 源码即可，或回网盘下载核对）
- [ ] chrdevbase 实测（编 ko、加载、读写测试、卸载）——待执行
- [ ] 实测确认 `./build.sh kernel` 单编可用（SDK 已全编译过，理论上直接跑）
- [x] menuconfig 心跳灯实验 ✅ 2026-11-27 实测完成：`/` 搜索直达 LED Support → `N` 禁用 LEDS_GPIO → Save → `grep` 确认 `is not set`（尚未烧板验证，暂不需要）
- [ ] 实验配置恢复：下次全量编译前把 LEDS_GPIO 改回 `=y`（menuconfig 里切回 `<*>` 再 Save）

## 6. 已知注意点【补充】

- **工具链统一用 buildroot 13.4.0**：驱动/内核模块和 AI 例程 demo 都用 `/opt/atk-dlrv1126b-toolchain/`（2026-11-27 编译纠错，早期"驱动用 arm-10.3"的结论已推翻）。
- 板子换网络后 IP 变了（本次 172.18.152.155），scp 前先 ping 通；SSH host key 变更报错用 `ssh-keygen -R <IP>` 清掉旧记录。
- 手册第 1 章截图里写的 `/lib/modules/5.10.160` 是 RK3568 的路径，RV1126B 是 **6.1.141**，别照抄。
- insmod 报 `Invalid module format` 之类错误 = 工具链或 KDIR 内核版本与板端不匹配——先确认 KDIR 用的就是我这份 6.1.141 SDK。

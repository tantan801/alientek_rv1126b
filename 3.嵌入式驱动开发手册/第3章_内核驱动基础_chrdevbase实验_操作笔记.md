# ATK-DLRV1126B 嵌入式驱动开发手册 第3章 — 嵌入式Linux内核驱动基础 & chrdevbase 实验笔记

> **来源**（正点原子语雀）：[第三章 嵌入式Linux内核驱动基础](https://alientek.yuque.com/nfzuim/tsl6qb/hfvf2aos235i3p3b)
> **整理日期**：2026-11-27　**标注**：【原文】=手册内容；【补充】=我的整理
> **前置状态**：✅ 第 1~2 章已完成（环境就绪、menuconfig 实验已做，见《第1-3章》合并笔记第 0/2 节）
> **本笔记核心**：chrdevbase 虚拟字符设备实验 —— 驱动开发的第一个完整闭环（编 ko → 推板 → 加载 → 建节点 → App 测试 → 卸载）

---

## 1. 理论速记【原文摘编，第一遍了解，写驱动时回头查】

### 1.1 分层思想

硬件层 → **驱动层** → 内核层 → 中间件层 → 应用层 → UI层。
**驱动层的作用**：为上层提供统一抽象接口，让应用不关心硬件细节。我们写的 .ko 就住在驱动层。

### 1.2 用户空间 vs 内核空间

| | 用户空间 | 内核空间 |
|---|---|---|
| 谁在跑 | 应用程序 | 内核 + 驱动 |
| 权限 | 受限，不能直接碰硬件 | 完全权限 |
| 崩溃后果 | 进程挂掉 | **整个系统崩**（所以驱动代码要格外小心） |

**两者交互的 5 种机制**（ chrdevbase 实验用第 1 和第 4 种）：
1. **系统调用**：open()/read()/write()/ioctl() —— 主通道
2. 虚拟文件系统：/proc、/sys（第 2 章 menuconfig 的 NPU 定频 /sys/kernel/debug 就是 debugfs 分支）
3. 信号：内核通知进程异常事件
4. **设备驱动**：用户态通过标准文件操作接口操作设备
5. 共享内存：大量数据交换的高效方式

### 1.3 sysfs 接口

- 设备在 `/sys/devices/`，驱动在 `/sys/bus/`、`/sys/class/`、`/sys/block/`
- 属性文件可读可写，热插拔时动态增删
- 使用场景：设备管理（设 LED 状态）、系统监控（读传感器）、调试

### 1.4 驱动程序框架

- **三类设备**：字符设备（字节流：串口/LED，**本实验**）、块设备（扇区：硬盘）、网络设备（网卡）
- **设备注册接口**：字符设备 `register_chrdev()` / 块设备 `register_blkdev()`
- **模块化**：驱动编成 .ko，`insmod` 加载 / `rmmod` 卸载 / `modprobe` 智能加载（自动处理依赖）
- **设备树**：平台无关地描述硬件，不改内核代码就能改硬件配置（后续章节主战场）
- **调试**：printk 是驱动开发最常用的打印手段

### 1.5 设备模型（四大组件）

| 组件 | 结构体 | 作用 |
|---|---|---|
| 设备 | `struct device` | 描述一个硬件（位置/状态/资源） |
| 驱动 | `struct device_driver` | 名称、总线类型、probe/remove 等回调 |
| 总线 | `struct bus_type` | 连接设备与驱动，负责**匹配（match）** |
| 类 | `struct class` | 按功能组织同类设备（如所有声卡 → sound 类） |

底层靠 **kobject**：引用计数 + 层次结构 + 热插拔事件 + sysfs 集成。内核自动完成"设备来了 → 找匹配驱动 → 调 probe"，这是热插拔的原理。

### 1.6 Platform 平台驱动

- 处理**没挂在真实总线（PCI/USB）上的板级集成外设**（时钟、中断控制器、GPIO 控制器等）
- 平台设备通过**设备树**注册（启动时解析 dts → platform_device）；驱动用 `platform_driver_register()` 注册
- 匹配依据 compatible/name → 匹配成功调 probe
- 后面章节的实际驱动（LED、按键、I2C 传感器）全走这条路，chrdevbase 是它的"前置简化版"

---

## 2. chrdevbase 实验原理【原文】

**虚拟设备**：chrdevbase 不是真实硬件，是为教学引入的虚拟字符设备。
- 两个 100 字节缓冲区：**写缓冲区 writebuf**（应用 write 数据进来）、**读缓冲区 readbuf**（应用 read 数据出去）
- 应用流程：`open("/dev/chrdevbase")` → `read`/`write`（≤100 字节）→ `close`

**例程路径**（手册）：开发板光盘 → 01、程序源码 → 06、Linux驱动例程 → 01_chrdevbase（本地资料盘暂无此目录，源码手打即可，下面给出完整版）。

---

## 3. 驱动源码 chrdevbase.c（完整版，可直接编译）【补充整理，与手册一致】

```c
/* 第一部分：头文件 —— 字符设备驱动的基本内核头文件 */
#include <linux/module.h>       // 模块宏：module_init/exit、MODULE_LICENSE 等
#include <linux/kernel.h>       // printk、内核类型
#include <linux/init.h>         // __init/__exit 标记
#include <linux/fs.h>           // file_operations、register_chrdev
#include <linux/uaccess.h>      // copy_to_user / copy_from_user（内核↔用户 拷贝）

/* 第二部分：全局变量 */
#define CHRDEVBASE_MAJOR 0      // 主设备号，0 = 让内核动态分配（避免和已有设备冲突）
#define CHRDEVBASE_NAME  "chrdevbase"

static char readbuf[100];       // 读缓冲区：应用 read 时把这里的数据拷出去
static char writebuf[100];      // 写缓冲区：应用 write 的数据拷到这里

/* 第三部分：设备文件操作函数 —— 应用层 open/read/write/close 的"驱动侧实现" */
static int chrdevbase_open(struct inode *inode, struct file *filp)
{
    printk("chrdevbase: opened\n");              // 应用每次 open() 会触发这条内核日志
    return 0;
}

static int chrdevbase_release(struct inode *inode, struct file *filp)
{
    printk("chrdevbase: closed\n");              // 对应应用 close()
    return 0;
}

static ssize_t chrdevbase_read(struct file *filp, char __user *buf,
                               size_t cnt, loff_t *ppos)
{
    /* 内核态 → 用户态：必须用 copy_to_user！用户指针 buf 不能直接 memcpy/解引用
     * （用户空间指针在内核态不可信，直接访问会崩内核或埋安全漏洞） */
    sprintf(readbuf, "kernel data!");            // 填点测试数据
    if (copy_to_user(buf, readbuf, cnt)) {
        printk("chrdevbase: read failed\n");
        return -EFAULT;
    }
    printk("chrdevbase: read %zu bytes\n", cnt);
    return cnt;
}

static ssize_t chrdevbase_write(struct file *filp, const char __user *buf,
                                size_t cnt, loff_t *ppos)
{
    /* 用户态 → 内核态：必须用 copy_from_user，同理 */
    if (copy_from_user(writebuf, buf, cnt)) {
        printk("chrdevbase: write failed\n");
        return -EFAULT;
    }
    writebuf[cnt] = '\0';                        // 补结束符，方便 printk 打印
    printk("chrdevbase: write [%s], %zu bytes\n", writebuf, cnt);
    return cnt;
}

/* 第四部分：file_operations —— "应用层调用 → 驱动函数"的映射表（驱动的灵魂） */
static const struct file_operations chrdevbase_fops = {
    .owner   = THIS_MODULE,          // 防止模块在使用中被卸载
    .open    = chrdevbase_open,
    .release = chrdevbase_release,
    .read    = chrdevbase_read,
    .write   = chrdevbase_write,
};

/* 第五部分：模块入口/出口 —— insmod/rmmod 时被调用 */
static int __init chrdevbase_init(void)
{
    int ret;
    /* 注册字符设备：动态申请设备号 + 建立 chrdevbase → fops 的映射 */
    ret = register_chrdev(CHRDEVBASE_MAJOR, CHRDEVBASE_NAME, &chrdevbase_fops);
    if (ret < 0) {
        printk("chrdevbase: register failed, ret=%d\n", ret);
        return ret;
    }
    printk("chrdevbase: module loaded. Major: %d Minor: 0\n", ret);
    return 0;                        // ret>0 时即内核分配的主设备号，mknod 要用它
}

static void __exit chrdevbase_exit(void)
{
    unregister_chrdev(CHRDEVBASE_MAJOR, CHRDEVBASE_NAME);   // 注销，释放设备号
    printk("chrdevbase: module unloaded\n");
}

/* 第六部分：模块声明 —— 标准模块宏 */
module_init(chrdevbase_init);
module_exit(chrdevbase_exit);
MODULE_LICENSE("GPL");               // 必写，非 GPL 会导致部分内核接口不可用
MODULE_AUTHOR("alientek");
MODULE_INFO(intree, "Y");            // 声明为"树内模块"风格，规避 vermagic 强校验的一部分
```

**代码解析五个要点**：

1. **`file_operations` 是灵魂**：应用层 `open/read/write/close` → 内核 VFS → 查这个表 → 调你实现的 `chrdevbase_open/read/...`。写驱动 = 填这张表 + 注册它。
2. **`copy_to_user`/`copy_from_user` 是铁律**：内核态绝不能直接解引用用户空间指针（`__user` 标记就是给静态检查看的）。它们内部处理了缺页、权限检查。
3. **主设备号**：`CHRDEVBASE_MAJOR=0` 时 `register_chrdev` 返回内核动态分配的号（手册实测示例 510，每次加载可能不同），**mknod 要用这个实际值**。
4. **printk 的日志**：板端 `dmesg` 或串口终端能看到，是驱动调试的第一工具。
5. **module_init/exit**：`insmod` 走 init（注册），`rmmod` 走 exit（注销），一进一出必须配对。

---

## 4. 测试 App chrdevbaseApp.c（用户空间）【补充整理】

```c
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

/* 用法：./chrdevbaseApp /dev/chrdevbase read|write */
int main(int argc, char *argv[])
{
    int fd, ret;
    char buf[100];

    if (argc != 3) {
        printf("Usage: %s <dev> <read|write>\n", argv[0]);
        return -1;
    }

    /* ① open 设备文件 —— 普通用户态程序，只是 open 的对象是设备节点 */
    fd = open(argv[1], O_RDWR);
    if (fd < 0) {
        printf("open %s failed!\n", argv[1]);
        return -1;
    }

    /* ② 按参数读或写 */
    if (!strcmp(argv[2], "read")) {
        ret = read(fd, buf, 50);                 // 触发驱动的 chrdevbase_read
        if (ret < 0) { printf("read failed!\n"); close(fd); return -1; }
        printf("App read: %s\n", buf);           // 应打印内核给的 "kernel data!"
    } else if (!strcmp(argv[2], "write")) {
        ret = write(fd, "user data!", 11);       // 触发驱动的 chrdevbase_write
        if (ret < 0) { printf("write failed!\n"); close(fd); return -1; }
        printf("App write ok\n");
    } else {
        printf("Unknown cmd: %s\n", argv[2]);
    }

    /* ③ 关闭 */
    ret = close(fd);
    if (ret < 0) { printf("close failed!\n"); return -1; }
    return 0;
}
```

App 就是**最普通的用户态 C 程序**，没有任何"驱动特殊写法"——它验证的正是"应用通过文件接口操作设备"这条通路。

---

## 5. Makefile【补充：已按本机实际路径改好】

```makefile
CROSS_COMPILE := /opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-
CC := $(CROSS_COMPILE)gcc
KDIR := /home/alientek/atk_dlrv1126b_linux6.1_sdk/kernel    # 内核源码（软链接→kernel-6.1，6.1.141）
PWD := $(shell pwd)

obj-m := chrdevbase.o                  # 要编的模块：源文件 chrdevbase.c → chrdevbase.ko

all:
	$(MAKE) ARCH=arm64 CROSS_COMPILE=$(CROSS_COMPILE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
```

**Makefile 逐行解析**（对照手册原文说明）：

| 行 | 含义 |
|---|---|
| `CROSS_COMPILE` | 交叉编译器前缀，**必须与编内核用的工具链一致** = **buildroot GCC 13.4.0**（`/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-`）【✅ 2026-11-27 编译实证，详见第 10 节纠错】 |
| `obj-m := chrdevbase.o` | 告诉内核编译系统：构建 chrdevbase.ko，源文件 chrdevbase.c |
| `KDIR` | 内核源码目录，**必须是编译过一次的树**（✅ 已满足）；内核从这里拿 .config、头文件、符号表 |
| `PWD` | 模块源码所在目录 |
| `-C $(KDIR) M=$(PWD) modules` | 进入内核源码目录执行其顶层 Makefile，`M=$(PWD)` 指明"模块代码在当前目录"，`modules` 表示只编模块、不重编整个内核 |

⚠️ 三个必查点：`KDIR` 指向 6.1.141 源码树（与板端 `uname -r` 一致）；`CROSS_COMPILE` 用 **buildroot 13.4.0**（与编内核同一套）；`ARCH=arm64` 别漏。任何一个错，板端 insmod 都会报 `Invalid module format`。

---

## 6. 编译与板端测试全流程【原文流程 + 实际路径】

### 6.1 HOST（Ubuntu）：编译

```bash
# ① 建目录、放三个文件（chrdevbase.c / chrdevbaseApp.c / Makefile）
mkdir -p ~/drv/01_chrdevbase && cd ~/drv/01_chrdevbase

# ② 编驱动模块
make                          # 生成 chrdevbase.ko
file chrdevbase.ko            # 应显示 ELF 64-bit LSB ... ARM aarch64

# ③ 编测试 App（手册：用 SDK 全编译后 buildroot 生成的交叉编译器）
/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-gcc chrdevbaseApp.c -o chrdevbaseApp
file chrdevbaseApp            # 必须 ARM aarch64，x86-64 就是编错了
```

> 【补充】App 和驱动统一用同一套 buildroot 工具链即可（`/opt/atk-dlrv1126b-toolchain/`），普通用户态程序虽然不挑编译器，但和驱动保持一致最省心。

### 6.2 推板（scp 替代 adb push）

```bash
scp chrdevbase.ko chrdevbaseApp root@172.18.152.155:/lib/modules/6.1.141/
```

### 6.3 TARGET（板端）：加载 → 建节点 → 测试 → 卸载

```bash
# ① 加载模块（在 /lib/modules/6.1.141 下）
cd /lib/modules/6.1.141
insmod chrdevbase.ko
# 预期打印：chrdevbase: module loaded. Major: <N> Minor: 0
# （手册示例 Major=510，实际值以你板子打印为准，记下来！）

lsmod | grep chrdevbase
# 预期：chrdevbase 16384 0   （已加载，16KB，引用计数 0）

# ② 手动创建设备节点（本驱动没有实现自动创建节点）
mknod /dev/chrdevbase c <N> 0     # c=字符设备；<N> 换成 insmod 打印的实际主设备号
ls -l /dev/chrdevbase             # 确认节点存在

# ③ 跑 App
./chrdevbaseApp /dev/chrdevbase read
# 预期 App 打印：App read: kernel data!
./chrdevbaseApp /dev/chrdevbase write
# 预期 App 打印：App write ok
# 同时内核侧（dmesg | tail 或串口）会依次打印：
#   chrdevbase: opened → read ... → closed / opened → write [user data!] → closed

# ④ 卸载
rmmod chrdevbase                  # dmesg 出现 chrdevbase: module unloaded
rm /dev/chrdevbase                # mknod 建的节点不会自动消失，手动删
```

### 6.4 预期现象逐条对应【验收清单】

| 步骤 | 预期 | 意义 |
|---|---|---|
| `insmod` | 打印 Major 号 | 驱动注册成功，fops 已挂到内核 |
| `lsmod` | chrdevbase 16384 0 | 模块在内核里活着 |
| `mknod + ls -l` | /dev/chrdevbase 存在，crw-r-- 为主 | 应用有了操作入口 |
| App read | `App read: kernel data!` + dmesg 的 open/read/close 三连 | **copy_to_user 通路通** |
| App write | `App write ok` + dmesg 打出 `write [user data!]` | **copy_from_user 通路通** |
| `rmmod` | dmesg 出现 unloaded | 干净退出，系统无残留 |

---

## 7. 关键概念延伸【补充】

- **为什么 mknod？** 设备节点 = 应用与驱动的"接线盒"：节点的类型(c)+主设备号把 VFS 的 open 引导到注册了该主设备号的驱动。本驱动没实现 class_create/device_create，所以手动建；后面章节的驱动会自动生成 /dev 节点，就不用 mknod 了。
- **modprobe 也行**：`modprobe chrdevbase` 会自动查 /lib/modules/6.1.141 的依赖（前提：跑过 `depmod`），模块不在该目录下则找不到——所以推板时直接 scp 到 /lib/modules/6.1.141/。
- **主设备号每次加载可能不同**（动态分配）：重新 insmod 后要先看新打印再 mknod，不能沿用旧号。

## 8. 已知注意点【补充，实测经验】

- **工具链统一用 buildroot 13.4.0**：驱动模块和 AI 例程 demo 都用 `/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-`。SDK 的 `prebuilts/.../arm-10.3` 虽然存在，但**不能用来编驱动**（见第 10 节纠错）。
- 手册截图里 `/lib/modules/5.10.160` 是 RK3568 的路径，**RV1126B 是 6.1.141**，别照抄。
- insmod 报 `Invalid module format` = KDIR 内核版本或工具链与板端不匹配 → 确认 KDIR 是这份 6.1.141 SDK。
- 板子换网络后 IP 会变，scp 前 ping 通；host key 变更报错 `ssh-keygen -R <IP>`。
- conda 环境下编内核/驱动没影响，但建议 `conda deactivate` 后操作，避免干扰。

## 9. 待办清单

- [x] chrdevbase 三件套已在 `~/drv/01_chrdevbase/` ✅ 2026-11-27 实测核对（App 用的是正点原子原版，参数 `1`=读 / `2`=写）
- [x] `make` 编出 chrdevbase.ko + 编 App → `file` 验证 aarch64 ✅ 2026-11-27 编译通过（详见第 10 节）
- [ ] scp 推板 → insmod → mknod → App `1`/`2` 测试 → rmmod 全闭环（第 6.3 节照做，参数用数字）
- [ ] 跑完把 insmod 打印的主设备号和 App 输出发我，回填实测数据
- [ ] 下次全量编译前记得把实验改的 LEDS_GPIO 恢复为 `=y`（见第 1-3 章合并笔记 2.4 节）

## 10. ⚠️ 工具链纠错记录（2026-11-27 编译实证，重要！）

**背景**：本笔记及《第1-3章》合并笔记早期版本写的是"驱动编译用 SDK 内置 arm-10.3、不要和 buildroot 混"——**这个结论是错的**，已被实际编译推翻。

**证据**（2026-11-27 SSH 进 Ubuntu 实测 `make` 的输出）：

```
# 用 arm-10.3 编译时的报错：
warning: the compiler differs from the one used to build the kernel
  The kernel was built by: aarch64-buildroot-linux-gnu-gcc.br_real (Buildroot -g27143f26) 13.4.0
  You are using:           aarch64-none-linux-gnu-gcc 10.3.1
aarch64-none-linux-gnu-gcc: 错误： unrecognized command-line option '-ftrivial-auto-var-init=zero'
make[2]: *** 错误 1
```

**原因**：这份 SDK 的 kernel 6.1.141 是 **buildroot GCC 13.4.0** 编出来的，编译树里的 `scripts/` 带了 13.x 特有的编译选项（`-ftrivial-auto-var-init=zero`），SDK `prebuilts/` 里的 arm-10.3（GCC 10.3）根本不认识这个选项，直接编译失败。

**正确结论**：

| 项 | 正确工具链 |
|---|---|
| 内核编译 | buildroot GCC 13.4.0（SDK 全编译时用的就是它） |
| **驱动模块 .ko** | **buildroot GCC 13.4.0 = `/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu-`** |
| 测试 App | 同一套 buildroot 工具链 |

**✅ 编译通过实证**（改用 buildroot 后）：

```
  CC [M]  /home/alientek/drv/01_chrdevbase/chrdevbase.o
  MODPOST /home/alientek/drv/01_chrdevbase/Module.symvers
  CC [M]  /home/alientek/drv/01_chrdevbase/chrdevbase.mod.o
  LD [M]  /home/alientek/drv/01_chrdevbase/chrdevbase.ko
$ file chrdevbase.ko → ELF 64-bit LSB relocatable, ARM aarch64 ...
$ readelf -p .modinfo chrdevbase.ko → vermagic=6.1.141 SMP mod_unload aarch64  ✅ 与板端内核一致
```

**规则记住一句话**：**驱动工具链 = 编译这棵内核树时用的那个编译器**。判断方法是看编译报错里的 "The kernel was built by:" 那一行，而不是看 SDK 目录里"看起来像编译器"的东西。这份 SDK 里 buildroot（`/opt/atk-dlrv1126b-toolchain`）才是正主，AI 例程和驱动共用它。

**附：Makefile 首次手打踩坑**：空文件（0 字节）→ `make` 报"没有规则可制作目标"；recipe 行必须用 **Tab** 缩进（`cat -A Makefile` 看是 `^I`），不能用空格。已由我修正为正确版本（第 5 节）。

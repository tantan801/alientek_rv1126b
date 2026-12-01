# AMP调试与性能演示_参考笔记

> **PDF来源**：《Rockchip AMP 开发手册》第 9、10、11 章（第 119-138 页）
> - Chapter-9 调试（串口调试 / OpenOCD 调试 AP / Ozone 调试 MCU）
> - Chapter-10 演示（性能测试 / 实时性演示）
> - Chapter-11 附录（术语 / 文档索引）
>
> **平台声明**：官方 PDF 中的示例与实测数据多基于 **RK3562 / RK3568 / RK3576** 平台。本笔记面向 **RV1126B** 学习参考，RV1126B 上的具体地址、固件名、性能数据需自行实测确认，不可直接照搬。

---

## 一、核心结论

1. **串口调试是 AMP 最实用、零成本的调试手段**：默认调试串口参数为 `1500000 / 8 / 1 / none / none`，是非常规波特率，串口工具必须手动输入，不是常见的 115200。
2. **判断"核起没起来"看启动 log**：U-Boot 的 `AMP: Brought up cpu[x] ... OK` 行、RK HAL 的 banner、RT-Thread 的 banner 是三个分段确认点，哪一段缺失就定位到哪一段的问题。
3. **AP 核可用 OpenOCD + 瑞芯微 JTAG 小板（FT232H）调试**，支持单步、断点、data watch、寄存器/memory dump；MCU 核推荐 Ozone + J-Link，图形界面、实时跟踪。两者都需要额外硬件。
4. **性能测试四件套**：整型 Coremark、浮点 Linpack、内存 tinymembench、中断响应延迟，全部通过宏开关（`TEST_DEMO` / `PERF_TEST` / `IRQ_LATENCY_TEST` / `HAL_BENCHMARK_XXX`）使能。
5. **实时性看最大延迟**：cyclictest / 中断延迟测试输出的 Max 越小，实时性越好；AMP 方案下 RTOS/裸机核天然比 Linux 有更好的实时表现。
6. **性能数字是 RK3562/3568 的，不是 RV1126B 的**：只能参考量级和测试方法，RV1126B 实测须自己跑一遍。

---

## 二、串口调试（最实用的调试手段）

### 2.1 默认调试串口参数

瑞芯微多核异构系统中默认调试串口配置如下：

| 波特率 | 数据位 | 停止位 | 奇偶校验 | 流控 |
|--------|--------|--------|----------|------|
| **1500000** | 8 | 1 | none | none |

**强调**：1500000 是非常规波特率，常见的串口工具下拉框里没有这一档。使用 SecureCRT / Xshell / MobaXterm / PuTTY 等工具时需要**手动输入** 1500000；流控务必选 none，否则可能收不到数据或收到乱码。

### 2.2 三段典型启动 log 解析

AMP 系统启动时，串口 log 是逐段出现的。**看到对应 log 即说明对应固件/系统已正常启动；没看到则按段定位问题**。

**第一段：U-Boot 的 AMP 启动行（以 RK3562 为例，CPU3 固件 Ram 加载地址 0x01800000）**

```
AMP: Brought up cpu[3] with state 0x10, entry 0x01800000 ...OK
```

- 含义：U-Boot 已经把 CPU3 的固件加载到地址 0x01800000 并成功拉起（`...OK` 结尾）。
- 看不到这一行 → 问题在 **U-Boot 阶段**：检查 U-Boot 的 AMP 配置（相关章节：第 8 章 编译配置）、固件是否编译/打包/烧写进镜像、加载地址是否正确。

**第二段：RK HAL banner（裸机/HAL 固件自己跑起来了）**

```
****************************************
Hello RK3562 Bare-metal using RK_HAL!
Rockchip Electronics Co.Ltd
CPI_ID(3)
****************************************
[(3)0.671.983] CPU(3) Initial OK!
```

- 含义：CPU3 上的 HAL 固件已开始执行并完成初始化（`CPU(3) Initial OK!`），时间戳 `0.671.983` 说明上电后约 0.67 秒完成初始化。
- U-Boot 行有但 HAL banner 没有 → 问题在**固件本身**：串口引脚/UART ID 配置、固件时钟初始化、加载地址与链接地址是否一致。

**第三段：RT-Thread banner（RTOS 正常运行）**

```
 \ | /
- RT -     Thread Operating System
 / | \     4.1.1 build Apr 12 2024 20:28:35
 2006 - 2022 Copyright by RT-Thread team
```

- 含义：RT-Thread 内核已启动，`build <日期时间>` 反映固件编译时间——**如果 build 时间不是最新一次编译，说明板子上跑的是旧固件**。
- HAL banner 有但 RT-Thread banner 没有 → 问题在**应用层**：RT-Thread 移植/编译配置、main 线程是否卡死。

### 2.3 对 RV1126B 的交叉印证

语雀（正点原子 RV1126B 系列教程）实测 RV1126B 的调试串口同样是 **UART4、波特率 1500000**，与 PDF 给出的通用参数一致，相互印证。RV1126B 开发时直接按 1500000/8/1/none/none 配置串口工具即可。

---

## 三、OpenOCD 调试 AP

AP 核支持使用 OpenOCD 调试，硬件工具为**瑞芯微设计的 JTAG 小板**（基于 FT232H）。支持单步运行、断点追踪、data watch、寄存器与 memory dump 等常用功能。详细资料见官方文档《JTAG & SWD 连接开发和调试》。

### 3.1 Windows 环境搭建【补充：具体安装截图以 PDF 第 120-121 页为准】

1. **安装 OpenOCD 开发环境**：开发包为 `openocd_eclipse-2020-09.zip`，解压至指定目录。RK 压缩包目录结构：

   ```
   .
   ├── eclipse-workspace    # 工作目录，eclipse 已默认把工作目录设到该文件夹
   ├── OpenOCD              # OpenOCD 相关文件
   │   ├── bat              # Windows 批处理文件，双击可以直接连接芯片
   │   ├── bin              # 存放 openocd.exe 和 *gdb.exe
   │   ├── doc              # 驱动安装文档和使用文档
   │   └── tcl              # 脚本文件
   └── SVD                  # 主要用来查看芯片寄存器
   ```

2. **安装 JRE**：运行 eclipse 需要 JRE 工具包（资料包 `/环境搭建软件/jdk_8.0.1310.11_64.exe`），安装配置见《Rockchip_Developer_Guide_GNU_MCU_Eclipse_OpenOCD_CN.pdf》。
3. **安装 JTAG 驱动**：使用 zadig（资料包 `/环境搭建软件/zadig-2.7.exe`），步骤见《Rockchip_Developer_Guide_FT232H_USB2JTAG.pdf》。

### 3.2 硬件连接（FT232H 小板）

FT232H 通过 USB 接口与计算机通信，提供 JTAG / SWD 扩展能力。小板要点：

- **LED 指示灯**：LED1 电源指示；LED2 灭=未连接、闪=已连接；LED3 未定义。
- **ARM 20PIN JTAG 接口**。
- **USB 接口**：TYPE-C 和 mini USB 两种。
- **拨码开关**：SWD 模式 1、3、5 off，2、4、6 on；JTAG 模式 1、3、5 on，2、4、6 off。
- **排针**：VCC、TCS、TCK、GND，可与板子飞线连接。
- **电压选择排针**：3.3V / VCCIO / 1.8V，用跳帽把 VCCIO 接到 3.3V 或 1.8V——**这个一定要接，否则 JTAG 通讯会失败**。

### 3.3 使用示例（以 RK3562 为例）

1. 按《GNU_MCU_Eclipse_OpenOCD_CN》文档创建目标芯片配置项。
2. 运行 eclipse.exe → Debug Configurations → Debugger 标签页，在 Config options 中加入：

   ```
   -c "set SMPMASK 0x8"          # 0x8 表示 cpu3，配置 cpu3 运行 RT_Thread
   -r rk3562                     # 指定芯片
   -c "cpu3 configure -rtos RT_Thread"   # 指定 cpu3 运行 RT_Thread
   -c "adapter speed 15000"      # JTAG TCK 速率，单位 KHz
   ```

3. Debug Configurations → Source 标签页，编辑 Path Mapping（Linux 编译路径 ↔ Windows 调试路径映射）：

   ```
   <AMP_SDK>/hal/           # GCC 编译时的工程路径
   D:<AMP_SDK>\hal          # Windows 下用于 Debug 追踪的源代码工程路径
   ```

   两个路径实际为同一目录：前者用于解析符号表，后者用于加载源码。**必须保证烧写到板子的固件与调试代码一致**，否则断点/符号全对不上。

4. 点击 Debug 开始调试。在 Console 窗口分别加入 4 个 CPU 的 elf 符号文件：

   ```
   add-symbol-file D:/rk3562/hal/project/rk3562/GCC/0_TestDemo.elf
   add-symbol-file D:/rk3562/hal/project/rk3562/GCC/1_TestDemo.elf
   add-symbol-file D:/rk3562/hal/project/rk3562/GCC/2_TestDemo.elf
   add-symbol-file D:/rk3562/hal/project/rk3562/GCC/3_TestDemo.elf
   ```

---

## 四、Ozone 调试 MCU

Ozone 是 SEGGER 出品的图形化嵌入式调试工具，借助 **J-Link 硬件**可实现代码实时跟踪、分步运行、多断点触发等。官方地址：segger.com（Ozone – The Performance Analyzer）。**有商业许可和非商业许可两种模式，按实际需求选择，确保合法使用**。

以 RK3562 为例（【补充】软件界面截图见 PDF 第 124-129 页）：

1. 连接好 J-Link 设备和调试板子，打开 Ozone，通过 New Project Wizard 创建工程（第一步在设备列表中选中连接的 J-Link 设备）。
2. **加载目标文件**：用 Ozone 的加载功能加载可执行文件。若 HAL 代码仓库在 Linux 下编译、Ozone 装在 Windows 下，需先做网络磁盘映射（如把 Linux 的 `/home/xxx` 映射为 Windows 的 `Z:`），再在 Ozone 左下角命令行执行路径映射：

   ```
   Project.AddPathSubstitute "/home/xxx" "Z:"
   ```

3. 完成后进入调试界面，通过 Debug 开关分步调试，也可直接在代码窗口上点断点。

---

## 五、性能测试

裸机端四类测试（整型/浮点/内存/中断）的使能方式套路一致，均为两层宏：

- `hal/project/rkxxx/src/main.c`：打开 `TEST_DEMO`
  （`//#define TEST_DEMO` → `#define TEST_DEMO`）
- `hal/project/rkxxx/src/test_demo.c`：打开 `PERF_TEST`（中断测试则打开 `IRQ_LATENCY_TEST`）

### 5.1 整型测试（Coremark）

Coremark 是专门的处理器整型性能基准测试，产生单一分数便于跨处理器比较，常用于衡量嵌入式 MCU/CPU 性能。各平台数据汇总（原文表格，运行为 DDR4）：

| 项目 | RK3568 AP/HAL | RK3562 AP/HAL | RK3562 MCU | RK3576 MCU |
|------|---------------|---------------|------------|------------|
| 主频/运行方式 | 816MHz | 816MHz | 1560MHz | 1332MHz |
| Cache | 开 | 开 | 开 | 开 |
| TCM | 无 | 无 | 无 | 无 |
| **Coremark** | 3273 | 2387 | — | — |
| **Coremark/MHz** | 4.0 | 2.92 | — | — |

使能配置（在通用两层宏之外）：

- `hal/middleware/benchmark/benchmark.mk`：

  ```
  INCLUDES += \
  -I"$(BENCHMARK_PATH)" \
  -I"$(BENCHMARK_PATH)/coremark" \
  -I"$(BENCHMARK_PATH)/coremark/barebones"
  SRC_DIRS += \
  $(BENCHMARK_PATH) \
  $(BENCHMARK_PATH)/coremark \
  $(BENCHMARK_PATH)/coremark/barebones
  ```

- `hal/middleware/benchmark/benchmark.h`：

  ```c
  #define HAL_BENCHMARK_COREMARK
  //#define HAL_BENCHMARK_LINPACK
  //#define HAL_BENCHMARK_TINYMEMBENCH
  ```

### 5.2 浮点测试（Linpack）

Linpack 主要指标是每秒浮点操作次数（FLOPS），通常以 MFLOPS（百万次/秒）为单位。各平台数据汇总（原文表格，运行为 DDR4）：

| 项目 | RK3568 AP/HAL | RK3562 AP/HAL | RK3562 MCU | RK3576 MCU |
|------|---------------|---------------|------------|------------|
| 主频/运行方式 | 816MHz | 816MHz | 1560MHz | 1332MHz |
| Cache | 开 | 开 | 开 | 开 |
| TCM | 无 | 无 | 无 | 无 |
| **Linpack MFLOPS** | 154.7 | 79.38 | — | — |

配置：`benchmark.mk` 中 INCLUDES/SRC_DIRS 加入 `linpack` 子目录；`benchmark.h` 中只保留 `#define HAL_BENCHMARK_LINPACK`。

### 5.3 内存测试（tinymembench）

RTOS/Bare-metal 使用 tinymembench 测试内存带宽、延迟和随机访问性能。RK3568 AP/HAL（816MHz、DDR4）实测数据摘录（1MB = 1000000 bytes）：

- **带宽**：C copy 1920.2 MB/s；C copy prefetched(64B) 1941.1 MB/s；C fill 3297.4 MB/s；standard memcpy 1165.1 MB/s；standard memset 3322.9 MB/s；ARM fill (STM 8寄存器) 3343.7 MB/s。
- **延迟**（随机读附加延迟，block size 1024~8388608）：
  - 32768：11.2 ns / 0.3 ns（single / dual random read）
  - 262144：39.4 ns / 47.2 ns
  - 8388608：285.9 ns / 328.5 ns

（RK3562 MCU、RK3576 MCU 栏在原文该表中标注"无"，即未提供该项数据。）

配置：`benchmark.mk` 中加入 `tinymembench` 子目录；`benchmark.h` 中只保留 `#define HAL_BENCHMARK_TINYMEMBENCH`。

### 5.4 中断响应时间

使用 HAL 自带的中断延迟测试 demo。中断响应延迟 = 从中断事件发生到系统开始处理中断的时间间隔。各平台数据汇总（原文表格，运行为 DDR4）：

| 项目 | RK3568 AP/HAL | RK3562 AP/HAL | RK3562 MCU | RK3576 MCU |
|------|---------------|---------------|------------|------------|
| 主频/运行方式 | 816MHz | 816MHz | 1560MHz | 1332MHz |
| Cache | 开 | 开 | 开 | 开 |
| TCM | 无 | 无 | 无 | 无 |
| **Irq Latency Test** | avg = 3.42 us<br>max = 4.13 us<br>min = 3.21 us | avg = 1.543296 us<br>max = 2.916667 us<br>min = 0.875000 us | — | — |

配置：在通用 `TEST_DEMO` 之外，`test_demo.c` 打开 `IRQ_LATENCY_TEST`
（`//#define IRQ_LATENCY_TEST` → `#define IRQ_LATENCY_TEST`）。

---

## 六、实时性演示

以 RK3568 平台为例，展示 AMP 方案下 Linux 操作系统及 RTOS 的实时性能，便于了解 AMP 方案在实时数据处理方面的能力及相关特性、工具。

### 6.1 测试方法

- **Linux 系统侧**：使用 `cyclictest` 评估系统响应时间和延迟。可从 Linux 发行版软件仓库或 cyclictest 官方网站下载安装。
- **RTOS 侧**：使用中断延迟测试评估响应时间和延迟。示例代码路径：`hal/project/rk3568/src/test_demo.c`。

### 6.2 测试原理

创建一个或多个实时线程，以固定循环时间运行。每个线程在每个循环中记录时间，计算实际的循环时间和偏差，以此测量系统的响应时间和延迟。

### 6.3 测试结果指标含义

测试输出包含关键指标（【补充】结果图示见 PDF 第 136 页）：

| 指标 | 含义 |
|------|------|
| Min | 测量的最小循环时间 |
| Avg | 测量的平均循环时间 |
| Max | 测量的最大循环时间 |
| Now | 记录当前时间值 |
| Occurrence | 记录延迟耗时区间发生的次数 |
| Latency in us | 延迟耗时区间 |

**判断标准：最大延迟时间（Max）越小说明系统实时性能越好。**

---

## 七、术语表（Chapter-11 摘录）

| 缩写 | 全称 | 定义 |
|------|------|------|
| OpenAMP | Open Asymmetric Multi-Processing | 开源非对称多处理系统 |
| AMP | Asymmetric Multi-Processing | 非对称多处理系统 |
| HAL | Hardware abstraction layer | 硬件抽象层 |
| Bare-metal | Bare-metal | 提供基于硬件抽象层的裸机开发库 |
| MailBox | MailBox | 一个简单的 APB 外设，允许 CPU、MCU 核心通过写操作产生中断来相互通信 |
| RPMsg | Remote Processor Messaging | 一种用于多核处理器之间通信的协议 |
| RTOS | Real-time operating system | 实时操作系统 |
| RTT | RT-Thread | 一款主要由中国开源社区主导开发的开源实时操作系统 |
| SDK | Software Development Kit | 软件开发工具包 |
| Kernel | Linux Kernel | Linux 内核，管理硬件资源并提供基本系统服务 |
| Hypervisor | Virtual Machine Monitor | 虚拟机监视器，创建和运行虚拟机、共享物理硬件资源 |
| Jailhouse | Jailhouse | 一个针对创建工业级应用程序的小型虚拟机监视器 |

**文档索引**（11.2）中与调试直接相关的两份：`Rockchip_Developer_Guide_FT232H_USB2JTAG.pdf`（FT232H 小板介绍）、`Rockchip_Developer_Guide_GNU_MCU_Eclipse_OpenOCD_CN.pdf`（OpenOCD 使用说明），均位于 `openocd_eclipse-2020-09\RK\OpenOCD\doc`。

---

## 八、坑点与 RV1126B 实战关联

1. **1500000 波特率**：最容易踩的坑。串口工具选不到这一档就乱码/无输出，必须手动输入波特率 1500000，且流控设 none。RV1126B（UART4）与 PDF 通用参数一致，按此配置即可。
2. **log 分段定位思路**：拿到"核没起来"的问题，先看串口 log 停在哪一段——
   - 没有 U-Boot `AMP: Brought up ... OK` → 查 U-Boot 配置与固件打包烧写；
   - 有 U-Boot 行、无 HAL banner → 查固件串口/时钟/加载地址；
   - 有 HAL banner、无 RT-Thread banner → 查 RTOS 应用层。
   另外用 RT-Thread banner 的 build 时间核对是否烧了旧固件。
3. **OpenOCD / Ozone 都需要额外硬件**：OpenOCD 走瑞芯微 FT232H JTAG 小板（注意 VCCIO 必须接 3.3V/1.8V，否则通讯失败）；Ozone 需要 J-Link 并注意许可模式。没有硬件时，串口 log 是唯一可用的调试手段，因此 2.2 节的三段 log 要背下来。
4. **调试固件必须与烧写固件一致**（OpenOCD/Ozone 通用前提），且需配置 Linux 编译路径 → Windows 路径的映射（Path Mapping / Project.AddPathSubstitute），否则符号解析和源码跳转都会失败。
5. **性能数据只能参考量级**：PDF 的 Coremark 3273（RK3568 AP/HAL @816MHz）、Linpack 154.7 MFLOPS、中断延迟 avg 3.42us 等数字均为 RK3562/3568 平台实测，**RV1126B 没有官方对应数字，不编造**，只能按同样方法（宏开关 + benchmark.mk 配置）自行实测。
6. **与多媒体实时处理的关联**：用户在 RV1126B 上做摄像头/RTSP 类应用，对帧采集→编码→发送链路的延迟敏感。AMP 方案把实时性要求高的任务（如传感器采样、硬实时控制）放到 RTOS/裸机核，Linux 侧跑网络协议栈，正是第 10 章演示的价值：用 cyclictest（Linux）+ 中断延迟测试（RTOS）量化两侧延迟，Max 越小说明这条实时链路的下限越可控。

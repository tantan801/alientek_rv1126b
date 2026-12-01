# AMP核心原理_知识点笔记

> **来源**：《瑞芯微多核异构系统开发指南》V1.2.0（发布日期 2025-04-30，共138页）
> **整理目的**：为 RV1126B AMP 开发建立核心原理心智模型
>
> ⚠️ **重要声明**：该 PDF 的平台支持列表（1.2节）**不含 RV1126B**，正文示例多为 RK3562 / RK3568 / RK3588。本笔记中所有**具体地址、核数、中断号、寄存器**均来自原文示例芯片，**在 RV1126B 上必须以 RV1126B 的 dtsi 和 SDK 实际代码为准确认**。通用原理（流程、机制、配置思路）可直接迁移。

---

## Ch.1 多核异构系统（认识AMP：是什么、为什么）

一句话定位：介绍多核异构系统的概念、瑞芯微 AMP 方案的定位、支持的芯片平台和典型产品案例。

### 核心知识点

1. **多核异构系统定义**：同一颗 SoC 中不同处理器核心分别独立运行不同平台的计算系统。同时支持 SMP（对称多处理）和 AMP（非对称多处理）两种形态。
2. **核心价值**：传统方案需要"两颗处理器+两套外围电路"分别跑 Linux 和实时系统；多核异构通过合理的核/外设资源划分，一颗 SoC 同时独立运行 Linux + 实时系统（RTOS/裸机），兼顾功能丰富性与实时性，且有明显性价比与体积优势。也支持一颗 SoC 同时跑多个实时系统，或 SMP + AMP 混合运行。
3. **瑞芯微方案的三大运行平台**：Linux（标准 Linux Kernel）、RTOS（开源 RT-Thread）、Bare-metal（基于 RK HAL 硬件抽象层的裸机库，RK HAL 基于 ARM CMSIS 标准）。支持客户基于 RK HAL 自行适配其他 RTOS。
4. **处理器核心支持**：同构 ARM Cortex-A 每核独立运行（AP+AP），也支持异构 ARM Cortex-M / RISC-V 独立运行（AP+MCU）。
5. **无监督 AMP（当前主流）**：不使用虚拟化管理，实时系统直接独占硬件，获得更快的中断响应，满足电力、工控行业硬实时要求。未来规划：基于 RPMsg + RemoteProc 支持标准 OpenAMP、Type-1 型 Hypervisor（Jailhouse）、硬件资源隔离。
6. **平台支持表**（原文平台列表，**不含 RV1126B**）：
   - RK3588：4×A76 + 4×A55 + 1×Cortex-M0（Kernel 5.10 / RTT 3.1、4.1 / HAL）
   - RK3576：4×A72 + 4×A53 + 1×Cortex-M0（Kernel 6.1 / RTT 4.1 / HAL）
   - RK3568：4×A55 + 1×RISC-V（Kernel 4.19/5.10 / RTT 3.1 / HAL）
   - RK3562：4×A53 + 1×Cortex-M0（Kernel 5.10 / RTT 4.1 / HAL）
   - RK3358 / RK3308：4×A35，无 MCU（RTOS/裸机专用）
7. **产品案例**：
   - **AP+AP 案例（电力继电保护装置）**：既要实时性（电气量实时采集、保护控制信号实时响应），又要丰富性（显示、USB、以太网）。AMP 方案一套板卡同时跑 Linux + 实时系统，且 AP 性能强于传统 MCU，实时任务算力更充裕。
   - **AP+MCU 案例（扫地机器人）**：AP 跑 Linux 用复杂外设（WiFi、Camera、Audio），MCU 跑实时系统用简单外设（PWM、SPI、UART、ADC、GPIO）做环境感知/运动控制，省去外挂 MCU。

### 心智模型

```
一颗SoC = [AP核×N (Cortex-A)] + [MCU核 (Cortex-M / RISC-V)]
   AP核:  可全部跑Linux SMP，或拆出部分核跑RTOS/裸机 (AP+AP)
   MCU核: 跑RTOS/裸机，处理简单实时外设 (AP+MCU)
主核(Master) = 跑Linux的核（或RTOS+裸机方案里第一个启动的核），负责资源划分与从核管理
从核(Remote) = 独立运行RTOS/裸机的核
```

### 对RV1126B的意义

- ✅ **通用原理完全适用**：AMP/SMP 概念、Master/Remote 角色划分、无监督 AMP 设计理念。
- ⚠️ **平台参数需自行确认**：RV1126B 的具体核配置（AP 核数/型号、是否有 MCU 核及其类型）、Kernel 版本支持、RTT/HAL 支持矩阵，需查 RV1126B 的 TRM 与 SDK。原文平台表不含 RV1126B，不能直接套用。

---

## Ch.2 AMP SDK（SDK地图：每个目录放什么）

一句话定位：介绍 AMP SDK 的目录结构，各主要目录（device/kernel/hal/rtos/u-boot/rkbin）的作用。

### 核心知识点

1. **SDK 顶层结构**（标 * 为 AMP 主要目录）：
   ```
   device    * AMP SDK 编译脚本和配置文件
   docs      * AMP SDK 文档
   hal       * Bare-metal 系统编译目录
   kernel-*  * 不同版本 Linux Kernel 编译目录
   prebuilts * 预置的编译工具链
   rkbin     * AMP SDK 使用的二进制文件
   rtos      * RTOS 系统编译目录
   u-boot    * U-Boot 编译目录
   (另有 app/buildroot/debian/external/tools/uefi/yocto)
   ```
2. **device 目录**：编译脚本 + 默认配置。以 RK3562 为例：`common/build.sh`（统一编译脚本）、`common/scripts/mk-amp.sh`（RTOS/Bare-metal 统一编译脚本）、`rk3562/` 下的 `amp.its` / `amp_linux.its` / `amp_mcu.its` 三个打包配置文件和板级 defconfig。
3. **kernel 目录**：Linux 源码。AMP 相关关键文件：`arch/arm64/boot/dts/rockchip/rk3562-amp.dtsi`（AMP dtsi）、`rk3562-xxx-amp.dts`（板级）、`drivers/mailbox`（Mailbox 方案）、`drivers/rpmsg`（RPMsg 方案）、`drivers/soc/rockchip/rockchip_amp.c`（资源划分、从核生命周期管理）。**运行 Linux 的核必须作为主核（Master Core），负责资源划分和从核（Remote Core）管理**。
4. **hal 目录**：Bare-metal 源码。RK HAL 基于 ARM CMSIS。关键路径：`lib/CMSIS/Device/RK3562/`（寄存器定义、启动文件 startup_rk3562.c / start_m0.S、MMU 配置 mmu_rk3562.c）、`lib/hal`（模块驱动）、`middleware`（benchmark、**rpmsg-lite**、simple_console）、`project/rk3562`（AP 工程，产出 amp.img / halx.bin）、`project/rk3562-mcu`（MCU 工程，产出 amp_mcu.its / mcu.bin）。
5. **rtos 目录**：RT-Thread 源码，瑞芯微的 RT-Thread 基于 RK HAL 适配（`bsp/rockchip/common/hal/lib`）。关键路径：`bsp/rockchip/rk3562-32`（AP 32位工程）、`bsp/rockchip/rk3562-mcu`（MCU 工程），各自 Image 目录下有 its 打包配置和固件。
6. **u-boot 目录**：需增加 `rk-amp.config`，打开 `CONFIG_AMP=y`、`CONFIG_ROCKCHIP_AMP=y`。关键文件：`drivers/cpu/rockchip_amp.c`（**AMP 启动方案实现**）、芯片初始化文件 `rk3562.c`。
7. **rkbin 目录**：二进制固件（bl31 等），与 u-boot 配合。有通用 bl31 和"前级运行在 CPU3 的 bl31"（rk3562_bl31_cpu3_xxx.elf）两种，配套不同的 RKTRUST ini 配置文件。

### 心智模型

```
AMP SDK 构建链路：
device/defconfig 决定"编译谁、怎么打包(its)"
    → kernel/  产出 Linux 固件（Master）
    → rtos/    产出 rttx.bin / mcu.bin（Remote, RTT）
    → hal/     产出 halx.bin / mcu.bin（Remote, 裸机）
    → u-boot/ + rkbin/  产出启动引导（负责按 its 逐核拉起从核）
    → 全部打包成 amp.img（FIT 格式）
```

### 对RV1126B的意义

- ✅ **目录组织与角色划分通用**：device/kernel/hal/rtos/u-boot/rkbin 六大目录职能在 RV1126B SDK 中同样成立。
- ⚠️ **需确认**：RV1126B SDK 中对应的芯片工程目录名（如 rk3562→rv1126b）、its 文件名与位置、U-Boot 的 AMP 驱动文件路径是否一致，按实际 SDK 确认。

---

## Ch.3 编译配置（defconfig + 三种its：怎么编译怎么打包）

一句话定位：统一编译配置文件、三种 AMP 固件打包配置文件（its）、分区表、统一/单独编译命令。

### 核心知识点

1. **统一编译配置文件**：位于 `<AMP_SDK>/device/rockchip/.chip/rockchip_xxx_defconfig`，关键配置项（以 RK3562 为例）：
   ```
   RK_AMP=y                      # AMP RTOS/Bare-metal 支持
   RK_AMP_ARCH="arm"             # 32位；64位用 "arm64"
   RK_AMP_HAL_TARGET="rk3562"    # AP Bare-metal 工程目录名
   RK_AMP_RTT_TARGET="rk3562-32" # AP RTOS 工程目录名
   RK_AMP_MCU_HAL_TARGET="rk3562-mcu"
   RK_AMP_MCU_RTT_TARGET="rk3562-mcu"
   RK_AMP_CFG is not set         # 辅助配置文件（某些SoC需要，如RK3308共享LOG）
   RK_AMP_FIT_ITS="amp_linux.its"# 固件打包配置文件
   RK_UBOOT_CFG_FRAGMENTS="rk-amp"
   RK_UBOOT_TRUST_INI is not set # 使用特殊rkbin时指定
   RK_PARAMETER="parameter.txt"  # 分区表
   ```
   建议用 `make menuconfig` 方式修改，自动整理编译宏依赖。
2. **AMP 固件打包使用标准 FIT 格式**（U-Boot 原生支持）。三种打包场景（以 RK3562 为例）：
   - **amp_linux.its**：Linux + RTOS/Bare-metal 混合部署（如 CPU3 独立跑 RTOS，其余核跑 Linux SMP）
   - **amp.its**：RTOS + Bare-metal 混合部署（如 CPU1 跑 RTOS，其余跑 3 个 Bare-metal）
   - **amp_mcu.its**：Linux + MCU RTOS/Bare-metal 混合部署（AP 跑 Linux SMP，MCU 跑裸机）
3. **its 节点关键字段**（amp_linux.its 中 amp3 节点，RK3562 示例）：
   ```
   data = /incbin/("rtt3.bin")  # 待打包固件
   type = "firmware"            # AP 用 firmware；MCU 用 standalone
   arch = "arm"                 # 处理器架构
   cpu = <0x3>                  # 处理器硬件ID（CPU号）
   load = <0x01800000>          # 固件加载和运行地址
   compile {                    # 编译时配置，编译后自动清除
       size = <0x00800000>      # 运行内存大小
       sys = "rtt"              # rtt 或 hal
       core = "ap"              # ap 或 mcu
   }
   udelay = <10000>             # 启动下一个核的延时
   ```
   MCU 节点（amp_mcu.its）：`type = "standalone"`、`load = <0x08200000>`（MCU RAM 起始）、`udelay = <1000000>`。
   **share 节点**（同样编译后清除）：`shm_base = <0x07800000>`、`shm_size = <0x00400000>`（4M 共享内存）、`rpmsg_base = <0x07c00000>`、`rpmsg_size = <0x00500000>`（5M RPMsg 共享内存）。
   `configurations.loadables` 指定被加载固件及加载启动顺序；Linux 节点有 `load = <0x2000000>`（Kernel 加载位置）、`load_c = <0x4880000>`（压缩 Kernel 加载位置），**AMP 固件若与 Kernel 加载位置冲突需调整**。
4. **注意**：运行内存和共享内存必须合理规划避免冲突（引出第4章）。
5. **辅助配置文件**：`$RK_AMP_CFG` 指定的文件中参数直接 export 成环境变量（例：RK3308 共享 LOG 功能的 RTT_SHLOG0~3_SIZE）。
6. **分区表配置**：`parameter.txt`，格式 `start@size(part_name)`，单位 sector（512 Byte）。可用脚本插入分区：`./build.sh insert-part:4:amp:2M`，`./build.sh list-parts` 查看。
7. **统一编译命令**：`./build.sh chip`（选平台）→ `./build.sh lunch`（选配置）→ `./build.sh`（一键编译打包）；`./build.sh uboot/kernel/amp` 分别单独编译各组件，`./build.sh amp` 自动完成 amp.img 编译打包。
8. **单独编译命令**（以 RK3562 为例）：
   - Kernel：`make rockchip_linux_defconfig` → `make rk3562-evb1-lp4x-v10-linux-amp.img -j8`（需 export ARCH/CROSS_COMPILE）
   - RT-Thread：`cd rtos/bsp/rockchip/rk3562-32/ && ./build.sh <cpu_id 0~3 or all> && ./mkimage.sh`
   - RK HAL：`cd hal/project/rk3562/GCC && ./build.sh <cpu_id> && cd .. && ./mkimage.sh`
   - U-Boot：`make rk3562_defconfig rk-amp.config && ./make.sh`；特殊 rkbin（如 CPU3 前级）加 `./make.sh ../rkbin/RKTRUST/RK3562TRUST_CPU3.ini`

### 心智模型

```
编译配置三层结构：
1. defconfig（选择工程+全局选项） → 2. its（每个核的固件/加载地址/内存/共享内存） → 3. parameter.txt（固件落到哪个分区）
./build.sh amp 读取 its → 自动编译 RTOS/Bare-metal → FIT 打包成 amp.img → U-Boot 按 loadables 逐个加载启动
```

### 对RV1126B的意义

- ✅ **通用**：FIT 打包机制、its 字段语义（cpu/load/compile/share）、编译命令框架、分区表格式。
- ⚠️ **需确认**：RV1126B 的 load 地址（如 AP 核固件 0x01800000、MCU 0x08200000 都是 RK3562 的值）、共享内存地址、Kernel 加载地址，全部要按 RV1126B dtsi/its/SDK 实测确认。

---

## Ch.4 资源划分（重点章：内存/核/外设/中断/时钟/Cache一致性）

一句话定位：AMP 系统架构（主从核角色）与 Linux Kernel / RTOS / Bare-metal 三套平台的内存、外设、中断、时钟资源配置方法，以及 Cache 一致性三种方式。

### 核心知识点

1. **系统架构**：
   - AP+AP：Linux + RTOS/Bare-metal 时，跑 Linux 的核为主核；RTOS + Bare-metal 时，第一个启动的核为主核。主核负责共享资源划分和管理，并运行主站服务程序。
   - AP+MCU：Linux AP 为主核，MCU 为从核。
2. **Linux Kernel 资源配置**：
   - DTS 文件命名 `rkxxxx-evbxxxxx-amp.dts`，包含 `rkxxxx-amp.dtsi`（集中管理共享资源）。`rockchip-amp` 节点声明 AMP 用到的时钟、引脚、中断资源。
   - AMP 驱动 `drivers/soc/rockchip/rockchip_amp.c`：集中管理 AMP 的时钟（clk_bulk）、供电（power-domains）、核心资源（amp-cpus 节点，做核的开关/重启等生命周期管理）；引脚由 pinctrl 驱动先行处理。
   - **Cores 配置**：在 AMP DTS 中 `/delete-node/` 掉让给 RTOS/HAL 的核（如 RK3588 用 A55 core3 时删除 cpu-map 的 core3 及 `/delete-node/ &cpu_l3`），并调整 arm_pmu 的 interrupt-affinity。
   - **内存资源**：Linux 默认占用全部 DDR，需在 `reserved-memory` 中以 `no-map` 保留其他系统的运行内存与共享内存。以 RK3562 为例：MCU 运行内存 `mcu@8200000`（0x8200000 起，大小 0x100000），AP 运行内存 `amp@800000`（0x1800000 起，0x800000），RPMsg 共享内存 `rpmsg@7c00000`（0x7c00000 起，0x400000）。
   - **外设让渡流程**：找到 dtsi 中模块定义（含中断/引脚/时钟引用）→ `&i2c1 { status = "disabled"; }` 关闭 → 把资源加进 rockchip-amp 节点：
     - 中断：加到 `amp-irqs`，**模块中断号与 amp-irqs 引用号差固定偏移 32**（如 I2C1 中断 13 → 引用 45）
     - 引脚：加到 `pinctrl-0`
     - 时钟：加到 `clocks` 列表
3. **RT-Thread 资源配置**：
   - 配置文件分通用配置（`board/common/board_base.c`、`iomux_base.c`，含大量 `RT_WEAK` 弱定义）与板级配置（`board/rk3562_evb1_lp4x/board.c`、`iomux.c` 重定义弱符号）。
   - 内存分配由链接脚本 `gcc_arm.ld.S` 定义 MEMORY 区域（SRAM/DRAM/SHMEM/LINUX_RPMSG），地址经 rtconfig.py 从 build.sh 环境变量（CPUx_MEM_BASE/SIZE、SHMEM_BASE=0x07800000 等）传入。
   - **MCU 内存特殊点：MCU 的启动位置就是其 0 地址，MCU 看到的地址与真实物理地址存在固定偏移**。例：RK3562 MCU 链接脚本 `DDR: ORIGIN=0x00000000, LENGTH=512K`，而 its 中 `load=<0x08200000>`；共享内存 ORIGIN=0x00100000 对应物理地址 0x08300000 = 0x08200000 + 0x00100000。
   - 中断：AP 用 GIC（irqsConfig 表 + `GIC_AMP_IRQ_CFG_ROUTE(I2C1_IRQn, 0xd0, CPU_GET_AFFINITY(CUR_CPU,0))`）；MCU 直连中断走 NVIC，其余走 INTMUX 接口。
   - 时钟：RT-Thread 自带 CRU 模块，无需再配置时钟开关。
4. **RK HAL（Bare-metal）资源配置**：
   - 所有资源直接定义在 main.c。内存同样由链接脚本（gcc_arm.ld.S / gcc_bus_m0.ld）分配，MMU 映射在 `mmu_rk3562.c`（SHMEM 映射为 Sect_Normal_SH，LINUX_RPMSG 映射为 Sect_Normal_NC_SH）。
   - 初始化流程：`HAL_Init() → BSP_Init() → HAL_GIC_Init(&irqConfig) → IOMUX/时钟/外设 Init`；MCU 核用 NVIC（HAL_Init 完成 NVIC 初始化）。
5. **Cache 一致性（重点，V1.1 新增章节）**：
   - **三种保持 Cache 一致性的方式**：
     1. **禁用缓存**：最简单，但显著降低 CPU 性能。
     2. **软件管理一致性**：传统方案，软件 clean/flush 脏数据并 invalidate 旧数据；频繁调用占用系统资源。
     3. **硬件管理一致性**：标记为"共享"的缓存数据由硬件自动更新，共享域内所有处理器及加入硬件一致性总线（如 ACP）的外设看到的数据完全相同。
   - **AP核 vs MCU核**：AP 与 MCU 之间**没有硬件维护的 Cache 一致性，只能用方式1（禁用缓存）或方式2（软件管理）**。
   - **AP核之间**：Cortex-A 广泛支持硬件一致性，三种方式均可。硬件维护实现：同 cluster 内由 DSU（DynamIQ）或 SCU（big.LITTLE）维护，不同 cluster 间由 CCI 维护，遵循 MOESI/MESI 协议。
   - 用硬件一致性时软件只需配置共享内存 MMU 页表属性的 shareable + cacheable：
     | | non-shareable | inner-shareable | outer-shareable |
     |---|---|---|---|
     | non-cacheable | 不缓存 | 不缓存 | 不缓存 |
     | write-back cacheable | 硬件不维护 | 维护同cluster内一致 | 维护不同cluster间一致 |
     | write-through cacheable | 同上 | 同上 | 同上 |

### 心智模型（外设让渡四步法）

```
Linux 让出一个外设（以 I2C1 → RTOS 为例）：
1. &i2c1 { status="disabled" }            // Linux DTS 关闭
2. amp-irqs += GIC_AMP_IRQ_CFG_ROUTE(45,...CPU3)  // 中断路由（中断号13+偏移32）
3. pinctrl-0 += <&i2c1m0_xfer>            // 引脚
4. clocks += <&cru CLK_I2C1>, <&cru PCLK_I2C1>    // 时钟
RTOS/HAL 侧对应：irqsConfig 表注册中断 → iomux.c 配引脚 → RTT自带CRU / HAL用HAL_CRU_ClkGetFreq
```

### 对RV1126B的意义

- ✅ **通用原理适用**：主从核架构、reserved-memory/no-map 保留内存、外设让渡四步法、MCU 地址偏移概念、**Cache 一致性三种方式及其适用边界（AP-MCU 无硬件一致性，只能禁缓存或软件管理；这也是 RPMsg 共享内存默认 uncache 的根因）**。
- ⚠️ **需确认**：RV1126B 的具体内存布局（amp/rpmsg/mcu 保留区地址）、rockchip-amp 节点属性、中断号偏移 32 的规则是否一致、是否有硬件一致性总线（取决于 SoC 互联架构，查 TRM）。

---

## Ch.5 启动方案（重点章：U-Boot 如何逐核拉起各系统）

一句话定位：SoC 处理器架构抽象、AP+AP 与 AP+MCU 各种组合的启动流程、不同存储介质与快速启动方案。

### 核心知识点

1. **Rockchip SoC 处理器架构抽象**：AP Cores（Cortex-A）+ MCU Core（Cortex-M 或 RISC-V）。以 RK3562（4×A53）抽象为 CPU0~CPU3。
2. **AP+AP 启动 —— Linux + RTOS/Bare-metal（Kernel + RT-Thread/HAL，默认 RTOS 在 CPU3）**：
   - Bootloader 运行在 CPU0 → 加载 U-Boot → **U-Boot 读取并启动 CPU3 运行 AMP 固件** → U-Boot 继续运行在 CPU0，加载启动 Linux Kernel → **Linux Kernel 再把 CPU1、CPU2 启动起来**（SMP）。
   - amp_linux.its 关键字段（RK3562 示例）：`load = <0x01800000>`（DRAM 起始）、`compile { size=<0x00800000>; srambase=<0xfe480000>; sramsize=<0x00010000>; sys="rtt" }`、`udelay=<10000>`；share 节点含 `primary = <0x0>`（主系统 CPU ID；纯 RTOS AMP 默认 0x01；含 Linux 时 cpu0 默认为主核）。
3. **AP+AP 启动 —— Kernel + 3×HAL**：U-Boot 读 amp.img，按 `loadables = "amp1","amp2","amp3"` 顺序加载并启动 CPU1/2/3，再加载 Linux Kernel。**启动核（CPU0）在 boot 阶段被占用，在 AMP 中最后启动**（实际加载顺序 amp1→amp2→amp3→...→amp0）。
4. **AP+AP 启动 —— RTOS + Bare-metal（HAL+HAL / RT-Thread+HAL）**：无 Linux。U-Boot 加载 cpu1/2/3.bin 并启动对应核，最后 U-Boot 继续在 CPU0 加载 cpu0.bin 裸机固件。its 中 `primary = <0x0>` 可指定主系统核。
5. **AP+MCU 启动（重点，Kernel + mcu RT-Thread/HAL）**：
   - 流程：**Bootloader 运行在 CPU0 → 加载 U-Boot → U-Boot 读取并启动 MCU 运行 AMP 固件（mcu.bin）→ U-Boot 继续在 CPU0 加载启动 Linux Kernel → Linux Kernel 再把 CPU1、CPU2、CPU3 启动起来**。
   - its 中 MCU 节点：`type = "standalone"`（必须）、`load = <0x08200000>`（MCU 程序 RAM 启动地址）、`udelay = <1000000>`、`data = /incbin/("./mcu.bin")`（hal、rtt 系统编译出的固件统一为 mcu.bin）。
6. **eMMC / Flash 启动**（通用流程）：上电 → 片内 Boot ROM 加载 Bootloader → Bootloader（U-Boot）初始化硬件、加载内核与 DTB → 内核解压执行、初始化硬件/中断/调度器、按 DTB 识别设备 → 挂载根文件系统（ext4/FAT 等）→ 用户空间初始化。
7. **SD 卡启动**：RK 工具制作启动卡，SD 卡作为主存储，方便更新固件而无需重烧设备存储。
8. **快速启动 —— SPL 方案（V1.x 新增）**：将 MCU 固件提前到 SPL 阶段释放和加载，减少上电到 MCU 固件加载的时间。以 RK3562 为例，**上电到 MCU 上第一个控制业务完成最快可达 200mS**。配置：修改 rkbin 的 `RKTRUST/RK3562TRUST.ini` 启用 MCU（`MCU=bin/rk35/rk3562_mcu_v1.00.bin,0x08200000,okay`），U-Boot 用 `./make.sh rk3562 --spl-new` 编译，MCU 固件打包进 uboot.img 由 SPL 加载释放。
9. **双存储启动方案**：Nor + eMMC 搭配。MCU 固件放小容量 Flash（上电初始化远快于 eMMC），AP 固件放 eMMC，MCU 固件能更快加载。参考《Rockchip_Developer_Guide_Dual_Storage_CN.pdf》。

### 心智模型（AP+MCU 启动时序，RV1126B 最相关）

```
上电
 └→ BootROM（片内ROM）
     └→ SPL（可选：SPL方案在此阶段就加载mcu.bin，200ms级出业务）
         └→ U-Boot (CPU0)
             ├→ 读 amp.img(FIT) → 按its把 mcu.bin 放到 load 地址(如0x08200000) → 释放MCU核开始跑
             └→ 继续加载 Linux Kernel + DTB → 跳转 Kernel
                 └→ Kernel (CPU0) → 依次拉起 CPU1/CPU2/CPU3 (SMP)
MCU 与 Linux 并行运行，之后靠 RPMsg/共享内存/核间中断协作
```

### 对RV1126B的意义

- ✅ **通用原理适用**：U-Boot 先起从核（MCU/CPU3）再起 Kernel、Kernel 拉 SMP 其余核的时序；loadables 顺序与启动核最后启动的规则；SPL/双存储快速启动思路。
- ⚠️ **需确认**：RV1126B 的 MCU 类型与 mcu.bin 加载地址、AP 固件 load 地址、是否支持 SPL 方案/双存储、相关 rkbin ini 配置——全部按 RV1126B SDK 确认。

---

## Ch.6 通信方案（重点章：中断+共享内存+RPMsg）

一句话定位：核间通信的底层（三种核间中断触发 + Hardware Spinlock）与上层（RPMsg 标准框架）、三种平台组合的编译配置与测试。

### 核心知识点

1. **通信总体设计**：**中断 + 共享内存**。发送端更新共享内存数据后触发中断通知接收端处理。另提供 **Hardware Spinlock** 做可靠原子操作。
2. **三种核间中断触发方式**：
   - **Mailbox 中断触发**：用 RK Mailbox 模块，触发中断的同时可传输一个 32bit Command + 一个 32bit Data 寄存器数据。Master 用 `HAL_MBOX_Init(pMBox, MBOX_A2B)`，Remote 用 `MBOX_B2A`，`HAL_MBOX_RegisterClient` 注册通道，`HAL_MBOX_SendMsg` 发送。
   - **软件中断触发**：使用 GIC SPI 中的 reserved irq（如 RSVD0_IRQn），通过 `HAL_GIC_SetPending()` 主动 Send Pending 触发。
   - **SGI 触发**：GIC SGI（软中断）。**Linux SMP 占用了 8 个 non-secure SGI 中断号，另外 8 个 secure SGI 需特殊申请**，因此 SGI 常用于多个从核之间的同步（`HAL_GIC_SendSGI(IPI_SGI7, target, mode)`，支持 TargetList 和 ALL_EXCEPT_SELF）。
3. **底层接口方案**：开放"核间中断 + Shared Memory"底层驱动接口供客户移植。注意：**RK AMP 共享内存 Linux 仅支持 uncache，其余平台默认支持 cacheable**。Linux 侧代码：`drivers/rpmsg/rockchip_rpmsg_mbox.c`（Mailbox 方式）、`drivers/rpmsg/rockchip_rpmsg_softirq.c`（软中断方式）；裸机/RTOS 的 RPMsg-Lite 移植层在 `rpmsg_platform.c`。
4. **RPMsg 标准框架**：Linux Kernel 适配 RPMsg，RTOS/Bare-metal 适配 RPMsg-Lite。RPMsg 是在 VirtIO 上实现的消息传递机制，基于 VirtIO-Ring 通过共享内存收发，**vring 单向：一个 vring 发送到 Remote，另一个从 Remote 接收**。整体框架 = 核间中断 + vring0、vring1、vdev buffer 三段共享内存。
5. **RPMsg 通信流程**：内存管理由主核负责，每个方向有 USED 和 AVAIL 两个缓冲区，按 RPMsg 消息格式分块链接成环。
   - Master 发送：从 vring0(USED) 取 buffer → 按 RPMsg 协议填充 → 链接到 vring1(AVAIL) → 触发中断通知 Remote。
   - Remote 发送：从 vring1(AVAIL) 取 buffer → 填充 → 链接到 vring0(USED) → 触发中断通知 Master。
   - **单次最大传输**：payload 默认 512 Bytes，含 16 Bytes 头，实际一次最大 496 Bytes（参考 `drivers/rpmsg/virtio_rpmsg_bus.c`）。
6. **Linux Kernel RPMsg 分层**：`rockchip_rpmsg_mbox.c / rockchip_rpmsg_softirq.c`（物理层，Platform Bus driver + 向 VirtIO Bus 注册 device）→ `virtio_rpmsg_bus.c`（MAC 层，VirtIO/Virtqueue）→ `rpmsg_core.c`（创建 RPMsg Bus，传输层）→ `rockchip_rpmsg_test.c`（示例）。
   - **TTY 支持**：Remote 端 `rpmsg_ns_announce(instance, ept, "rpmsg-tty", RL_NS_CREATE)`，Linux 端 `rpmsg_tty.c` 的 id_table 匹配服务名后 probe，注册成 `/dev/ttyRPMSG`。一个 channel 可创建多个 endpoint，靠 service name 匹配建立连接。
7. **RPMsg-Lite 适配**：第三方开源方案。三个组件：核心 `rpmsg_lite.c`、可选 `rpmsg_queue.c`（接收阻塞API）、`rpmsg_ns.c`（Name Service 创建/声明终端）；实际内存访问在 `virtqueue.c`。移植两层：environment（裸机 rpmsg_env_bm.c / RT-Thread rpmsg_env_rt_thread.c）和 platform（`rpmsg_platform.c`，实现中断配置与触发；**cache 或共享内存地址偏移也在此处理**）。
8. **MCU RPMsg-Lite 适配要点**：MCU 存在内存映射（RAM 起始地址由 ITS 传入 U-Boot，与物理地址有偏移）。改共享内存地址需同时改 U-Boot 和 rpmsg_platform.c。当前 RPMsg 共享内存都处于 unCache，无需刷 Cache。发/收时从 vring 取到的 buffer 是真实物理地址，需在 `platform_patova()` 中做偏移处理（`addr -= RL_PHY_MCU_OFFSET`）。以 RK3562 为例：共享内存 0x07C00000/0x500000，MCU RAM 由 its 传 0x7b00000，U-Boot `fit_standalone_release()` 中配置 MCU 时钟、把 0x07c00000~0xffb40000 设为 uncache、`sip_smc_mcu_config()` 配置 MCU RAM 起始地址。
9. **RPMsg 编译配置（三种组合）**：
   - Kernel + RT-Thread：Kernel 开 `CONFIG_MAILBOX=y`、`CONFIG_ROCKCHIP_MBOX=y`、`CONFIG_RPMSG_ROCKCHIP_MBOX=y`、`CONFIG_RPMSG_VIRTIO=y`（TTY 加 `CONFIG_RPMSG_TTY=y`）；RTT 用 `scons --menuconfig` 开 `CONFIG_RT_USING_RPMSG_LITE=y`、`CONFIG_RT_USING_LINUX_RPMSG=y`。
   - Kernel + HAL：Kernel 同上；HAL 默认开启 RPMsg，在 test_demo.c 中 `#define RPMSG_LINUX_TEST`。
   - RT-Thread + HAL：RTT 开 `CONFIG_RT_USING_RPMSG_LITE=y`（默认 CPU1 为 Master）。
10. **RPMsg 测试示例**：
   - **共享内存划分**（Kernel+RTT demo）：5M 给 RPMSG，其中 4M VRING BUFFER + 1M VDEV BUFFER。kernel rpmsg 默认 uncacheable。
   - **共享内存启用 cache（V1.2 新增内容）**：RPMsg 共享内存分 vring 区（rpmsg_reserved，存数据包地址做管理）和 buff_pool 区（rpmsg_dma_reserved，shared-dma-pool，存实际数据包）。对速度有要求时仅将 buff_pool 配成 cacheable：Kernel 侧把 `virtio_rpmsg_bus.c` 中 `dma_alloc_coherent` 替换为 `ioremap_cache(addr, total_buf_space)`；RTT 侧在 board_base.c 的 mem_desc 表中把 LINUX_RPMSG_BUFF 区配为 NORMAL_MEM（vring 区仍 NORMAL_NOCACHE_MEM）。**原文给出量化数据：RK3576 全 CPU 定频 1416MHz、DDR 2112MHz，kernel→rtt 单向带宽 uncacheable 时 77 MB/s，cacheable 时 1880 MB/s（约24倍）**。注意两端 cache 属性最好一致，否则读写后需 clean/invalidate 保证一致性。
   - Kernel Demo：`CONFIG_RPMSG_ROCKCHIP_TEST`，`rockchip_rpmsg_test_id_table` 中声明服务名（如 "rpmsg-ap3-ch0"、"rpmsg-mcu0-test"），Remote announce 匹配后进 probe，收发循环 10000 次退出。
   - RTT Demo：`CONFIG_RT_USING_COMMON_TEST_LINUX_RPMSG_LITE=y`，流程 `rpmsg_lite_remote_init → rpmsg_lite_wait_for_link_up → rpmsg_ns_bind → rpmsg_queue_create → rpmsg_lite_create_ept → rpmsg_ns_announce → 收发循环`。
   - **测试成功 log（原文有）**：Linux 端 `rockchip-rpmsg 7c00000.rpmsg: rpdev vdev0: vring0 0x7c00000, vring1 0x7c08000`、`virtio_rpmsg_bus virtio0: rpmsg host is online`、`creating channel rpmsg-ap3-ch0 addr 0xc3`（0x400=Master ept id，0xc3=Remote ept id）；RTT 端 `rpmsg remote: shmem_base-0x7c00000 shmem_end-8100000`、`link up! link_id-0x3`。
   - RT-Thread + HAL 测试：`msh > rpmsg_master_test`，原文 log 显示 master[1] 与 remote[0]/[2]/[3] 依次 probe、收发，最后 `rpmsg test OK!`。

### 心智模型（RPMsg 收发全链路）

```
Linux(Master)                          RTT/HAL(MCU或CPU3, Remote)
  rpmsg_send()                            rpmsg_lite_send()
      ↓ 填充RPMsg头(16B)到buffer              ↓
  vring0(USED)取buf → 链入vring1(AVAIL)    vring1(AVAIL)取buf → 链入vring0(USED)
      ↓ 触发核间中断(Mailbox/软中断)           ↓ 触发核间中断
  Shared Memory: [vring0 4M | vdev buffer 1M]  (RK3562示例: 0x07c00000~0x8100000)
  连接建立: Remote rpmsg_ns_announce("名字") → Linux id_table 匹配 → probe
```

### 对RV1126B的意义

- ✅ **通用原理适用**：中断+共享内存的通信模型、三种核间中断方式的取舍（Mailbox 可带数据、软中断简单、SGI 用于从核同步）、RPMsg/Vring 机制、service name 匹配建立通道、共享内存 cache 属性与性能权衡（77→1880 MB/s 的启示）、MCU 地址偏移处理。
- ⚠️ **需确认**：RV1126B 的 Mailbox 控制器型号与通道/中断号、reserved irq 是否可用、SGI 占用情况、共享内存地址与大小、vring/buff 布局——全部按 RV1126B dtsi 和 SDK 确认。MCU 平台若 RV1126B 无独立 MCU 核，则 MCU 相关适配（amp_mcu.its、MCU 地址映射）不适用，改用 AP 从核方案。

---

## Ch.7 中断（GIC/NVIC/IPIC 三套控制器的配置套路）

一句话定位：Cortex-A GIC、Cortex-M NVIC、RISC-V IPIC 三种中断控制器的配置方法与中断服务程序写法。

### 核心知识点

1. **Cortex-A GIC**：分 GICv2/GICv3（原文表格中 RK3588/3576/3568/3562/3358/3308 均为 GICv2？——按原文各芯片在 GIC 列打勾，具体版本以芯片手册为准）。三种中断类型：
   - **SGI**：中断号 0-15，软件产生，每 CPU 私有
   - **PPI**：中断号 16-31，私有外设中断，每 CPU 私有
   - **SPI**：中断号 32 起，公共外设中断，所有 CPU 共享（**这就是第4章"中断号差偏移32"的来源**）
2. **GIC 中断使用四步**：①中断配置（优先级+路由到哪个CPU）→ ②注册中断服务程序 → ③使能中断 → ④配置外设模块中断（让模块能产生中断）。
3. **GIC 中断配置**：Bare-metal 和 RTOS 共享一张 irqsConfig 表：
   ```c
   #define DEFAULT_IRQ_CPU 1   // 未配置到的中断都由它响应
   struct GIC_AMP_IRQ_INIT_CFG irqsConfig[] = {
       GIC_AMP_IRQ_CFG_ROUTE(GPIO0_IRQn, 0xd0, CPU_GET_AFFINITY(0, 0)),
       GIC_AMP_IRQ_CFG_ROUTE(0, 0, CPU_GET_AFFINITY(DEFAULT_IRQ_CPU, 0)), /* sentinel */
   };
   struct GIC_IRQ_AMP_CTRL irqConfig = { .cpuAff=..., .defPrio=0xd0, ... };
   HAL_GIC_Init(&irqConfig);
   ```
   `GIC_AMP_IRQ_CFG_ROUTE(irqNum, Priority, CPU_GET_AFFINITY(cpuID, cpuCluster))`；优先级用默认值；cpuCluster 多见于大小核，RK3562 恒为 0。
4. **中断服务程序两部分结构**（GPIO 示例）：
   - **GIC 设置**：`HAL_IRQ_HANDLER_SetIRQHandler(GPIO0_IRQn, gpio_isr, NULL)` + `HAL_GIC_Enable(GPIO0_IRQn)`——所有中断通用。
   - **模块设置**：GPIO 方向/中断类型/回调/使能（`HAL_GPIO_SetIntType(..., GPIO_INT_TYPE_EDGE_RISING)` 等）——每个模块各不相同。
   - GPIO 32 个引脚共用一个中断信号，ISR 中调 `HAL_GPIO_IRQHandler(GPIO0, GPIO_BANK0)` 分发到具体引脚回调。
   - RTOS 可直接用 Bare-metal 接口，也可用 RT-Thread 封装（`rt_pin_attach_irq` / `rt_pin_irq_enable`）。
5. **Cortex-M NVIC**：支持平台 RK3588/3576/3562（Cortex-M0）。**Cortex-M0 最大接入 32 个中断，多出的中断需二级轮询 → 引入 INTMUX 机制**。NVIC 初始化已包含在 `HAL_Init()` 中。使用 INTMUX 时用 `HAL_INTMUX_SetIRQHandler / HAL_INTMUX_EnableIRQ` 封装接口，用法与 NVIC 原函数无异。MCU 直连中断走 NVIC，其余走 INTMUX。
6. **RISC-V IPIC**：支持平台 RK3568（RISC-V 核）。同样最多 32 个中断 + INTMUX 扩展。初始化在 `HAL_INTMUX_Init()`（内部调 `HAL_RISCVIC_Init()`）。用法与 NVIC 完全同构。

### 心智模型（统一的中断配置模板）

```
任何核/任何控制器，中断使用都是四步：
1. 配置表: GIC_AMP_IRQ_CFG_ROUTE / NVIC/IPIC 由HAL_Init搞定   [路由到哪个核]
2. 注册ISR: SetIRQHandler                                     [谁来处理]
3. 使能:   GIC_Enable / INTMUX_EnableIRQ                      [系统侧开关]
4. 模块侧: 模块自身中断类型/使能                              [设备侧开关]
特殊: GPIO类 32脚共用1个中断 → ISR里再分发；>32个中断的控制器 → INTMUX 二级扩展
```

### 对RV1126B的意义

- ✅ **通用原理适用**：四步中断配置模板、IRQ 表主从核共享、模块侧/GIC 侧分离、INTMUX 扩展思路、SGI/PPI/SPI 中断号分段（解释偏移32）。
- ⚠️ **需确认**：RV1126B AP 核的 GIC 版本、是否带 MCU/RISC-V 核及其控制器、各模块中断号——查 RV1126B TRM 与 SDK 的 irqsConfig 示例。

---

## Ch.8 模块（各外设在 HAL / RT-Thread / Kernel 三套平台的配置差异）

一句话定位：eMMC、UART、SPI FLASH、GMAC、PCIE、CPU Cache ECC、DDR ECC 各模块在三套运行平台下的配置与使用方式。

### 核心知识点

1. **eMMC**：
   - HAL：驱动分 SDIO 和 SDHCI 两种硬件控制器（源码 `hal/lib/src/`、`hal/middleware/sdhci/`），提供基础读写接口（`sdmmc_init`/`sdmmc_ioctrl`/`sdmmc_read`/`sdmmc_write`，以 RK3568 为例控制器基址 0xFE310000）。
   - RT-Thread：SDIO 有文件系统支持（`RT_USING_SDIO=y` 等），SDHCI 提供块读写（`RT_USING_SDHCI=y`）；配 elm-fat 文件系统（**SPI Nor 产品 sector size 必须改 4096**），mount_table 自动挂载或 `dfs_mount()` 手动挂载，`mkfs -t elm sd0` 格式化。
   - Kernel：参考《Rockchip_Developer_Guide_SDMMC_SDIO_eMMC_CN.pdf》。
2. **UART**（AMP 下最常用于独立调试串口）：
   - HAL 四步：①IOMUX（`HAL_PINCTRL_SetIOMUX`）②中断表配置 UART 中断（`GIC_AMP_IRQ_CFG_ROUTE(UART7_IRQn, 0xd0, ...)`）③初始化（`HAL_UART_Init`，**波特率 1500000**、8 数据位、1 停止位、无校验）。
   - RT-Thread：menuconfig 开 `RT_USING_UARTx` → 弱定义 `uart7_m1_iomux_config()` 重定义 → `g_uart7_board`（baud_rate = UART_BR_1500000）→ irqsConfig 表配中断。
   - Kernel：dtsi 已有全部 UART 配置直接开启；**AMP 下需在 rkxxxx-amp.dtsi 屏蔽其他系统使用的 UART**（`&uart7 { status="disabled" }`），同时把 UART 中断 route 到使用它的核（例：UART7 中断 69 route 到 CPU3）并声明时钟做资源隔离。
3. **SPI FLASH**：可选控制器三种——**FSPI**（灵活串行控制器，支持 Nor/Nand/Psram/SRAM、Dual/Quad/部分 Octal SPI、XIP、内置DMA）、**SFC**（串行Flash控制器，Dual/Quad、SDR、内置DMA）、**SPI**（通用，仅单线Standard SPI，外部DMA）。
   - HAL：HAL_SNOR 协议层，通过 flash id 识别颗粒（s_spiFlashbl 表，含 GD/兆易等型号参数）。
   - RT-Thread：`RT_USING_SNOR=y` + 选择 Host（FSPI/SFC/SPI），elm-fat 同上。
   - Kernel：参考 Linux Flash 文档。
4. **GMAC**：
   - HAL：`HAL_GMAC_MODULE_ENABLED`，步骤 = IOMUX + `GMAC_ETH_CONFIG` 表（PHY 接口模式 RGMII、phyAddr、reset 时序 {0,20,100}ms、txDelay 0x3C 等）+ 中断表配 GMAC0_IRQn。
   - RT-Thread：menuconfig 开 `RT_USING_GMAC0=y`，配 `rockchip_eth_config_table`（内容同 HAL），LWIP 网络协议栈支持（DHCP/静态IP，ping 验证）。
   - Kernel：**Linux+RTT 共存且 RTT 用 GMAC 时，Kernel DTS 需关闭对应 GMAC、声明 GMAC 时钟、把 GMAC 中断（例 105）route 给对应核**。
5. **PCIE**：Bare-metal/RT-Thread 下仅支持简单功能：控制器寄存器访问、CPU 访问外设（Bar、CFG 空间）、uDMA 传输、INTx legacy 中断。测试代码 `hal/test/hal/test_pcie.c`。
6. **CPU Cache ECC**：RK3568 平台支持，单 bit 错误可检测纠正、双 bit 可检测不可纠正可记录，支持手动注入错误验证。需在安全环境下操作（RT-Thread，参考 CacheECC 文档）。
7. **DDR ECC**：RK3568 平台支持 Sideband ECC（SEC/DED），HAL 和 Kernel 均有支持文档。

### 心智模型（三平台配置范式对照）

```
同一个外设，三套平台的配置套路：
HAL       : 全在 main.c 手工配 —— IOMUX + irqsConfig + HAL_xxx_Init
RT-Thread : menuconfig 开宏 —— RT_WEAK iomux 重定义 + uart_board/eth_config 表 + irqsConfig
Kernel    : DTS 声明式 —— dtsi 默认全开 → AMP场景反过来"关掉让渡"(&dev{disabled} + rockchip-amp节点收编中断/时钟/引脚)
AMP 关键纪律: 任何被非Linux系统使用的外设，Kernel 侧必须 status="disabled" + 资源登记，防止冲突
```

### 对RV1126B的意义

- ✅ **通用原理适用**：三平台配置范式、AMP 外设隔离纪律、UART 1500000 调试串口参数（瑞芯微惯例，RV1126B 大概率一致但需验证）。
- ⚠️ **需确认**：RV1126B 各模块的中断号、IOMUX 分组（m0/m1）、控制器基址、是否支持 FSPI/SFC、ECC 能力——按 RV1126B dtsi/TRM 确认。

---

## Ch.9 调试（一句话带过）

- Chapter-9 介绍调试手段：**串口调试**（默认波特率 **1500000**、8N1 无流控，U-Boot/HAL/RT-Thread 各自的启动输出特征，如 `AMP: Brought up cpu[3] with state 0x10, entry 0x01800000 ...OK`）、AP 端 OpenOCD（FT232H JTAG 小板，SMPMASK 选择调试核）与 MCU 端 Ozone（J-Link）。**串口调试细节详见另一份笔记《AMP调试与演示》**（交叉引用）。

## Ch.10 演示（一句话带过）

- Chapter-10 介绍性能测试（Coremark 整型、Linpack 浮点、tinymembench 内存、中断响应延迟——RK3568 AP HAL 中断延迟 avg 3.42us，RK3562 MCU avg 1.54us）与实时性演示（Linux cyclictest + RTOS 中断延迟测试，Min/Avg/Max/Now/Occurrence 指标）。**测试方法与数据详见另一份笔记《AMP调试与演示》**（交叉引用）。

## Ch.11 附录：术语表

| 缩写 | 全称 | 定义 |
|---|---|---|
| OpenAMP | Open Asymmetric Multi-Processing | 开源非对称多处理系统 |
| AMP | Asymmetric Multi-Processing | 非对称多处理系统 |
| HAL | Hardware Abstraction Layer | 硬件抽象层 |
| Bare-metal | — | 提供基于硬件抽象层的裸机开发库 |
| MailBox | MailBox | 一个简单的 APB 外设，允许 CPU/MCU 核心通过写操作产生中断来相互通信 |
| RPMsg | Remote Processor Messaging | 一种用于多核处理器之间通信的协议 |
| RTOS | Real-time Operating System | 实时操作系统 |
| RTT | RT-Thread | 中国开源社区主导开发的开源实时操作系统 |
| SDK | Software Development Kit | 软件开发工具包 |
| Kernel | Linux Kernel | Linux 内核 |
| Hypervisor | Virtual Machine Monitor | 虚拟机监视器 |
| Jailhouse | — | 针对工业级应用程序的小型虚拟机监视器 |

---

## 全篇心智模型串联

一条主线闭环：**编译配置 → 资源划分 → 启动 → 通信 → 调试**。

开发者先用 defconfig + its（Ch.3）声明"每个核跑什么系统、加载到哪、共享内存划在哪"；这背后是资源划分（Ch.4）——Linux 作为主核在 DTS 里 reserved-memory 圈出从核运行内存与共享内存、disable 掉让渡的外设并收编其中断/时钟/引脚，同时想清楚 Cache 一致性（AP-MCU 只能禁缓存或软件管理，AP-AP 可用硬件一致性）；上电后进入启动阶段（Ch.5），BootROM→SPL→U-Boot 在 CPU0 上先按 its 把 mcu.bin/amp 固件放到 load 地址释放从核，再加载 Kernel 由 Kernel 拉起剩余 SMP 核；系统都跑起来后靠通信方案（Ch.6）协作——共享内存承载 vring 数据、Mailbox/软中断/SGI 三种核间中断做通知、RPMsg/VirtIO 标准框架（单笔最大 496B）做消息传递、Hardware Spinlock 做原子保护；所有核各自接独立串口（1500000，Ch.9）看启动输出，用 OpenOCD/Ozone 调试，用性能测试（Ch.10）验证实时性收益。RV1126B 上套用这套模型时，只需把示例芯片的具体地址、核数、中断号替换为 RV1126B dtsi/SDK 中的实际值。

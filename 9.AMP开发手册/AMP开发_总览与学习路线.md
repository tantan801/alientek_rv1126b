# AMP 开发：总览与学习路线（RV1126B 视角）

> 本笔记基于两份文档整理：
>
> 1. **《瑞芯微多核异构系统开发指南》V1.2.0**（文件标识 RK-KF-YF-160，发布日期 2025-04-30，共约 138 页，公开资料）。这是瑞芯微官方的通用 AMP 原理文档，平台支持列表只覆盖 RK3588 / RK3576 / RK3568 / RK3562 / RK3358 / RK3308，**不含 RV1126B**。
> 2. **正点原子语雀《ATK-DLRV1126B AMP测试手册 V1.0》**：https://alientek.yuque.com/nfzuim/tsl6qb/vdysl1d78odwv642 。这是目前唯一针对 RV1126B 的 AMP 实操文档，开篇明确声明"**AMP 相关的不做技术支持，请自行研究代码**"，并给出两份参考文档：`Rockchip_RV1126B_Quick_Start_RT-Thread_MCU_CN.pdf` 和上述通用 AMP 指南。

---

## 一、核心结论

1. **AMP（Asymmetric Multi-Processing，非对称多处理）** 是在同一颗 SoC 上让不同处理器核心各自独立运行不同系统（如 A 核跑 Linux、MCU 核跑 RT-Thread）的方案；与之相对的 SMP 是多核协同跑同一个 OS。
2. **RV1126B 的 AMP 支持处于"尴尬地带"**：官方通用 AMP 指南 V1.2.0 的平台列表不含 RV1126B；正点原子有针对 RV1126B 的 AMP 测试手册，但明确不做技术支持，要求自行研究代码。
3. **两份文档的配合方式**：以语雀手册确定 RV1126B 的板级实操参数（串口、defconfig、烧录），以官方 PDF 学习 AMP 的通用原理与体系（启动、资源划分、RPMsg 通信、调试），平台差异需要自己兜底。
4. **RV1126B 的 AMP 形态是 AP + MCU**：Linux 跑在 A 核，MCU 小核跑 RT-Thread 或 RK HAL 裸机；参考文档路径为 `Rockchip_RV1126B_Quick_Start_RT-Thread_MCU_CN.pdf`。
5. **调试串口与普通 Linux 固件不同**：AMP 调试串口为 **UART4，波特率 1500000，TXD=GPIO6_A1，RXD=GPIO6_A0**。
6. **板级配置**：AMP 使用的板级配置为 `05_atk_dlrv1126b_automipi_amp_mcu_defconfig`——AMP 固件与正常 Linux 固件是不同的 defconfig，**不能混用**。
7. **官方采用"无监督 AMP"方案**：不使用虚拟化管理（Hypervisor），让实时系统获得更快的中断响应，满足电力、工控行业的硬实时要求。
8. **学习路线**：先跑通语雀的编译烧录、看串口 log 建立直观感受 → 再按 PDF 顺序补原理（启动方案 → 资源划分 → RPMsg 通信 → 调试），跳过与自己平台无关的章节。

---

## 二、AMP 是什么（心智模型）

### 2.1 SMP vs AMP：一个通俗类比

- **SMP（对称多处理）**：好比一个团队里多个能力相同的员工，共同服务于同一个老板（一个操作系统内核），任务由 OS 统一调度分配。手机、服务器上的多核 Linux 就是典型 SMP——4 个 A 核在同一个 Linux 内核眼里只是"更多的算力"。
- **AMP（非对称多处理）**：好比一栋楼里多个**互不隶属**的工作组，每层各有一套独立的管理体系。在 AMP 中，同一颗 SoC 的每个核（或核组）各自独立运行自己的系统：A 大核跑 Linux，MCU 小核跑 RT-Thread 或裸机 HAL，彼此通过约定好的通信机制（RPMsg/Mailbox）协作，而不是被同一个内核调度。

官方 PDF 的原话概括：多核异构系统"将同一颗 SoC 芯片中不同处理器核心分别独立运行不同平台"，把传统平台上"Linux 系统和实时系统两套完全独立的系统（两颗处理器 + 两套外围电路）"合二为一。

### 2.2 AP + AP 与 AP + MCU 两种形态

| 形态 | 结构 | 典型场景（PDF 案例） | 特点 |
|------|------|----------------------|------|
| **AP + AP** | A 核之间分组，各组跑不同系统 | 电力继电保护装置：一组跑 Linux 提供丰富外设（显示/USB/以太网），另一组 A 核跑 RTOS 做实时采集与保护响应 | 实时组也能享受 A 核高性能；通常是同构核分组 |
| **AP + MCU** | A 核跑 Linux，SoC 内置 MCU（Cortex-M0 / RISC-V 等）跑 RTOS 或裸机 | 扫地机器人：Linux 跑 WiFi/Camera/Audio 等复杂外设，MCU 跑 PWM/SPI/UART/ADC/GPIO 等简单外设做环境感知与运动控制 | 省去外挂 MCU，降低成本与体积；Linux 也能获得更完整的性能释放 |

**RV1126B 属于 AP + MCU 形态**（Linux + MCU 上的 RT-Thread/HAL，参考《Rockchip_RV1126B_Quick_Start_RT-Thread_MCU_CN.pdf》这一文档名即可印证）。

### 2.3 为什么要 AMP

1. **实时性**：Linux 不是硬实时系统；MCU 小核跑 RT-Thread/裸机可以获得微秒级甚至更快的中断响应。官方明确指出"无监督 AMP 不使用虚拟化管理，从而在运行实时系统时获得更快的中断响应"。
2. **低功耗 / 能效**：把特定任务分配到最适合的核心处理，让 SoC 发挥更好的性能与能效表现。
3. **成本与体积**：一颗 SoC 替代"主控 + 外挂 MCU"两套硬件，官方称具有"明显的性价比优势和产品体积优势"。
4. **隔离**：实时任务与 Linux 世界资源隔离（核、内存、外设各自划分，详见 PDF Chapter-4），实时侧不被 Linux 的抖动干扰。官方也预告未来会基于 RPMsg/RemoteProc 支持标准 OpenAMP，以及 Type-1 型 Hypervisor Jailhouse 做更强的隔离。

### 2.4 关键概念表

| 术语 | 含义 |
|------|------|
| **AP** | Application Processor，应用处理器（Cortex-A 核），本场景跑 Linux Kernel |
| **MCU** | SoC 内置的微控制器核（如 ARM Cortex-M0 或 RISC-V），跑实时系统或裸机 |
| **RTT / RT-Thread** | 开源实时操作系统（RTOS），AMP 中 MCU 侧的主要运行平台 |
| **HAL / Bare-metal** | 基于瑞芯微 RK HAL 硬件抽象层的裸机开发库，无 RTOS、最轻量 |
| **AMP 固件** | 将多个系统的镜像按 its 配置打包成的组合固件（如 `amp_linux.its` / `amp.its` / `amp_mcu.its`，见 PDF Chapter-3） |
| **its 打包** | FIT Image 的描述文件（.its），定义多镜像如何打包成一个 AMP 固件 |
| **RPMsg** | 核间通信协议方案，基于共享内存 + 核间中断的消息传递框架（PDF Chapter-6 重点） |
| **Mailbox** | 核间中断触发机制之一，另有软件中断触发、SGI 触发等底层方式 |
| **SMP** | Symmetric Multi-Processing，对称多处理：多核跑同一个 OS |
| **AMP** | Asymmetric Multi-Processing，非对称多处理：各核独立跑各自的系统 |

---

## 三、两份文档的关系与定位

| | 语雀《ATK-DLRV1126B AMP测试手册 V1.0》 | 官方《瑞芯微多核异构系统开发指南》V1.2.0 |
|---|---|---|
| **针对平台** | RV1126B（正点原子 ATK-DLRV1126B 开发板） | RK3588/3576/3568/3562/3358/3308，**不含 RV1126B** |
| **内容深度** | 极简，偏测试/跑通性质 | 138 页、11 章，完整体系：SDK、编译、资源划分、启动、通信、中断、模块、调试、演示 |
| **支持态度** | 明确声明"AMP 相关的不做技术支持，请自行研究代码" | 官方文档，但未覆盖本芯片 |
| **给出的参考** | 指向 `Rockchip_RV1126B_Quick_Start_RT-Thread_MCU_CN.pdf` 和通用 AMP 指南 | — |
| **可直接用的板级参数** | UART4 调试串口（1500000 波特率、GPIO6_A1 TXD / GPIO6_A0 RXD）、`05_atk_dlrv1126b_automipi_amp_mcu_defconfig` | 无（示例均基于其他平台） |

**结论**：
- **以语雀手册定板级参数**：串口、引脚、defconfig、编译烧录步骤以它为准。
- **以官方 PDF 学原理**：启动流程为什么这样设计、资源怎么划分、RPMsg 怎么通信、怎么调试，体系性知识看 PDF。
- **平台差异自己兜底**：PDF 中的具体地址、内存布局、示例均以 RK3562/3568 等平台为例，RV1126B 用户需自行到 RV1126B SDK 中查对应 dtsi / 板级配置确认，不能照搬。

---

## 四、官方 PDF 10 章体系速览

> 注：目录共 11 个条目，Ch11 为附录。

| 章节 | 一句话概括 |
|------|-----------|
| **Ch1 多核异构系统** | 概念入门：SMP vs AMP、AP+AP / AP+MCU 两种形态、各平台支持矩阵（含核数与运行平台）、电力继保和扫地机器人两个产品案例 |
| **Ch2 AMP SDK** | AMP SDK 源码目录结构导览：device / kernel / hal / rtos / u-boot / rkbin 各目录的作用 |
| **Ch3 编译配置** | 怎么编：统一编译配置文件、AMP 固件打包配置（amp_linux.its / amp.its / amp_mcu.its）、分区表、统一与单独编译命令（Kernel / RT-Thread / RK HAL / U-Boot） |
| **Ch4 资源划分** | AMP 的核心难题：CPU 核、内存（运行内存 + 共享内存）、外设（中断/引脚/时钟）在 Linux 与 RTOS/Bare-metal 两侧如何划分，以及 Cache 一致性的三种处理方式 |
| **Ch5 启动方案** | 谁先起来：Rockchip SoC 启动架构、AP+AP 与 AP+MCU 的各种启动组合示例（Kernel+RTT/HAL、RTOS+Bare-metal 等）、eMMC/SD 卡启动、快速启动方案（SPL、双存储） |
| **Ch6 通信方案** | 核间怎么说话：Mailbox/软件中断/SGI 等中断触发方式、底层接口、RPMsg 协议（标准框架、通信流程、Linux Kernel 与 RPMsg-Lite 适配）、编译配置与测试 Demo |
| **Ch7 中断** | 各类核的中断控制器与中断服务程序写法：Cortex-A 的 GIC、Cortex-M 的 NVIC、RISC-V 的中断控制器 |
| **Ch8 模块** | RTOS/Bare-metal 侧的外设驱动支持情况：eMMC、UART、SPI FLASH、GMAC、PCIE、CPU Cache ECC、DDR ECC |
| **Ch9 调试** | 串口调试（U-Boot / HAL / RT-Thread 启动输出）、AP 用 OpenOCD 调试、MCU 用 Ozone 调试的环境搭建与示例 |
| **Ch10 演示** | 性能与实时性实测：整型/浮点/内存/中断响应时间测试，实时性演示的测试方法、原理与结果 |
| **Ch11 附录** | 术语表与文档索引 |

---

## 五、学习路线建议

### 阶段 0：跑通（语雀手册，RV1126B 用户必读）

按语雀《ATK-DLRV1126B AMP测试手册》操作：
1. 准备**额外的 USB 转 TTL 串口线**接 AMP 调试串口：**UART4，波特率 1500000，TXD=GPIO6_A1，RXD=GPIO6_A0**（注意：这与看 Linux 串口 log 所用的口不同）。
2. 使用板级配置 `05_atk_dlrv1126b_automipi_amp_mcu_defconfig` 编译 AMP 固件并烧录。
3. 打开串口终端观察启动 log，亲眼看到 MCU 侧系统（RT-Thread/HAL）跑起来——这一步建立的直观感受比读 10 页原理都有用。

### 阶段 1：理解启动（PDF Ch5 + Ch1，必读）

- 先读 Ch1 建立 SMP/AMP、AP+AP/AP+MCU 的概念框架。
- 再读 Ch5 启动方案，重点看 **5.3 AP + MCU 启动方案（Linux + MCU RTOS/Bare-metal）**——这正是 RV1126B 的形态：理解上电后各核的启动顺序、谁负责拉起 MCU 侧系统、AMP 固件在启动链中的位置。
- 注意：Ch5 中 5.2 AP+AP 的多组合示例（RTOS+Bare-metal 等）RV1126B 用户**可略读**。

### 阶段 2：资源划分（PDF Ch4，必读但需换算）

- 重点理解三类资源如何划分：**CPU 核**（哪些核归 Linux、哪些归 MCU）、**内存**（运行内存 + 共享内存两端各多少）、**外设**（中断、引脚、时钟归属）。
- 理解 **Cache 一致性**（4.5 节，V1.1.0 版新增；V1.2.0 又补充了 rpmsg 共享内存启用 cache 的说明）——这是 AMP 里最容易踩的隐性问题。
- PDF 中的具体地址/大小以 RK3562/3568 为例，**RV1126B 需到 SDK 中查对应 dtsi 与板级文件确认**。

### 阶段 3：核间通信（PDF Ch6，必读）

- 理解核间中断触发（Mailbox/软件中断/SGI）与 RPMsg 协议的标准框架、通信流程。
- 重点看 **6.3.3 RPMsg 适配**（Linux Kernel 侧与 MCU 侧 RPMsg-Lite）和 **6.5 RPMsg 测试示例**，跑通 Kernel 与 RTT 之间的消息收发 Demo。
- 这是未来把实时任务与 Linux 多媒体业务联动起来的基础。

### 阶段 4：调试手段（PDF Ch9，按需选读）

- 9.1 串口调试：看懂 U-Boot / HAL / RT-Thread 各阶段启动输出，排查启动卡死。
- 9.2/9.3 OpenOCD（AP）与 Ozone（MCU）调试：需要额外调试器硬件，**按需选读**，初期可跳过。

### 可跳过 / 略读的内容（RV1126B 用户）

| 章节 | 处理建议 |
|------|----------|
| Ch2 AMP SDK 目录结构 | 略读，对照自己手里的 RV1126B SDK 目录即可 |
| Ch3 编译配置 | **必读** its 打包部分；具体编译命令对照语雀手册与板级 defconfig |
| Ch5 中 AP+AP 组合、5.4~5.6 快速启动 | 略读 |
| Ch7 中断 | 按需：写 MCU 侧中断服务程序时再回来查 |
| Ch8 模块 | 按需：用到某个外设（UART/GMAC 等）在 RTT/HAL 侧的驱动时再查 |
| Ch10 演示 | 略读，了解实时性数据量级即可 |
| Ch11 附录 | 术语表值得扫一眼 |

---

## 六、坑点与预期

1. **官方不提供 RV1126B 的 AMP 技术支持**。语雀手册开篇即声明"AMP 相关的不做技术支持，请自行研究代码"——AMP 在 RV1126B 上属于"能用但自担风险"的领域，遇到问题主要靠读 SDK 源码和参考文档。
2. **PDF 平台描述多为 RK3562/3568 等示例，不能照搬**。所有具体的内存地址、大小、中断号、外设配置，RV1126B 需查 SDK 对应 dtsi / 板级文件确认；PDF 的价值在于**方法和体系**，不是参数表。
3. **需要额外的串口硬件**。AMP 调试走 UART4（1500000 波特率，TXD=GPIO6_A1、RXD=GPIO6_A0），与日常看 Linux log 的调试串口不是同一个，需要准备 USB 转 TTL 模块和杜邦线。
4. **AMP 固件与正常 Linux 固件是不同 defconfig，不能混用**。AMP 使用 `05_atk_dlrv1126b_automipi_amp_mcu_defconfig`；资源划分后，被划给 MCU 的核/内存/外设在 Linux 侧不可见也不可用，刷回普通固件前注意备份。
5. **无监督方案的代价**：官方采用无虚拟化管理的无监督 AMP，换来的是硬实时性能，但意味着没有 Hypervisor 级别的资源保护——两侧的资源划分要靠开发者自己保证不冲突。
6. **预期管理**：目前公开资料只有"测试手册"级别，没有 RV1126B 专属的完整 AMP 开发指南；`Rockchip_RV1126B_Quick_Start_RT-Thread_MCU_CN.pdf` 是另一份需要自行获取研读的参考。

---

## 七、RV1126B 实战关联

你当前的 RV1126B 项目主线是**摄像头采集 / RTSP 推流 / 多媒体处理**，这些都跑在 Linux 侧（A 核）。AMP 提供的想象空间是：

- **实时控制任务下沉到 MCU**：例如云台/电机控制、传感器轮询、GPIO 精确时序操作、IR-CUT 切换等对时序抖动敏感的任务，放到 MCU 侧跑 RT-Thread，避免受 Linux 调度抖动影响；Linux 继续专注跑多媒体 pipeline。
- **低功耗/常驻任务**：需要"系统大部分时间休眠、小核值守"的场景（如移动侦测的预处理唤醒），MCU 侧天然适合承担。
- **核间联动走 RPMsg**：MCU 采集/检测到事件后通过 RPMsg 通知 Linux 侧做出反应（触发录像、推流参数调整等），通信框架正是 PDF Ch6 的内容。

**诚实的定位**：以上是**方向而非现成方案**。RV1126B 没有官方完整 AMP 支持，语雀手册明确不提供技术支持；动手前应先按学习路线把固件跑通、确认板上有可用的 AMP 生态，再评估把具体业务任务迁移到 MCU 侧的可行性与收益。不要在项目关键路径上押注 AMP，除非已验证跑通。

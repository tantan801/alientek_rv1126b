# AMP 编译烧写与调试串口 —— 操作笔记（ATK-DLRV1126B）

> 文档来源：语雀《ATK-DLRV1126B AMP测试手册V1.0》
> https://alientek.yuque.com/nfzuim/tsl6qb/vdysl1d78odwv642
> 辅助参考（网盘）：
> - `108、RK官方文档\cn\RV1126B\Quick-start\Rockchip_RV1126B_Quick_Start_RT-Thread_MCU_CN.pdf`
> - `208、RK官方文档\cn\Common\AMP\Rockchip_Developer_Guide_AMP_CN.pdf`

> 注意：正点原子官方声明 **"AMP相关的不做技术支持，请自行研究代码"**。本笔记为个人研究整理，遇到问题以 SDK 源码和 RK 官方文档为准。

---

## 一、核心结论

1. **RTT 和 HAL 的调试串口是 UART4，波特率 1500000（1.5M）**，由 `rv1126b-amp.dtsi` 定义；AP（Linux）侧的调试串口是另一个，两者互不通用。
2. UART4 对应引脚为 **GPIO6_A1（RXD）/ GPIO6_A0（TXD）**（uart4m2_xfer_pins，查 `rv1126b-pinctrl.dtsi` 确认），IO 电平域为 3.3V，串口模块需拨至 **TTL + 3.3V**。
3. AMP 固件使用**独立的板级配置文件** `05_atk_dlrv1126b_automipi_amp_mcu_defconfig`（`./build.sh lunch` 选序号 5，序号可能随 SDK 更新变化，**认准文件名**），编译后生成 `<SDK>/rockdev/update.img` 整包烧录。
4. MCU 固件通过 **amp_mcu.its（FIT 格式）** 打包进 AMP 镜像，U-Boot 启动时先加载 mcu.bin 到指定 RAM 地址再启动 Linux（PDF 示例中地址为 0x08200000，**该值以 RK3562 为例，RV1126B 的实际加载地址需查 rv1126b-amp.dtsi 确认**）。
5. 官方调试串口参数为 **1500000 / 8 数据位 / 1 停止位 / none 校验 / none 流控**，PC 端串口工具必须按此设置，否则完全看不到输出。

---

## 二、知识点解析

### 2.1 为什么要给 RTT/HAL 单独接一个串口

AMP（Asymmetric Multi-Processing，异构多核）方案下，一块板同时跑两套系统：

- **AP 核**：跑 Linux，它的调试串口是普通调试口，输出的是 U-Boot / Kernel / init 的日志；
- **MCU 核 / 独立核**：跑 RT-Thread（RTT）或 HAL 裸机程序，它不是 Linux，**不会往 Linux 的 console 打日志**，它的日志从自己专属的 UART4 出来。

所以只接 AP 调试串口时，你只能看到 Linux 启动，**完全看不到 RTT/HAL 系统的启动过程**。想观察 MCU 侧，必须额外接一个 USB-TTL 串口模块到 UART4 对应的 GPIO 引脚上。这就是本节"调试串口"特指 UART4 的原因。

（本节内容与 sysvinit 无关：sysvinit 是 AP 侧 Linux 的 init 系统，AMP 的 MCU 固件不经过它。）

### 2.2 电平匹配：为什么选 3.3V 而不是想当然

串口模块通常有 TTL/RS232 切换和 3.3V/5V 电平切换。**不能凭经验默认接 5V**——RV1126B 的 IO 电压域由硬件设计决定，正点原子手册明确 GPIO6_A1/A0 支持 3.3V，所以两个拨码开关拨至：**上方 TTL，下方 3.3V**。

规范做法是查 dtsi 确认 IO 电压域（引脚复用与电压域信息都在设备树里），而不是照抄别的板子的接法。接错电平（比如 5V 打到 3.3V 域的引脚）有烧毁 IO 的风险。

### 2.3 defconfig 机制：切配置 = 换整套资源划分

普通 Linux 固件和 AMP 固件是**两套不同的板级配置文件（defconfig）**。AMP 配置会把部分内存、外设（如 UART4）、中断从 Linux 侧划走，分给 RTT/HAL 使用——对应 RK AMP 开发指南里的"资源划分"章节（分区表 parameter.txt、共享内存 shm_base/rpmsg_base、各核运行地址等都在配置文件和 its 文件里规划）。

因此 `./build.sh lunch` 选了 AMP defconfig 后编出来的 update.img 是**完整的 AMP 系统**，不是"普通系统 + 补丁"。切换配置等于整套资源划分全部改变，两种固件不能混着对比。

### 2.4 amp_mcu.its 打包：U-Boot 先拉起 MCU 再启动 Linux

AMP 固件采用 U-Boot 原生支持的 **FIT（Flattened Image Tree）格式**打包。RK 提供三种 its 方案：

| its 文件 | 部署方案 |
|---|---|
| amp_linux.its | Linux + AP 核 RTOS/Bare-metal |
| amp.its | 纯 RTOS + Bare-metal（无 Linux） |
| amp_mcu.its | **Linux + MCU RTOS/Bare-metal**（本板方案） |

启动流程（PDF《AMP开发指南》Chapter-5 示例，**PDF 以 RK3562 为例**）：Bootloader 在 CPU0 上运行，U-Boot 读取 its 中 `loadables` 指定的 mcu.bin，加载到 `load` 指定的 RAM 地址（PDF 示例为 `0x08200000`），延时 `udelay`（示例 1 秒）后启动 MCU 固件，U-Boot 继续在 CPU0 上加载启动 Linux Kernel。

【补充】**0x08200000 是 RK3562 的示例地址，RV1126B 的 MCU 固件实际加载地址、共享内存（shm_base/rpmsg_base）布局需查 `<SDK>/kernel/arch/arm64/boot/dts/rockchip/rv1126b-amp.dtsi` 及 SDK 内的 its 文件确认，不可直接套用。**

---

## 三、操作步骤

> 环境说明：以下命令在 **Ubuntu 虚拟机（用户名 alientek）** 中执行，SDK 实际路径为
> **`/home/alientek/atk_dlrv1126b_linux6.1_sdk`**。
> 文中 `<SDK>` 均指该路径，可直接替换后复制执行。
> 可用 `ssh alientek@192.168.1.104`（板子 IP，root/root）+ Python pandas/paramiko 远程操作。

### 批次 0：确认 SDK 路径与编译环境

```bash
# 目的：确认 SDK 存在、build.sh 可用
SDK=/home/alientek/atk_dlrv1126b_linux6.1_sdk
ls $SDK/build.sh && ls $SDK | head -30
```

**预期结果**：`build.sh` 存在，目录下可见 `buildroot/`、`kernel/`、`u-boot/`、`device/`、`rockdev/` 等 SDK 标准目录。

### 批次 1：从 dtsi 核实调试串口与引脚

```bash
# 目的：确认 AMP 方案下 RTT/HAL 的调试串口是 UART4、波特率 1500000
grep -rn "uart4" <SDK>/kernel/arch/arm64/boot/dts/rockchip/rv1126b-amp.dtsi

# 目的：查 uart4m2_xfer_pins 对应的 GPIO 引脚
grep -n "uart4m2" <SDK>/kernel/arch/arm64/boot/dts/rockchip/rv1126b-pinctrl.dtsi
```

**预期结果**：
- `rv1126b-amp.dtsi` 中可见 UART4 作为 RTT/HAL 的调试串口（console），波特率 `1500000`；
- `rv1126b-pinctrl.dtsi` 中 `uart4m2_xfer_pins` 对应 **GPIO6_A1、GPIO6_A0**，与底板上丝印的两个引脚一致。

### 批次 2：串口模块硬件连接（在断电的开发板上操作）

| 串口模块 | 开发板 | 说明 |
|---|---|---|
| TXD | GPIO6_A1 | **交叉连接**（模块发 → 板收） |
| RXD | GPIO6_A0 | **交叉连接**（模块收 → 板发） |
| GND | 开发板 GND | 杜邦线，共地必须接 |
| Type-C | PC | 串口模块供电与数据 |

拨码开关设置：

| 开关 | 位置 | 原因 |
|---|---|---|
| 上方开关 | **TTL** | UART4 是 TTL 电平，不是 RS232 |
| 下方开关 | **3.3V** | GPIO6_A1/A0 为 3.3V 电压域，接 5V 有烧 IO 风险 |

**预期结果**：接线完成、开关拨好，模块通过 Type-C 在 PC 上枚举出 COM 口（设备管理器可查到端口号）。

### 批次 3：选择 AMP 板级配置并编译

> 没编译过 SDK 的，先看网盘 `09、用户手册\01、开发文档\01【正点原子】ATK-DLRV1126B_SDK开发手册V1.0.pdf` 中"板级配置文件"一节。

```bash
# 目的：选择 AMP 板级配置文件
cd <SDK>
./build.sh lunch
```

**预期结果**：打印配置列表，其中 `05_atk_dlrv1126b_automipi_amp_mcu_defconfig` 对应**序号 5**。
**注意：序号可能随 SDK 更新变化，认准配置文件名称 `amp_mcu` 字样，不要背序号。**

```bash
# 目的：输入 5 选择 AMP 配置（若序号变化，输入对应的新序号）
5

# 目的：一键编译打包（耗时较长，可加 -j 并行）
./build.sh
```

**预期结果**：编译完成后在 `<SDK>/rockdev/` 生成 **`update.img`** 整包固件。

```bash
# 验证产物
ls -lh <SDK>/rockdev/update.img
```

### 批次 4：烧录 update.img

【补充：手册此部分以截图讲解，此处为 RK 平台标准流程】

- **Windows 端**：用瑞芯微开发工具（RKDevTool / DriverAssistant 安装驱动）。开发板进入 Loader 或 Maskrom 模式（按住 Recovery/更新键再上电，具体见开发板用户手册），在"升级固件"页选择 `<SDK>/rockdev/update.img`（Windows 共享/拷贝出来）→ 升级。
- **Linux 端**：可用 `upgrade_tool`：

```bash
# 目的：Linux 下烧录整包（板子需先进入 Loader/Maskrom 模式）
sudo upgrade_tool uf <SDK>/rockdev/update.img
```

**预期结果**：烧录进度 100%，提示升级成功，开发板自动重启。

### 批次 5：上电抓 RTT/HAL 串口 log

PC 端串口工具（MobaXterm / SecureCRT / XShell / sscom 等）参数**必须**设为：

| 参数 | 值 |
|---|---|
| 波特率 | **1500000（非常规！不是 115200）** |
| 数据位 | 8 |
| 停止位 | 1 |
| 校验 | none |
| 流控 | none |

开发板上电，观察 UART4 串口输出。

**预期结果**（参考 RK AMP 开发指南 Chapter-9 的典型输出）：

1. U-Boot 阶段可看到类似 AMP 拉核日志（PDF 以 RK3562 为例）：
   ```
   AMP: Brought up cpu[3] with state 0x10, entry 0x01800000 ...OK
   ```
   【补充：RV1126B 的 cpu 编号与 entry 地址不同，以实际输出为准】
2. HAL 裸机时可见 banner：
   ```
   ****************************************
   Hello RKxxx Bare-metal using RK_HAL!
   Rockchip Electronics Co.Ltd
   ****************************************
   ```
3. RT-Thread 时可见 banner：
   ```
    \ | /
   - RT -     Thread Operating System
    / | \     4.x.x build ...
   2006 - 2022 Copyright by RT-Thread team
   ```

### 批次 6：AP + MCU 联合测试

【补充：手册此节原文为截图，无法抓取，以下为验证思路，具体以 SDK 源码为准】

1. **AP 侧（Linux 起来后）**：串口/SSH 登录 Linux（192.168.1.104，root/root），确认 rpmsg 通道节点：
   ```bash
   ls /dev/rpmsg*
   # 预期：出现 rpmsg0 / rpmsg_ctrl0 等节点，说明 AP 与 RTT/HAL 的 RPMsg 通信通道已建立
   ```
2. **MCU 侧（RTT）**：在 UART4 的 RT-Thread shell（msh）里敲命令（`help` / `ps` / SDK 示例自带的收发命令），验证 MCU 系统独立运行且可与 AP 互通。
3. 对照 SDK 中 AMP demo 源码（rpmsg 示例工程）确认测试命令与预期输出。

---

## 四、坑点与注意事项

1. **波特率必须 1500000**：串口工具若按习惯设成 115200，UART4 上**一个字节都收不到**，会误以为硬件接错。这是瑞芯微全系默认调试串口参数（1500000/8/1/none/none）。
2. **TXD/RXD 要交叉接**：模块 TXD → GPIO6_A1（板收），模块 RXD → GPIO6_A0（板发）。直连会导致"只发不收"，无任何输出。
3. **GND 必须接**：忘接共地，电平无参考点，输出乱码或全无。
4. **电平选 3.3V 不是 5V**：GPIO6_A1/A0 是 3.3V 电压域，拨到 5V 档有烧毁 IO 的风险。拿不准时先查 dtsi/原理图确认电压域。
5. **defconfig 别选错**：`05_atk_dlrv1126b_automipi_amp_mcu_defconfig` 是 AMP 固件；普通 Linux 固件是另一个 defconfig。选错编译出来的是完全不同的系统（资源划分不同），序号会变，**认名称不认序号**。
6. **官方不做技术支持**："AMP相关的不做技术支持，请自行研究代码"。问题自行查 RK 官方 PDF（网盘 108/208 目录）与 SDK 源码。

---

## 五、与 RV1126B 实战关联

- 本项目主线是**摄像头 / RTSP 多媒体开发**，AMP（Linux + MCU RTT/HAL）属于扩展研究。AMP 编译出的 `update.img` 是**一套独立的完整系统**，烧录后会**直接替换开发板出厂系统**（含出厂的驱动与演示环境）。**烧录前务必备份出厂固件**（可用 RKDevTool 先读回 Backup Image，或保留原厂 update.img），否则摄像头/RTSP 演示环境需要重新配置。
- 抓 RTT/HAL log 需要额外的 USB-TTL 串口模块（一次硬件投入，长期可用），且占用一个 USB 口；做多媒体调试时 PC 端会同时挂：AP 调试串口 + UART4 串口 + 网口（RTSP 拉流），注意端口管理。
- 若后续做"AP 跑 RTSP 服务 + MCU 跑低功耗/传感采集"这类异构方案，本节的 AMP 编译烧写流程是前置基础；MCU 与 AP 间通信走 RPMsg（`/dev/rpmsg*`），地址划分以 `rv1126b-amp.dtsi` 为准。

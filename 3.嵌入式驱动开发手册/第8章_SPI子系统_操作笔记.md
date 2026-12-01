# ATK-DLRV1126B 嵌入式驱动开发手册 第8章 — SPI子系统 笔记

> **来源**（正点原子语雀）：[第八章 SPI子系统](https://alientek.yuque.com/nfzuim/tsl6qb/un1mb5c9tav07si0)
> **整理日期**：2026-11-27　**标注**：【原文】=手册抓到的部分；【✅实测】=2026-11-27 板端/内核核对；【补充】=我的整理
> **⚠️ 内容完整性说明**：本篇手册正文的**实验段（4 开发板SPI接口/5 测试方法）网页抓取失败**（`/markdown` 端点返回空），只拿到第 1~2 节理论（SPI 基础 + SPI 子系统简介）。**实验操作步骤部分我按「内核实测 + SPI 通用做法」补充，并明确标注，不冒充手册原文**。等能打开原文时再回填核对。
> **本章性质**：SPI 子系统偏理论，实操通常是设备树加 spidev 节点 + 用户态测试。

---

## 1. SPI 基础【原文】

SPI（Serial Peripheral Interface）= 同步串行全双工总线，MCU 与外设高速短距通信。

### 1.1 四根信号线

| 线 | 全称 | 作用 |
|---|---|---|
| MOSI | Master Out Slave In | 主发从收 |
| MISO | Master In Slave Out | 主收从发 |
| SCLK | Serial Clock | 主设备产生的时钟 |
| SS/CS | Slave Select | 片选，低电平选中从设备 |

- **全双工**：MOSI/MISO 同时工作；数据帧通常 8 位或 16 位
- **CPOL（时钟极性）**：0=空闲低电平，1=空闲高电平
- **CPHA（时钟相位）**：0=第一边沿采样，1=第二边沿采样
- 两者组合出 SPI 的 4 种模式（Mode 0~3）

### 1.2 通信过程

初始化（频率/CPOL/CPHA）→ 拉低 SS 选中从设备 → SCLK 驱动、MOSI 发/MISO 收 → 拉高 SS 结束。

### 1.3 优缺点与对比

**优点**：高速（通常高于 I2C）、全双工、协议简单无握手。
**缺点**：引脚多（每个从设备一个 SS）、短距、无统一标准。

| 对比 | SPI | I2C | UART |
|---|---|---|---|
| 线数 | 4+ | 2 | 2 |
| 速度 | 高 | 中 | 较低 |
| 同步 | 同步 | 同步 | 异步 |
| 寻址 | 片选线 | 地址帧 | 点对点 |

**典型应用**：Flash/EEPROM、传感器、LCD/OLED、RTC、ADC/DAC。

---

## 2. SPI 子系统【原文】

Linux SPI 子系统特点：高效同步全双工、设备树描述硬件、统一用户空间接口（`/dev/spidevX.Y`）、支持多种从设备。

组成：SPI 核心（framework+API）、SPI 主控制器驱动、设备树绑定、用户空间接口、时钟/中断管理。

---

## 3. 板端/内核 SPI 现状【✅实测 — 本章最有价值的部分】

虽然实验段抓不到，但我把**这台板子真实的 SPI 资源**核实清楚了：

| 检查项 | 实测结果 |
|---|---|
| 内核配置 | `CONFIG_SPI_ROCKCHIP=y`（控制器驱动启用）、`CONFIG_SPI_SPIDEV=y`（用户态 spidev 启用）✅ |
| SPI 驱动源码 | `drivers/spi/` 有 `spidev.c`、`spidev-rkmst.c`、`spidev-rkslv.c` ✅ |
| dtsi 里的 SPI 控制器 | `spi0: spi@211e0000`（`rockchip,rv1126b-spi`）、`fspi1: spi@208c0000`（`rockchip,rv1126b-fspi`）✅ |
| 板端 `/dev/spidev*` | **当前没有**（出厂设备树未默认导出 spidev 从设备） |
| 板端 `/sys/bus/spi/devices/` | 空（无 spi 从设备注册） |

**结论**：驱动和配置都已就绪，但要通过 `/dev/spidevX.Y` 操作 SPI，需要先在**设备树里给 SPI 控制器加一个 spidev 子节点**，重编设备树/内核并烧写，板端才会出现 `/dev/spidevX.Y`。

---

## 4. 实验操作【补充 — 基于内核现状的通用做法，非手册原文】

> ⚠️ 以下为 SPI 子系统的标准操作套路，手册原文实验段未抓到，供参考；具体引脚/节点名请以你能打开的手册原文为准。

### 4.1 设备树加 spidev 节点（HOST，需重编烧写）

在 SPI 控制器节点（如 `&spi0`）下追加 spidev 子节点：

```dts
&spi0 {
    status = "okay";
    spidev@0 {
        compatible = "spidev";
        reg = <0>;                    // 片选 0 → /dev/spidev0.0
        spi-max-frequency = <10000000>;   // 10MHz
        status = "okay";
    };
};
```

编译设备树/内核 → 烧写 → 板端应出现 `/dev/spidev0.0`。

### 4.2 用户态测试（TARGET）

```bash
# 确认 spidev 设备出现
ls -l /dev/spidev*

# 看 SPI 总线/设备
ls /sys/bus/spi/devices/
ls /sys/bus/spi/drivers/
```

读写测试通常要写一个小 C 程序用 `ioctl()`（SPI_IOC_MESSAGE）收发，或用 `spidev_test` 工具（内核 `tools/spi/` 下有源码）。这部分手册实验段抓不到，不展开。

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| 内核 CONFIG_SPI_SPIDEV=y | 已启用 | ✅ 实测 |
| Rockchip SPI 控制器驱动 | 已启用 | ✅ 实测 |
| dtsi 有 spi0/fspi1 节点 | 存在 | ✅ 实测 |
| 设备树加 spidev 子节点 + 烧写 | 出现 /dev/spidev0.0 | ⏳ 待做（需手册原文确认引脚） |
| spidev 读写测试 | 收发数据 | ⏳ 待做 |

---

## 6. 已知注意点【补充】

- **本章手册实验段缺失**：等能打开原文（尤其"开发板 SPI 接口""SPI 测试方法"两节）时回填，以原文引脚为准
- **spidev 需设备树导出**：驱动有 ≠ 设备节点存在，必须加 spidev 子节点并烧写
- **别碰 fspi1**：`spi@208c0000` 是 FSPI（可能接 Flash），改它可能影响启动介质
- **CPOL/CPHA 要与从设备手册一致**：接传感器/Flash 前先查其 SPI 模式

## 7. 待办清单

- [ ] 打开手册原文补全第 3~5 节实验内容（网页抓取受限）
- [ ] 拿到原文后核对引脚，决定是否做 spidev 实验
- [ ] （若做）加 spidev 节点 → 编译烧写 → /dev/spidevX.Y 读写测试

---

## 8. 深度解析：spidev 数据流与 SPI 模式【对齐第 3 章规格】

> 函数名/行号来自本机内核 `kernel-6.1/drivers/spi/spidev.c`（2026-11-27 核对）。本章手册实验段缺失，以下解析对象为"内核里真实存在的 spidev 机制"，同样有源码依据。

### 8.1 `/dev/spidev0.0` 名字怎么来的

`spidevX.Y`：`X` = SPI 总线（控制器）编号，`Y` = 片选号（CS）。`spidev0.0` = 第 0 路 SPI 的片选 0。

设备树 `spidev@0` 里的 `reg = <0>` 决定 `Y=0`；控制器节点 `spi0: spi@211e0000` 决定 `X=0`。**又是一个"两级编号"——和 pwmchipN/通道、i2c 适配器-地址完全同构。**

### 8.2 一次用户态 SPI 收发的调用链

```
用户程序 ioctl(fd, SPI_IOC_MESSAGE(1), &xfer)
  → spidev_ioctl()            [spidev.c:345]
  → spidev_get_ioc_message()  [spidev.c:201]  从用户态拷贝 spi_ioc_transfer
  → spi_sync()                [spidev.c:105]  同步提交给 SPI 核心
  → Rockchip SPI 控制器驱动 → 写寄存器 → MOSI/MISO/SCLK/CS 线上波形
```

`struct spi_ioc_transfer` 的关键字段（对应一次全双工传输）：

| 字段 | 作用 |
|---|---|
| `tx_buf` / `rx_buf` | 发送/接收缓冲区（可同时非空 = 全双工） |
| `len` | 本次传输字节数 |
| `speed_hz` | 本次速率（0 = 用设备树 `spi-max-frequency`） |
| `bits_per_word` | 每帧位数（通常 8） |
| `cs_change` | 传完是否拉高片选（0=保持选中，便于连续传） |
| `delay_usecs` | 传输后插入的延时 |

### 8.3 CPOL/CPHA 四种模式详解

| 模式 | CPOL | CPHA | 空闲时钟电平 | 采样边沿 |
|---|---|---|---|---|
| Mode 0 | 0 | 0 | 低 | 上升沿（第 1 边沿） |
| Mode 1 | 0 | 1 | 低 | 下降沿（第 2 边沿） |
| Mode 2 | 1 | 0 | 高 | 下降沿（第 1 边沿） |
| Mode 3 | 1 | 1 | 高 | 上升沿（第 2 边沿） |

**配置必须和从设备 datasheet 一致**，否则读到全 0 或全 0xFF（最典型的 SPI 调试 symptom）。设置方式：设备树 `spi-mode` 属性，或用户态 `ioctl(fd, SPI_IOC_WR_MODE, &mode)`。

### 8.4 为什么驱动已启用却还没有 `/dev/spidev*`

`CONFIG_SPI_SPIDEV=y` 只把 spidev 驱动**编进内核**，驱动不会凭空创建设备节点。内核设备模型要求：设备树里存在一个 `compatible = "spidev"` 的子节点，控制器驱动才会为它 bind 一个 spidev 设备，进而生成 `/dev/spidevX.Y`。

> 这和 GPIO 子系统"gpiochip 在 ≠ /sys/class/gpio/gpio103 在，必须 echo export"是同一个道理：**驱动具备能力 ≠ 设备节点存在，设备树/用户操作负责实例化。** 这也解释了第 3 节实测"驱动和配置都在，但板端无 /dev/spidev*"。

### 8.5 spidev 的适用边界

spidev 把 SPI 暴露给用户态，调试极其方便（一个 C 程序 + ioctl 就能收发），但每次 ioctl 都有内核态/用户态切换开销。高速连续传输（屏幕刷屏、Flash 大块读写）应在内核写专用驱动走 DMA，别用 spidev——这是嵌入式 SPI 选型的基本原则。

### 8.6 心智模型一句话

> spidev = 把 SPI 控制器包装成 `/dev/spidevX.Y` 字符设备；设备树负责"生"出这个节点（`reg` 定片选），`ioctl(SPI_IOC_MESSAGE)` 负责"发"一次全双工传输，CPOL/CPHA 必须和从设备对齐。

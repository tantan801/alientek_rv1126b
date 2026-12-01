# ATK-DLRV1126B 嵌入式驱动开发手册 第9章 — UART子系统 操作笔记

> **来源**（正点原子语雀）：[第九章 UART子系统](https://alientek.yuque.com/nfzuim/tsl6qb/milhxqfxth9xcg9s)
> **整理日期**：2026-11-27　**标注**：【原文】=手册；【✅实测】=2026-11-27 板端/内核核对；【⚠️纠错】=手册与实际不符处
> **本章性质**：⚠️ 理论 + **半实操**：查 tty 节点板端可做；**启用 uart2 需改设备树 → 重编内核 → 烧写**（改变设备状态，谨慎）

---

## 0. 一句话看懂

UART = 异步串口（TX 发 / RX 收，无时钟线，靠波特率约定同步）。本章认两件事：① 设备树里 `uart2` 节点怎么变成板端的 `/dev/ttyS2`；② 用"TX 接 RX 回环"验证串口收发（因为板上没接串口外设）。

---

## 1. UART 基础【原文速记】

| 概念 | 含义 |
|---|---|
| 波特率 | 传输速率（bps），常用 115200，收发双方必须一致 |
| 数据位/停止位/校验位 | 帧格式：典型 8N1（8 数据位、无校验、1 停止位） |
| 异步 | 无时钟线，靠起始位对齐采样 |
| 特点 | 硬件简单成本低、设备兼容性广、内核 tty 接口标准（open/read/write） |

应用：连模块（GPS/4G/蓝牙）、调试口、RS485（半双工工业总线）。

---

## 2. UART 子系统组成【原文速记】

```
用户空间：  /dev/ttyS2   stty / minicom
─────────────────────────────
tty 层：    tty 核心 + 线路规程（N_TTY）
UART 驱动： rockchip/8250 dw-apb-uart 驱动（中断收发、缓冲）
硬件：      UART 控制器（TX/RX 引脚、波特率发生器）← pinctrl 引脚复用
```

内核配置在 `alientek_rv1126b_defconfig` 的 SERIAL 相关项；设备树节点在 `rv1126b.dtsi`。

---

## 3. 开发板 UART 资源【原文 + ✅实测】

### 3.1 设备树 uart2 节点【原文 + 纠错】

`kernel/arch/arm64/boot/dts/rockchip/rv1126b.dtsi`（【✅实测】行号核对：uart2 在 2594 行）：
```dts
uart2: serial@21170000 {
    compatible = "rockchip,rv1126b-uart", "snps,dw-apb-uart";
    reg = <0x21170000 0x100>;
    interrupts = <GIC_SPI 58 IRQ_TYPE_LEVEL_HIGH>;
    dmas = <&dmac 5>, <&dmac 4>;
    clocks = <&cru SCLK_UART2>, <&cru PCLK_UART2>;
    pinctrl-0 = <&uart2m0_xfer_pins &uart2m0_ctsn_pins &uart2m0_rtsn_pins>;
};
```

⚠️【⚠️纠错】手册原文"基地址为 0xff0c0000"是笔误——同一句里的 `reg = <0x21170000>` 才是真的，0xff0c0000 是其他芯片手册的残留。

⚠️【⚠️纠错】手册说底板引出的是 UART2；`rv1126b.dtsi` 的 aliases 里 `serial2 = &uart2; serial4 = &uart4; serial5 = &uart5;`——**ttyS 编号 = alias 序号**，不是节点名顺序。

### 3.2 板端 tty 现状【✅实测 — 重要】

```bash
ls -l /dev/ttyS*
# → 只有 /dev/ttyS4 和 /dev/ttyS5（major 4, minor 68/69）
stty -F /dev/ttyS2      # → 失败，设备不存在
```

**【⚠️关键实测】板端没有 `/dev/ttyS2`**——出厂 `rv1126b-alientek.dtsi` 没有启用 uart2（status 默认 disabled），所以 ttyS2 没生成。手册第 6 节"打开 uart2 外设"的添加引用节点步骤**是必须做的**，不是走过场：

```dts
&uart2 {
    status = "okay";
};
```

改完 → `./build.sh kernel` → 烧写 boot.img → 板端才出现 `/dev/ttyS2`。ttyS4/ttyS5 是 RS485 用的串口（与手册说法一致），现在就能测。

---

## 4. 实验操作【原文 + 补充】

### 4.1 查看 tty 节点（TARGET，现在就能做）【✅实测通过】

```bash
# TARGET
ls -l /dev/ttyS*                    # 看有哪些串口（当前只有 ttyS4/ttyS5）
cat /sys/class/tty/ttyS4/dev        # 主次设备号（4:68）
ls -l /sys/class/tty/ttyS4/device/  # 指向具体硬件（of_node → 设备树节点）
```

### 4.2 启用 uart2（HOST，需重编烧写，谨慎）

```bash
# HOST
# ① rv1126b-alientek.dtsi 末尾加：&uart2 { status = "okay"; };
cd ~/atk_dlrv1126b_linux6.1_sdk
./build.sh kernel                    # 重编内核（含 dtb）
# ② 烧写 boot.img（改变设备状态，先备份可用镜像！）
```

### 4.3 回环测试（TARGET，烧写后做）【原文 + 通用做法】

底板 uart2 没接外设，用 **TX 接 RX 短接回环**验证（杜邦线短接 uart2 的 TX/RX 排针）：

```bash
# TARGET（烧写后）
stty -F /dev/ttyS2 115200 cs8 -cstopb -parenb   # 8N1@115200
cat /dev/ttyS2 &                                 # 后台监听接收
echo "hello uart loopback" > /dev/ttyS2          # 发送
# 预期：cat 把发出去的字符原样打印回来（TX→RX 短接）
```

手册原话：tx 和 rx 对接后，发送的字符串被接收，图片中的错误信息可忽略。

---

## 5. 深度解析：tty 命名与回环原理【对齐第 3 章规格】

### 5.1 `ttyS2` 这个名字怎么来的

关键在 `rv1126b.dtsi` 的 aliases：
```dts
aliases { serial2 = &uart2; serial4 = &uart4; serial5 = &uart5; };
```
串口驱动 probe 时按 alias 序号分配 tty 编号——**`serial2 = &uart2` 决定了 uart2 硬件对应 `/dev/ttyS2`**。这也是为什么 ttyS4/ttyS5（RS485）中间没有 ttyS3：alias 里没写 serial3，编号是 alias 决定的、不连续很正常。

> ⚠️ 这就是为什么"改了 dts 但编号对不上"的排查入口永远是：先看 aliases，再看 status。

### 5.2 为什么现在没有 ttyS2：驱动有 ≠ 节点在

内核编译了 dw-apb-uart 驱动（`CONFIG_SERIAL_8250_DW` 一族），但设备树里 `uart2` 的 status 是 disabled → 驱动 probe 不到硬件 → ttyS2 不生成。和第 8 章 spidev"驱动启用但无 /dev/spidev*"完全同一个道理：**驱动具备能力，设备树负责实例化**。加 `status = "okay"` 重编烧写后才会出现。

### 5.3 回环测试为什么能验证收发

串口发送是"字节进 TX 移位寄存器按位串行发出"；接收是"RX 采样恢复字节"。TX 短接 RX 后：`echo` 写入的字节经 UART 硬件完整走一遍"移位→串行线→采样→恢复"，再被 `cat` 读走。**软件上你只用了 /dev/ttyS2 一个节点，但硬件上验证了 TX 通路 + RX 通路 + 波特率匹配**。若波特率两处不一致，回读出来就是乱码——这也是排查串口问题的经典方法。

### 5.4 stty 参数逐个拆

```bash
stty -F /dev/ttyS2 115200 cs8 -cstopb -parenb
```
| 参数 | 含义 |
|---|---|
| `115200` | 波特率 |
| `cs8` | 8 个数据位（character size 8） |
| `-cstopb` | 1 个停止位（cstopb=2 个停止位，加负号取反） |
| `-parenb` | 不启用校验位（parity enable） |
| `-echo`（可加） | 关闭终端回显，避免回环测试时输出重复 |

### 5.5 数据流全景

```
echo "hi" > /dev/ttyS2
  → VFS write() → tty 核心（buffer） → 线路规程 N_TTY
  → UART 驱动（dw-apb-uart）→ 取出字节 → 写硬件 THR（发送保持寄存器）
  → 按波特率移位串行发出 TX → 短接线 → RX
  → 硬件采样恢复字节 → 中断 → 驱动读 RBR → tty 层
  → cat /dev/ttyS2 的 read() 拿到 "hi"
```

### 5.6 心智模型一句话

> UART 子系统 = 设备树（alias 定编号、status 定生死）→ 驱动 → tty 核心 → `/dev/ttySN`；回环测试用最短线路同时验证收发两端。

---

## 6. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| `ls /dev/ttyS*` | ttyS4/ttyS5 存在，无 ttyS2 | ✅ 实测 |
| `stty -F /dev/ttyS2` | 设备不存在（未启用 uart2） | ✅ 实测 |
| dts 加 &uart2 okay → 编译烧写 | 板端出现 /dev/ttyS2 | ⏳ 待烧写 |
| 回环测试 cat&echo | 原样回读 | ⏳ 待烧写+短接 |

## 7. 已知注意点【补充】

- **手册基地址笔误**（0xff0c0000 → 实际 0x21170000）
- **改 dts 要烧写**：烧写改变设备状态，先备份可用镜像
- **tty 编号不连续是正常的**：由 alias 决定
- **回环短接要用杜邦线接对 TX/RX**：接反了只是收不到，不会损坏（UART TTL 电平 3.3V）
- **两个 RS485（ttyS4/ttyS5）**：RS485 是半双工差分总线，不要当普通 TTL 串口直接接 5V 模块

## 8. 待办清单

- [ ] 板端 `ls /dev/ttyS*`、`cat /sys/class/tty/ttyS4/dev`（现在就能做）
- [ ] （需烧写）dts 启用 uart2 → 板端确认 ttyS2 出现
- [ ] （需烧写）TX-RX 短接回环测试，贴输出回填笔记

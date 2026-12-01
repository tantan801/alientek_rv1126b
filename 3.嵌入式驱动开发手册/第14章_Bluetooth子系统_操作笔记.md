# ATK-DLRV1126B 嵌入式驱动开发手册 第14章 — Bluetooth子系统 操作笔记

> **来源**（正点原子语雀）：[第十四章 Bluetooth子系统](https://alientek.yuque.com/nfzuim/tsl6qb/zlxpzd7g2x1aab8x)
> **整理日期**：2026-11-27　**标注**：【原文】=手册抓到的部分；【✅实测】=2026-11-27 板端/内核核对；【补充】=我的整理
> **⚠️ 内容完整性说明**：手册正文抓取只到"开发板Bluetooth说明"标题处，**芯片说明/测试方法全部未抓到**。实操与解析按本机板端实测 + BlueZ 标准流程补充并明确标注。
> **本章性质**：✅ 纯板端操作（hci0 已 UP），不写驱动、不编译。蓝牙和第 13 章的 WiFi 是**同一颗 combo 芯片**的两半

---

## 0. 一句话看懂

第 13 章那颗 **RTL8733BU** 的另一半就是蓝牙：驱动 `rtk_btusb`（内核侧）+ **BlueZ 协议栈**（用户态）。实测 `hci0` 已经 UP RUNNING。本章用 `bluetoothctl` 扫描/配对/连接蓝牙设备。

---

## 1. Bluetooth 子系统组成【原文速记】

| 层 | 组件 | 作用 |
|---|---|---|
| 内核协议栈 | HCI / L2CAP / RFCOMM / SCO / GATT(BLE) | HCI=主机↔控制器接口；L2CAP=逻辑链路；RFCOMM=串口仿真；SCO=同步语音；GATT=BLE 属性协议 |
| HCI 驱动 | btusb 等 | 与蓝牙硬件（USB/UART/SPI 接口）通信 |
| 用户态 | BlueZ（bluetoothd + bluetoothctl + hcitool/hciconfig） | 设备管理、发现、配对、连接 |
| 应用 | A2DP 音频 / RFCOMM 串口 / BLE 传感器 | 典型用例 |

---

## 2. 开发板蓝牙现状【✅实测 — 本章核心数据】

```bash
lsmod | grep bt
# → rtk_btusb  73728  0              （Realtek USB BT 驱动，已加载）
ls /sys/class/bluetooth/
# → hci0                          （HCI 控制器已注册）
hciconfig -a
# → hci0: Type: Primary  Bus: USB
#   BD Address: 4C:A3:8F:7E:E7:0A   ← 本机蓝牙地址
#   UP RUNNING                      ← 已启用且在运行
#   ACL MTU: 1021:6  SCO MTU: 255:12
which bluetoothctl hcitool
# → /usr/bin/bluetoothctl  /usr/bin/hcitool     都在
```

【✅实测】`rtk_btusb` + `hci0`（USB 总线）+ BlueZ 工具全就绪。内核 `CONFIG_BT=y`（BREDR/RFCOMM/HIDP/LE 全开，源码核对）。

**和 WiFi 的硬件关系**：同一颗 RTL8733BU——WiFi 部分挂 USB HUB 数据口，蓝牙部分也是 USB 接口（`rtk_btusb` 驱动），只是天线分开（BT_RF 独立天线，原理图原文）。

---

## 3. 实验操作（TARGET，板端）【补充 — BlueZ 标准流程，手册原文此段未抓到】

### 3.1 状态确认

```bash
# TARGET
hciconfig -a                    # hci0 UP RUNNING？地址有了？
rfkill list                     # 蓝牙有没有被射频开关软关（Soft blocked: yes 要先解）
```

若被 rfkill 软关：`rfkill unblock bluetooth`。

### 3.2 bluetoothctl 扫描/配对/连接

```bash
# TARGET
bluetoothctl                    # 进入交互终端
[bluetooth]# power on           # 上电
[bluetooth]# scan on            # 开始扫描
# → 等几十秒，周围 BLE/经典设备陆续出现（带 MAC 和名字）
[bluetooth]# devices            # 列出发现设备
[bluetooth]# pair <MAC>         # 配对（设备端需确认/PIN）
[bluetooth]# connect <MAC>      # 连接
[bluetooth]# info <MAC>         # 查看连接状态与服务
[bluetooth]# scan off
[bluetooth]# exit
```

### 3.3 命令行快速验证（不开交互）

```bash
# TARGET
hcitool scan                    # 经典蓝牙设备发现
hcitool lescan                  # BLE 设备发现（Ctrl+C 停）
```

**测试对象建议**：手机蓝牙可发现模式、蓝牙音箱、BLE 手环——任选其一走完 pair→connect。

---

## 4. 深度解析：从 bluetoothctl 到射频的链路【对齐第 3 章规格】

### 4.1 `hci0` 这个名字与 USB 总线的关系

`hci0` = 第 0 个 **HCI 主机接口**。RTL8733BU 的蓝牙部分在芯片内部就是一个 USB 设备，`rtk_btusb` 驱动 probe 后向 BlueZ 注册成 hci0——所以 `hciconfig` 显示 `Bus: USB`。对照第 13 章：**同一颗芯片，两个 USB 接口功能、两个驱动（8733bu/rtk_btusb）、两套用户栈（ConnMan/BlueZ）**，combo 芯片在系统里就是"两张设备卡"。

### 4.2 BlueZ 分层：内核栈 + 用户态栈

```
bluetoothctl（用户命令）
  → D-Bus → bluetoothd（BlueZ 守护进程）
  → 内核 socket（AF_BLUETOOTH）→ L2CAP/RFCOMM/HCI 协议层（CONFIG_BT=y）
  → rtk_btusb 驱动 → USB 总线 → 芯片固件 → 2.4GHz 射频
```

关键点：**蓝牙协议栈一半在内核（HCI 及以下）、一半在用户态（bluetoothd 管状态机/配对逻辑）**。这和 WiFi"内核驱动+用户态 wpa_supplicant"是同构设计——重逻辑放用户态便于演进，硬实时收发放内核。

### 4.3 经典蓝牙 vs BLE 的两套扫描命令

| | 经典蓝牙（BR/EDR） | BLE（低功耗） |
|---|---|---|
| 扫描 | `hcitool scan` / `scan on` | `hcitool lescan` / bluetoothctl 统一扫 |
| 连接 | ACL 链路 → RFCOMM/A2DP | LE 链路 → GATT 服务 |
| 典型设备 | 音箱、手机 | 手环、传感器 |

bluetoothctl 的 `scan on` 会同时扫两类；`hcitool` 分开扫。**排障时先确定目标设备是哪一类**，再用对应命令——用 lescan 找不到经典设备是正常现象。

### 4.4 `hciconfig -a` 输出逐字段拆

| 字段 | 含义 |
|---|---|
| `BD Address` | 本机蓝牙地址（48bit，类似以太网 MAC） |
| `UP RUNNING` | UP=接口启用；RUNNING=扫描可进行。若显示 DOWN 先 `hciconfig hci0 up` |
| `ACL MTU 1021:6` | 异步数据包上限 1021 字节、6 包缓冲（数据通道） |
| `SCO MTU 255:12` | 同步语音包上限 255 字节（音频通道） |
| `Features` | 控制器能力位图（支持哪些协议特性） |

### 4.5 心智模型一句话

> 蓝牙 = 芯片固件（射频/MAC）→ rtk_btusb（USB HCI 驱动）→ 内核协议栈 → bluetoothd/bluetoothctl；蓝牙与 WiFi 同芯不同栈，各配各的工具链。

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| rtk_btusb 已加载、hci0 UP RUNNING | ✅ | ✅ 实测 |
| bluetoothctl/hcitool 可用 | ✅ | ✅ 实测 |
| rfkill 无软关 | Soft blocked: no | ⏳ 待板测 |
| scan on 能发现周围设备 | 设备列表滚动 | ⏳ 待板测 |
| pair + connect 一个设备 | 配对成功 | ⏳ 待板测 |

## 6. 已知注意点【补充】

- **手册芯片说明/测试段未抓到**：第 3 节是 BlueZ 标准流程，拿到原文后回填核对
- **蓝牙天线（BT_RF）要接**：和 WiFi 天线分开
- **扫描大量输出属正常**：`scan off` 停止；交互终端内才用 `devices` 收敛
- **配对要设备端配合**（手机弹确认框、音箱进配对模式）
- **出厂系统 bluetoothd 是否自启**：若 `bluetoothctl` 报"没有默认控制器/daemon 未运行"，先 `bluetoothd &` 或查 `/etc/init.d/`（板测时确认）

## 7. 待办清单

- [ ] `rfkill list` + `hciconfig -a` 确认基线（现在就能做）
- [ ] bluetoothctl 扫描并配对一个设备，贴输出回填
- [ ] （可选）拿到手册原文回填芯片说明/测试段

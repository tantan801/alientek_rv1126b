# ATK-DLRV1126B 嵌入式驱动开发手册 第13章 — WiFi子系统 操作笔记

> **来源**（正点原子语雀）：[第十三章 WiFi子系统](https://alientek.yuque.com/nfzuim/tsl6qb/ul7cqpwbgl7lzfql)
> **整理日期**：2026-11-27　**标注**：【原文】=手册；【✅实测】=2026-11-27 板端/内核核对；【补充】=我的整理
> **⚠️ 内容完整性说明**：手册正文抓取到 connmanctl 的 state/technologies/enable/disable；**扫描/连接 WiFi 的具体步骤未抓到**，用 connmanctl 标准流程补充并标注。
> **本章性质**：✅ 纯板端操作（模块已加载、wlan0 已就绪），不写驱动、不编译

---

## 0. 一句话看懂

板载 **RTL8733BU**（USB 接口的 WiFi+蓝牙二合一模块，挂在 USB HUB 上）。驱动 `8733bu.ko` 已加载，`wlan0/wlan1` 已就绪。本章用 **connmanctl**（ConnMan 网络管理器的命令行）连 WiFi：启用 → 扫描 → 连接 → ping 验证。

---

## 1. WiFi 子系统组成【原文速记】

| 组件 | 作用 |
|---|---|
| mac80211 / cfg80211 | 内核无线协议栈与配置 API 层 |
| 硬件驱动 | 芯片厂商提供（本板 = Realtek 8733bu，**私有驱动，不走 mac80211**，见解析 4.2） |
| nl80211 | 用户态↔内核的 netlink 通道 |
| wpa_supplicant | WPA/WPA2 认证加密守护进程 |
| connmanctl / iw | 网络管理命令行工具 |
| rfkill | 射频开关（省电/禁用） |
| 固件 Firmware | 芯片要加载的固件文件（/lib/firmware） |

---

## 2. 开发板 WiFi 硬件【原文 + ✅实测】

### 2.1 硬件【原文】

- 模块：**Realtek RTL8733BUUA**（WiFi+BT combo）
- 接口：**USB**——`USB_DM/DP` 来自 `USB20_HOST_D_P/N` 经 **CH334R** HUB 扩展出的 HUB_D1 口
- `CHIP_EN` 使能脚；`WL_RF`/`BT_RF` 两根独立天线

### 2.2 板端现状【✅实测】

```bash
lsmod | grep 8733
# → 8733bu  1855488  0        （1.85MB 大模块，已加载）
ip link | grep wlan
# → wlan0: NO-CARRIER ... DORMANT（未连接）
# → wlan1: BROADCAST,MULTICAST（P2P 虚拟口，见解析 4.3）
ls /lib/modules/6.1.141/kernel/drivers/net/wireless/realtek/rtl8733bu/
# →（模块安装在该目录，buildroot 根文件系统）
which connmanctl wpa_supplicant
# → /usr/bin/connmanctl  /usr/sbin/wpa_supplicant   都在
```

【✅实测】驱动模块 + 固件 + 管理工具 + wlan 接口全部就绪，只差连接。

---

## 3. 实验操作（TARGET，板端）

### 3.1 connmanctl 基础【原文】

```bash
# TARGET
connmanctl                  # 进入交互终端
connmanctl> help            # 查看支持的命令
connmanctl> state           # 联网状态（online/offline）
connmanctl> technologies    # 可用网络技术（wifi / ethernet）
connmanctl> enable wifi     # 启用 WiFi
connmanctl> disable wifi    # 禁用 WiFi
```

### 3.2 扫描与连接【补充 — connmanctl 标准流程，手册原文此段未抓到】

```bash
# TARGET，connmanctl 交互终端内：
connmanctl> enable wifi
connmanctl> scan wifi                    # 扫描
connmanctl> services                     # 列出扫描到的 AP（如 wifi_xxxx_managed_psk）
connmanctl> agent on                     # 开启代理（用于输密码）
connmanctl> connect wifi_xxx_managed_psk # 换成你的 AP 条目
# → 输入密码 → Connected
connmanctl> exit

# 验证
ip addr show wlan0                       # 拿到 DHCP 分配的 IP
ping -c 4 223.5.5.5                      # 外网连通
```

> 未连接状态 `wlan0` 显示 `NO-CARRIER/DORMANT` 是正常的（对照第 11 章 eth0 的 LOWER_UP），连上后状态会变 UP。

---

## 4. 深度解析：驱动、双接口与连接流程【对齐第 3 章规格】

### 4.1 为什么 8733bu 是模块（.ko）而不是编进内核

实测 8733bu.ko 有 1.85MB。USB WiFi 私有驱动（Realtek/MTK 系）普遍代码量大、包含厂商固件下载逻辑，且不是内核主线质量，**做成模块**有三个好处：不占内核常驻内存、崩溃可单独 rmmod/reload、buildroot 按需打包。板端它装在 `/usr/lib/modules/6.1.141/.../rtl8733bu/`（根文件系统侧），开机由模块加载机制自动 insmod（对照第 3 章你手动 insmod chrdevbase——出厂系统只是把它做成了自动加载）。

### 4.2 8733bu 不走 mac80211——vendor 驱动的特殊性

手册理论部分说"硬件驱动用 mac80211/cfg80211 框架"，但 **Realtek 8733bu 是私有驱动：直接实现 cfg80211 ops，绕过 mac80211**（mac80211 是给"软 MAC"芯片用的通用协议栈；Realtek 芯片自己做 MAC 层协议，固件承担大部分功能）。识别方法：`modinfo 8733bu` 的依赖里没有 mac80211。**遇到 vendor WiFi 驱动，很多 mac80211 生态的调试方法（iw 的部分功能）不适用**，这是嵌入式 WiFi 排障的高频坑。

### 4.3 wlan0 / wlan1 为什么有两个接口

RTL8733BU 是 WiFi+BT combo 芯片，一次注册两个 netdev：
- `wlan0`：STA（连接 AP）主接口
- `wlan1`：P2P（Wi-Fi Direct）虚拟接口——同一射频的分身，不是两张卡

看 `ip link`：wlan1 没有carrier、qdisc noop（队列未启用），说明它闲置——**正常现象，别当故障**。

### 4.4 USB 链路：从芯片到 HUB

原理图要点：8733BU 挂在 **CH334R USB HUB 的 D1 口**下。所以内核视角是 `USB 设备树`：host controller → hub(CH334R) → 8733bu。排查思路也沿这条链：`lsusb` 应同时看到 HUB 和 8733；`CHIP_EN` 没拉高则 `lsusb` 里根本没有这个设备（硬件层问题）；设备在但 wlan 不出 = 驱动/固件问题（软件层）。**lsusb 是区分软硬件层的第一道分水岭**。

### 4.5 connmanctl 连接一个 AP 的完整时序

```
enable wifi          → netdev 状态 UP，驱动开始工作
scan wifi            → 经 nl80211/cfg80211 下发扫描命令，固件扫信道
services             → ConnMan 列出扫描结果（wifi_<mac>_<managed|managed_psk>）
agent on             → 注册密码输入代理（不先开 agent，连加密 AP 会直接失败）
connect <service>    → ConnMan 调 wpa_supplicant 完成 WPA2 握手 → DHCP 拿 IP
```

`managed_psk` 后缀 = 加密 AP（要密码）；`managed` = 开放 AP。**忘开 agent 是 connmanctl 连接失败的头号原因**。

### 4.6 心智模型一句话

> WiFi 栈 = 固件（芯片内）→ vendor 驱动（8733bu.ko，私有）→ cfg80211 → ConnMan/wpa_supplicant（用户态）→ wlan0；连接流程 enable→scan→agent on→connect，逐层验证别跳步。

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| 8733bu 模块已加载、wlan0/wlan1 存在 | ✅ | ✅ 实测 |
| connmanctl/wpa_supplicant 可用 | ✅ | ✅ 实测 |
| connmanctl enable/scan/services | 能列出周围 AP | ⏳ 待板测 |
| connect + 输密码 | wlan0 拿到 IP | ⏳ 待板测 |
| ping 外网 | 通 | ⏳ 待板测 |

## 6. 已知注意点【补充】

- **手册连接步骤段未抓到**：3.2 是 connmanctl 标准流程，拿到原文后回填核对
- **agent on 必须在 connect 之前**
- **天线**：WL_RF/BT_RF 是两根独立天线，WiFi 测试前确认 WiFi 天线已接
- **wlan1 闲置是正常的**（P2P 口）
- **板块与第 14 章强关联**：BT 走同一个 USB HUB，lsusb 排查思路共用

## 7. 待办清单

- [ ] connmanctl 扫描、连接、ping 三步走通，贴输出回填
- [ ] （可选）`lsusb` 记录 HUB 和 8733 设备 ID
- [ ] （可选）拿到手册原文回填连接步骤段

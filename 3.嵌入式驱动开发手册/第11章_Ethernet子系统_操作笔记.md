# ATK-DLRV1126B 嵌入式驱动开发手册 第11章 — Ethernet子系统 操作笔记

> **来源**（正点原子语雀）：[第十一章 Ethernet子系统](https://alientek.yuque.com/nfzuim/tsl6qb/ht92o02s2ysrogd5)
> **整理日期**：2026-11-27　**标注**：【原文】=手册抓到的部分；【✅实测】=2026-11-27 板端/内核核对；【补充】=我的整理
> **⚠️ 内容完整性说明**：手册正文抓取只拿到第 1~2 节理论（简介+组成部分+主要功能），**开发板以太网硬件/设备树/测试部分未抓到**。本笔记的开发板部分全部来自本机内核源码 + 板端实测核对，来源明确标注。
> **本章性质**：✅ 纯板端查看/测试（eth0 已在工作——你现在 SSH 连板子走的就是它），无需编译

---

## 0. 一句话看懂

以太网 = MAC（内核里的 stmmac 驱动）+ PHY（RTL8211F 芯片，RGMII 接口）+ RJ45。你的板子 eth0 一直 UP——**我们前几章 SSH/scp 连板子用的 172.18.152.155 就是它**。本章认识 eth0 背后的软硬链路，并用 ethtool/ping 做基础验证。

---

## 1. Ethernet 子系统组成【原文速记】

| 组件 | 说明 |
|---|---|
| 网络接口 | eth0/wlan0 等物理与虚拟接口，各有驱动 |
| 协议栈 | 内核 TCP/IP（ARP/ICMP/UDP/TCP），封包/解包 |
| 配置工具 | ifconfig / ip / ethtool（用户态命令） |
| 网络服务 | DHCP/DNS/NTP；iptables/NAT/VLAN 等高级功能 |

主要功能：接口管理、数据包收发、协议支持、安全、QoS。

---

## 2. 开发板以太网硬件与驱动【✅实测 — 本章最有价值部分】

### 2.1 板端现状【✅实测】

```bash
ip link show
# → lo / can0 / can1 / eth0 / wlan0 / wlan1
ip addr show eth0
# → eth0 state UP，MAC 72:9e:e1:4a:2b:b0，IP 172.18.152.155/16
ethtool eth0
# → Supported link modes: 10/100/1000baseT 全支持（千兆）
```

**eth0 = 我们一直 SSH 的板子 IP**，链路正常（LOWER_UP）。

### 2.2 MAC 与 PHY（内核源码核对）【✅实测】

| 项 | 结果 |
|---|---|
| MAC 控制器 | `gmac`（aliases 里 `ethernet0 = &gmac`），驱动 = **stmmac**（Synopsys DesignWare，`CONFIG_STMMAC_ETH=y`） |
| PHY 芯片 | **RTL8211F**（Realtek 千兆 PHY）：dts 里注释 "Reset time is 20ms, 100ms for rtl8211f"，`CONFIG_REALTEK_PHY=y` |
| 接口模式 | `phy-mode = "rgmii"`，`clock_in_out = "output"`（MAC 输出时钟） |
| PHY 复位脚 | `snps,reset-gpio = <&gpio5 RK_PB4 GPIO_ACTIVE_LOW>`，复位时序 0→20ms→100ms |
| pinctrl | `ethm1_miim_pins` + tx/rx bus + rgmii clk/bus 五组引脚复用 |

dtsi 里还有一段**被注释的 RMII 配置**（`ethernet-phy-id0680.8101`，`phy-is-integrated`）——是另一种接法的备选（RMII 内部 PHY），当前板子用的是 RGMII 外挂 RTL8211F 这套，别改。

### 2.3 内核网络相关配置【✅实测】

```
CONFIG_ETHERNET=y
CONFIG_STMMAC_ETH=y / STMMAC_ETHTOOL=y / STMMAC_FULL=y
CONFIG_REALTEK_PHY=y / CONFIG_ROCKCHIP_PHY=y / CONFIG_MOTORCOMM_PHY=y
```

---

## 3. 实验操作（TARGET，板端）【补充 — 手册测试段未抓到】

```bash
# TARGET
# ① 接口状态与地址
ip addr show eth0
ifconfig eth0                 # 若有 ifconfig

# ② 链路与 PHY 信息
ethtool eth0                  # 速率/双工/链路模式
ethtool -i eth0               # 驱动信息（driver: stmmac）

# ③ 通路测试
ip route                      # 看默认网关
ping -c 4 172.18.30.212       # ping 你的 Ubuntu（或同网段任意主机）
ping -c 4 223.5.5.5           # ping 外网（需联网）

# ④ 收发包计数（看 RX/TX 有没有增长、有无 errors）
ip -s link show eth0
```

**预期**：eth0 UP/LOWER_UP、ethtool 显示当前协商速率（千兆线接千兆口=1000Mb/s）、ping 通、收发计数增长且 errors/dropped 不涨。

---

## 4. 深度解析：从 ping 到网线的完整链路【对齐第 3 章规格】

### 4.1 `ping` 一个包的软硬件全链路

```
ping 172.18.30.212
  → 内核协议栈：构造 ICMP echo，查路由 → 交给 eth0
  → 网络设备层：dev_queue_xmit() → stmmac 驱动
  → stmmac（MAC）：组帧、CRC、DMA 从内存搬到 MAC FIFO
  → RGMII 接口：数据+时钟并行送给 PHY
  → RTL8211F（PHY）：并串转换、编码 → 差分对 → RJ45 网线
  → 对端……回包逆向走一遍 → ping 收到 reply
```

MAC 和 PHY 分工：**MAC 管"以太网帧协议层"（帧格式/地址/校验），PHY 管"物理层"（电信号编码/速率协商）**——中间的 RGMII 就是它们的标准接口。

### 4.2 `phy-mode = "rgmii"` 与 `clock_in_out = "output"`

| 属性 | 含义 |
|---|---|
| `rgmii` | Reduced Gigabit MII：千兆速率下引脚最少的并行接口（12 根数据线+时钟） |
| `clock_in_out = "output"` | 参考时钟由 MAC 侧输出给 PHY（有的板是 input，接错就全挂） |
| dts 注释 RMII 段 | 备选接法：RMII 只有 2 位数据线，最高 100M，用内部 PHY——本板不用 |

⚠️ RGMII 还有时序变体（rgmii-id/txid/rxid，PCB 走线延迟补偿）。本板写的是纯 `rgmii`，说明延迟补偿由 PHY 硬件处理——改板移植时这个字段照抄别的板会踩坑。

### 4.3 `ip link` 输出逐字段拆

```
4: eth0: <BROADCAST,MULTICAST,DYNAMIC,UP,LOWER_UP> mtu 1500 qdisc mq ...
```
| 字段 | 含义 |
|---|---|
| `UP` | 接口被 ifconfig up（管理状态开） |
| `LOWER_UP` | 物理链路通（网线插好+PHY 协商完成）——**排查网线/PHY 问题看它** |
| `BROADCAST/MULTICAST` | 支持广播/组播帧 |
| `mtu 1500` | 最大传输单元（标准以太网帧载荷） |
| `qdisc mq` | 多队列排队规则（stmmac 支持多队列收发） |

对比 `wlan0` 的 `NO-CARRIER ... DORMANT`：管理状态 UP 但物理层没载波（WiFi 没连接）——和 eth0 的 `LOWER_UP` 正好相反，这就是"配置好了"与"链路通了"的区别。

### 4.4 stmmac 驱动的位置

stmmac 是 **Synopsys IP 的通用 MAC 驱动**（`drivers/net/ethernet/stmicro/stmmac/`），RK 全系、STM32MP1、各类 SoC 的以太网控制器都是这颗 IP——**学会 stmmac 的 dts 写法，换平台也是同一套**。它通过 DMA 描述符环收发（零拷贝到内核 skb），这就是 `qdisc mq` 多队列的硬件基础。

### 4.5 心智模型一句话

> 以太网链路 = 应用 → TCP/IP 协议栈 → stmmac MAC → RGMII → RTL8211F PHY → 网线；dts 管"MAC 怎么接 PHY（模式/时钟/复位脚）"，ethtool/ping 管"验证链路每一层活着"。

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| eth0 存在且 UP/LOWER_UP | ✅（SSH 正在用） | ✅ 实测 |
| ethtool 支持 10/100/1000 | 千兆 PHY | ✅ 实测 |
| MAC=stmmac、PHY=RTL8211F（源码） | 一致 | ✅ 实测 |
| ping Ubuntu/外网 | 通 | ⏳ 待板测 |
| `ip -s link` errors 不涨 | 链路干净 | ⏳ 待板测 |

## 6. 已知注意点【补充】

- **本章手册原文只有理论**：开发板硬件/设备树/测试段未抓到，以上硬件信息全部来自本机内核源码核对，拿到原文后回填核对
- **别改 gmac 的 phy-mode/clock_in_out**：这套参数和 RTL8211F 是配套的
- **dts 里 RMII 段是注释的备选**，不是 bug
- **eth0 别 down**：SSH 就走它，`ip link set eth0 down` 会把自己踢下线

## 7. 待办清单

- [ ] 板端跑第 3 节四组命令，贴输出回填实测
- [ ] （可选）拿到手册原文回填开发板硬件部分
- [ ] （可选）`ethtool -i eth0` 记录 stmmac 版本信息

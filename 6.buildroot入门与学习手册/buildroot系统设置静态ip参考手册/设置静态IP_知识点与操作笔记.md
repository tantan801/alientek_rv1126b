# 设置静态 IP —— 知识点与操作笔记

> 文档来源：【正点原子】基于 Buildroot 系统设置静态 IP 参考手册 V1.4
> 链接：https://alientek.yuque.com/nfzuim/tsl6qb/htf3in92dtkmask2
> 版本/适配：V1.4（2025.12.09），适配 ATK-DLRK3568/RK3506 等正点原子 Buildroot 系统；本笔记按 **ATK-DLRV1126B**（Buildroot 出厂系统，sysvinit，网络由 connman 托管，板 IP 192.168.1.104，仅 eth0 网口）整理。

## 一、核心结论

1. 正点原子 Buildroot 系统的网络由 **connmand** 守护进程托管，插上网线即自动 DHCP 获取 IP（前提是连接路由器；直连电脑分不到 IP，因为电脑不具备 DHCP 分配能力）。
2. 直接改 `/etc/network/interfaces` 设置静态 IP 会被 connmand 重新抢回 IP，**必须先把网卡加入 connman 黑名单**（`/etc/connman/main.conf`），让 connmand 不再托管该网卡。
3. 设置静态 IP 需要两步：① 配置 connman 黑名单并重启；② 编辑 `/etc/network/interfaces` 追加静态 IP 配置并重启。
4. `/etc/resolv.conf` 开机时会被重写（由 connman/dhcpcd 等管理），DNS 建议放到**开机自启动脚本**里设置一次，且自启动顺序要放最后（参考《创建自启动程序参考手册》）。
5. RV1126B 只有 eth0 网口，黑名单写 `eth0`，静态 IP 也配置在 eth0 上。

## 二、知识点解析

### 1. connman 是什么
connman（Connection Manager）是一个轻量级网络管理守护进程，作用与桌面 Linux 上的 NetworkManager 同类：自动管理网卡、执行 DHCP 获取 IP、管理 DNS 写入 `/etc/resolv.conf`。嵌入式 Buildroot 系统选它是因为体积小、适合资源受限设备。代价是：它会"接管"所有网卡，绕过它手动配置的网络设置会被覆盖——这就是静态 IP 设置失败的根源。

### 2. 黑名单机制的原理
connman 启动时读取 `/etc/connman/main.conf`（默认不存在，需手动创建），其中 `[General]` 段的 `NetworkInterfaceBlacklist` 列出**不想被托管**的网卡名。被列入黑名单的网卡 connmand 完全不碰：不启动它、不跑 DHCP、不写 DNS。此后该网卡的控制权交还给传统的 ifupdown（即 `/etc/network/interfaces`）机制。多块网卡用逗号隔开，如 `eth1,eth0`。

### 3. DHCP vs 静态 IP
- DHCP：网卡接入网络后向路由器的 DHCP 服务请求 IP，优点是零配置，缺点是 IP 会变，且必须有 DHCP 服务器（路由器）。
- 静态 IP：手工固定地址/掩码/网关，适合没有路由器、或需要固定 IP 便于 ssh/nfs/samba 访问的场景。设置静态 IP 时注意与自己路由器网段一致，否则会失去局域网连通性。

### 4. /etc/resolv.conf 为什么会被重写
`/etc/resolv.conf` 是 DNS 解析配置文件。在 connman/dhcpcd 托管的系统里，它是**被守护进程生成的运行时文件**：每次开机或网络事件发生时，由托管进程按当前网络状态重写。手工编辑的 DNS 条目会在重启后丢失。因此 DNS 要么由 connman 自动下发（DHCP 场景），要么在开机自启动脚本里"最后一棒"再写一次。

## 三、操作步骤

以下命令均在开发板串口/ssh 终端执行（板 IP 192.168.1.104，root/root）。

### 第 1 步：把 eth0 加入 connman 黑名单

目的：让 connmand 不再托管 eth0，交还控制权给 ifupdown。

```bash
mkdir -p /etc/connman
vi /etc/connman/main.conf
```

在 `main.conf` 中写入（RV1126B 只有 eth0）：

```
[General]
NetworkInterfaceBlacklist=eth0
```

【补充：手册原文为截图，此处为标准写法】若有多块网卡，逗号隔开：`NetworkInterfaceBlacklist=eth1,eth0`。

预期结果：保存后重启开发板，`ip addr` 查看 eth0 不再被自动分配 IP（网卡未被托管）。

```bash
reboot
# 重启后
ip addr
```

### 第 2 步：编辑 /etc/network/interfaces 设置静态 IP

目的：用传统 ifupdown 机制为 eth0 固定 IP。

```bash
vi /etc/network/interfaces
```

追加以下内容（示例按用户 192.168.1.x 网段，请按实际网段修改）：

```
auto eth0
iface eth0 inet static
    address 192.168.1.104
    netmask 255.255.255.0
    gateway 192.168.1.1
```

【补充：手册原文为截图，此处为标准写法。手册示例为 192.168.9.11/255.255.255.0/192.168.9.1】

注意 `auto eth0` 不能漏，它指定开机自动激活该接口。

预期结果：重启后 eth0 以静态 IP 启动：

```bash
reboot
# 重启后验证
ip addr show eth0        # 应看到 192.168.1.104
ping -c 3 192.168.1.1    # 网关连通
```

### 第 3 步：设置 DNS（自启动脚本方式）

目的：解决 `/etc/resolv.conf` 开机被重写的问题。

```bash
# 临时验证 DNS 可用
echo "nameserver 114.114.114.114" > /etc/resolv.conf
ping -c 3 www.baidu.com
```

持久化做法：新建一个序号靠后的自启动脚本（参考《创建自启动程序》笔记）：

```bash
vi /etc/init.d/S99dns
```

内容：

```sh
#!/bin/sh
case "$1" in
    start)
        echo "nameserver 114.114.114.114" > /etc/resolv.conf
        ;;
    stop)
        ;;
    *)
        echo "Usage: $0 start|stop"
        ;;
esac
```

【补充：手册原文为截图，此处为标准写法；手册说明 resolv.conf 开机被重写，建议在开机自启动时设置一次，顺序放最后】

```bash
chmod +x /etc/init.d/S99dns
reboot
# 重启后验证
cat /etc/resolv.conf
ping -c 3 www.baidu.com
```

预期结果：重启后 `/etc/resolv.conf` 仍保留 nameserver 条目，域名解析正常。

## 四、坑点与注意事项

1. **直连电脑分不到 IP**：自动 DHCP 只在连接路由器时有效；无路由器场景必须用静态 IP。
2. **只改 interfaces 不加黑名单 = 无效**：connmand 会重新抢回 IP，两步缺一不可。
3. **从 PDF 复制配置内容可能带入特殊字符**：不同 PDF 阅读器复制的文本可能包含不可见特殊字符导致设置失败。失败时重点检查 `/etc/connman/main.conf` 与 `/etc/network/interfaces` 两个文件（可 `cat -A` 查看隐藏字符）。
4. **`auto eth0` 不能漏**：缺少 auto 会导致开机不自动激活接口。
5. **网段要匹配**：静态 IP/网关必须与实际路由器网段一致，否则 ping 不通网关。
6. **只读文件系统**：RK3506 NAND 出厂系统为只读，写不进配置；RV1126B 出厂系统一般可写，若遇只读需烧写可读写固件。
7. **resolv.conf 是运行时文件**：直接改会在重启后丢失，务必走自启动脚本，且序号放在最后（网络起来之后再写）。

## 五、与 RV1126B 实战关联

- ATK-DLRV1126B 只有一个 eth0：黑名单写 `NetworkInterfaceBlacklist=eth0`，静态 IP 配置也全部针对 eth0。
- 板子常用 IP 为 192.168.1.104（root/root），固定静态 IP 后 ssh/samba/scp 调试地址不再漂移，是后续《搭建 Samba 服务器》《创建自启动程序》等实验的网络基础。
- DNS 的持久化依赖《创建自启动程序》的 S99xxx 机制——静态 IP 笔记与自启动笔记是配套使用的：自启动序号要排在网络服务（S40network）之后、取 99 保证"最后一棒"。
- 若板子仍由 connman 托管 DHCP（不做静态 IP），则 DNS 由 connman 自动下发，无需手动配置；此套流程只在需要固定 IP 时启用。

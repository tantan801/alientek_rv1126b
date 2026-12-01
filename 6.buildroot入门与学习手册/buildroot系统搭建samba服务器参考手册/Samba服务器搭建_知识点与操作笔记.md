# Samba 服务器搭建 —— 知识点与操作笔记

> 文档来源：【正点原子】基于 Buildroot 系统搭建 Samba 服务器参考手册 V1.0
> 链接：https://alientek.yuque.com/nfzuim/tsl6qb/sgauzpkcm6e2315s
> 版本/适配：V1.0（2024.04.23），正点原子 Buildroot 系统通用；本笔记按 **ATK-DLRV1126B**（Buildroot 出厂系统，sysvinit，板 IP 192.168.1.104 root/root，仅 eth0）整理，共享目录使用 `/userdata` 分区。

## 一、核心结论

1. Samba 是在 Linux/UNIX 上实现 **SMB 协议**的免费软件，SMB 正是 Windows"网上邻居"使用的同款协议，因此是开发板与 **Windows PC 之间文件传输最顺滑**的方案。
2. 正点原子 Buildroot 出厂系统已内置 Samba 服务：`/etc/init.d/S91smb` 存在即说明服务已就绪，只缺配置文件 `/etc/samba/smb.conf`（默认没有，需手动创建）。
3. 两种访问模式：**匿名（不安全）访问**适合开发调试快速访问；**安全（用户）访问**需 `smbpasswd` 添加 Samba 用户，适合多人局域网环境。
4. 修改 `smb.conf` 后执行 `/etc/init.d/S91smb restart` 重启服务生效（更稳妥是直接重启开发板）。
5. Windows 端在资源管理器地址栏输入 `\\192.168.1.104\share` 即可访问，安全模式下可"映射网络驱动器"长期挂载。

## 二、知识点解析

### 1. SMB 协议与 Windows 的天然集成
SMB（Server Messages Block）是局域网内共享文件和打印机的通信协议，Windows 原生支持——文件管理器输入 `\\IP\共享名` 就能访问，无需装任何客户端。相比之下 FTP 需要装客户端（FileZilla 等）、scp 需要装 WinSCP、adb push/pull 一次只能传单方向且要走 USB 线。Samba 共享挂上后就像本地磁盘一样可以随意复制粘贴、双击编辑，对 Windows 用户几乎是零学习成本，这是它比 ftp/scp/adb 更适合日常调试的原因。

Samba 主要功能（本手册只讲文件共享）：
- 文件共享：跨 Linux/Windows/macOS 访问目录；
- 打印机共享：多机共用网络打印设备；
- 身份验证与授权：基于用户/域/Kerberos；
- 集成 Windows 域控制器：可替代 Windows 域控；
- 数据备份：作为中央存储汇聚各机文件。

### 2. 匿名模式 vs 用户模式（security 配置）
- **匿名模式**：`map to guest = Bad User` 把未知用户映射为 guest，配合 `guest ok = yes` + `force user = root`，任何人无需密码即可读写。开发调试阶段最快，但局域网内人人可访问，不安全。
- **用户模式**：`security = user`，必须先用 `smbpasswd -a <用户>` 在 Samba 自己的密码库中添加账号（与 Linux 系统密码相互独立），再通过 `valid users` 限制可访问用户。认证通过后才放行。

### 3. S91smb 的 sysvinit 启动序号
Buildroot 用 sysvinit，开机时 `/etc/init.d/` 下 `Sxx名称` 脚本按 xx 从小到大串行执行。S91 表示 samba 在大多数服务（如 S40network）之后启动，序号 91 已靠后，保证网络就绪后才拉起共享服务。存在 S91smb 即代表服务已随固件编译进去，无需另行安装。

### 4. 与 scp/adb 传文件的对比
- scp：需要 PC 端 WinSCP/命令行，每次都要输密码，适合脚本化单次传输；
- adb push/pull：依赖 USB 连接，大目录传输较慢；
- Samba：一次配置，之后资源管理器拖拽即可，双向、目录级、可当网盘用（配合 SATA 硬盘甚至可做局域网 NAS）。

### 5. 为什么共享 /userdata
RV1126B 的 rootfs 部分分区可能是只读或掉电易失，而 `/userdata` 分区可读写、**掉电不丢失**，是放置共享文件、日志、用户数据的合适位置。

## 三、操作步骤

以下命令在开发板上执行（192.168.1.104，root/root）；Windows 端操作单独标注。

### 第 1 步：确认 Samba 服务已内置

目的：确认固件已带 samba，无需安装。

```bash
ls -l /etc/init.d/S91smb
```

预期结果：文件存在，输出类似 `/etc/init.d/S91smb`。若不存在，说明当前固件未编译 samba，需重新配置 Buildroot。

### 第 2 步：匿名（不安全）访问——创建 smb.conf

目的：开发调试阶段快速开放共享，免密码访问。

```bash
mkdir -p /etc/samba
vi /etc/samba/smb.conf
```

写入以下内容（手册原文为截图，此为标准匿名共享写法）：

```ini
[global]
    workgroup = WORKGROUP
    server string = Samba Server %v
    security = user
    map to guest = Bad User

[share]
    path = /userdata
    browseable = yes
    writable = yes
    guest ok = yes
    force user = root
```

【补充：手册原文为截图，此处为标准写法。`map to guest = Bad User` 配合 `guest ok = yes` 实现免密匿名访问；`force user = root` 让所有访问以 root 权限落地，避免权限问题】

字段解释（手册原文）：
- `workgroup = WORKGROUP`：Samba 服务器所属工作组名称，Windows 默认工作组即 "WORKGROUP"，一般不用改；
- `server string = Samba Server %v`：服务器描述信息，客户端浏览网络时显示；`%v` 是变量，会被替换为 Samba 版本号。

重启服务生效：

```bash
/etc/init.d/S91smb restart
```

（手册建议：更稳妥的做法是直接重启开发板 `reboot`，顺便验证开机自启正常。）

预期结果：服务重启无报错；Windows 资源管理器地址栏输入 `\\192.168.1.104\share`，**不弹密码框**，直接看到 `/userdata` 内容，可读写。

### 第 3 步：安全访问（用户模式）

目的：局域网内限制访问者，需用户名密码。

添加 Samba 用户（以 root 为例，密码可与系统密码不同，存于 Samba 独立密码库）：

```bash
smbpasswd -a root
# 按提示输入两次新密码
```

修改 `/etc/samba/smb.conf` 为用户模式（去掉匿名相关行，加 valid users）：

```ini
[global]
    workgroup = WORKGROUP
    server string = Samba Server %v
    security = user

[share]
    path = /userdata
    browseable = yes
    writable = yes
    valid users = root
```

【补充：手册原文为截图，此处为标准写法】

重启服务：

```bash
/etc/init.d/S91smb restart
```

预期结果：Windows 访问 `\\192.168.1.104\share` 时弹出认证框，输入 `root` 及 smbpasswd 设置的密码后进入。

### 第 4 步（Windows 端）：映射网络驱动器

目的：把共享目录挂成 Windows 本地盘符，长期使用。

操作：资源管理器 → 此电脑 → "映射网络驱动器" → 选择盘符（如 Z:），文件夹填 `\\192.168.1.104\share`，勾选"登录时重新连接"，安全模式下输入第 3 步的用户名密码。

预期结果：Z: 盘出现在"此电脑"中，双击即进入开发板 `/userdata`，拖拽即可传输文件。

## 四、坑点与注意事项

1. **`/etc/samba/smb.conf` 默认不存在**：S91smb 服务脚本存在但配置文件缺失时服务无法正确工作，必须手动创建。
2. **匿名模式不安全**：局域网内任何人都能读写，仅限个人开发环境；对外或多人环境务必用用户模式。
3. **smbpasswd 与系统密码相互独立**：`smbpasswd -a` 添加的是 Samba 专用密码，改了 Linux root 密码不影响（也不会同步）Samba 密码。
4. **`force user = root` 有双面性**：解决权限问题的同时让所有客户端都以 root 身份写文件，匿名模式下风险更大，注意共享目录里别放敏感内容。
5. **改配置后必须重启服务**：`/etc/init.d/S91smb restart`；不生效时可重启开发板排查。
6. **Windows 端缓存问题**：切换匿名/用户模式后 Windows 可能记住旧凭据，访问异常时可执行 `net use * /delete` 清除后再连。
7. **网段可达性**：PC 与开发板须在同一局域网；开发板若按《静态 IP 笔记》固定了 192.168.1.104，则 `\\192.168.1.104\share` 地址恒定。

## 五、与 RV1126B 实战关联

- ATK-DLRV1126B 出厂 Buildroot 系统同样自带 S91smb；共享目录选 `/userdata`——可读写、掉电不丢，比 rootfs 内目录更适合当"网盘"。
- 日常调试工作流：静态 IP 固定 192.168.1.104 → Samba 映射为 Z: 盘 → 代码/模型/媒体文件直接拖拽，替代反复 adb push 与 WinSCP，效率显著提升。
- 本篇依赖《设置静态 IP》笔记中的网络基础（connman 黑名单/静态 IP）；若网络仍由 connman 托管 DHCP，IP 变化会导致 Windows 映射失效。
- 若需开机即自动带配置运行，smb.conf 放在 `/etc/samba/` 属于 rootfs 内容，重启不丢；若使用 fs-overlay/自制固件，可将配置固化进镜像（参考《创建自启动程序》笔记的持久化思路）。

# Debian 系统开发 —— 知识点与操作笔记（完整版）

> 文档来源：【正点原子】ATK-DLRV1126B Debian 系统开发手册 V1.0
> 链接：https://alientek.yuque.com/nfzuim/tsl6qb/lhexl1nrvqcnikoi
> 版本/适配：V1.0，针对 ATK-DLRV1126B 的 **Debian 系统专属**手册（出厂默认是 Buildroot 系统，跑本章实验必须先烧写 Debian 镜像）。
>
> ✅ **完整状态**：全文三章（第一章使用前准备 / 第二章 Debian 系统开发 2.1~2.13 / 第三章如何修改 rootfs 文件系统），命令均以原文核对。原文小瑕疵已如实标注：1.4 节写"第三章进行测试"是真的有第三章；2.12.10 节的小节编号原文写成 3.12.10.x（笔误，实际属于 2.12.10）。

## 一、核心结论

1. **Debian 与 Buildroot 共用同一个 Linux 内核**，内核提供的接口（sysfs、设备节点、ALSA、V4L2）完全相同——硬件测试方法两边通用；**差别全部在用户空间**：包管理（apt vs menuconfig 重编）、init（systemd vs sysvinit）、用户体系（root+linaro vs 单 root）。
2. **烧写切换是硬切换**：必须先烧写 Debian 镜像才能做本章实验；Debian 的定制不会出现在 Buildroot 系统里，反之亦然。烧写前想清楚，做完实验可烧回 Buildroot。
3. **Debian 最大优势是 apt 生态**：`apt install` 在线装软件，是"快速验证某个依赖库"的最佳路线（对比 Buildroot 改 menuconfig 重编整个系统）。
4. **用户体系**：开机串口自动以 **root 无密码**登录；SSH 默认用 **linaro/linaro**；root 默认**不能** SSH（`PermitRootLogin prohibit-password`），要开就改 sshd_config + `passwd root`。
5. **自启动两条路**：`/etc/rc.local`（简单，语句必须写在 `exit 0` 之前）和 **systemd service 单元**（正式方案，unit 放 `/etc/systemd/system`）。
6. **音频**：板载 es8390 声卡，`amixer` 设 DACL/DACR 音量 → `arecord` 录音 → `aplay` 放音，与 Buildroot 侧 ALSA 命令完全通用；mp3/mp4 播放用 `gst-play-1.0`。
7. **摄像头**：Debian 下走 **OpenCV(Python) + V4L2** 路线——`media-ctl` 找 mainpath/selfpath 节点、`v4l2-ctl` 查格式分辨率，再 `cv2.VideoCapture` 采集；OpenCV 默认 UYVY 采集、内部转 BGR，用其他格式易偏色需 `cvtColor`。
8. **网络由 NetworkManager（nmcli）托管**（对比 Buildroot 的 connman，两者底层都是 wpa_supplicant）：扫描/连接/断开/删除全是 nmcli 子命令；USB 网卡接口名形如 `wlx4ca38f7b40c5`（wlx+MAC）。
9. **WiFi 可开 AP 热点**：hostapd（认证/beacon）+ dnsmasq（发 IP）组合，板子变成局域网网关——注意手册明确"这个热点不是给你上网用的"，是局域网设备互联用。
10. **蓝牙依赖 Buildroot**：驱动模块 rtk_btusb.ko 只有在 Buildroot 配好 Wi-Fi/BT 模组时才会生成，所以自己编译 Debian 系统必须先编译 Buildroot。手册只演示 RFCOMM 远程串口（bluetoothctl 配对 + l2ping 测试）。
11. **第三章 = 离线修改 rootfs.img**：Ubuntu 上用 loop 挂载镜像 + **chroot（qemu-user-static 模拟 aarch64）**直接改文件/装包，卸载后烧写——不启动板子就能定制 Debian 根文件系统。
12. 串口波特率依然 **1500000（1.5M）**，串口芯片 **CH343**。

## 二、知识点解析

### 1. 三套用户空间对比（Buildroot / Debian）

| 维度 | Buildroot（出厂） | Debian（本篇） |
|---|---|---|
| 内核 | 同一套 Linux 6.1.141 | 同一套 Linux 6.1.141 |
| init | sysvinit（/etc/init.d/Sxx 脚本） | **systemd**（unit + systemctl） |
| 装软件 | menuconfig 勾选 → 重编烧写 | **apt 在线安装**，分钟级 |
| 网络 | connman 托管（黑名单坑） | **NetworkManager/nmcli** |
| 用户 | 单 root | root（串口自动登录）+ linaro（SSH） |
| 定制固化 | fs-overlay / 自写 package | **第三章 loop+chroot 改镜像** |
| 典型用途 | 出厂产品（小、可控、可复现） | 快速验证、跑大依赖（OpenCV/FFmpeg） |

### 2. root 无密码自动登录的机制（1.5/1.6 节）

`/lib/systemd/system/serial-getty@.service` 里出厂配置：

```
ExecStart=-/bin/sh -c '/bin/bash -l </dev/%I >/dev/%I 2>&1'      ← 出厂：直接起 root bash
#ExecStart=-/sbin/agetty -o '-p -- \\u' --keep-baud 115200,38400,9600 %I $TERM
```

`%I` 是串口设备名。这行等于"谁打开串口谁直接拿到 root shell"。1.6 的"安全登录"就是反过来：注释掉 bash 行、恢复 agetty 行——串口出现 login 提示符，用 linaro/linaro 登录。

SSH 那边：`sshd_config` 默认 `PermitRootLogin prohibit-password`（只允许密钥），这是 Debian 上游安全默认值。开发期改 `yes` 可以，但**必须配 `passwd root` 设密码**，否则局域网裸奔。

### 3. 换源与校时的顺序（2.3 节）

- RK 镜像默认已用**中科大源**（国内够快），换阿里云源是可选项。
- **先校时再 update**：系统时间不对 → HTTPS 证书校验失败 → apt update 报错。校时前先改 `/etc/ntpsec/ntp.conf` 的 server 为 pool.ntp.org，再跑 `ntpd`。
- 域名解析失败 → `/etc/resolv.conf` 加 `nameserver 114.114.114.114`。
- 概念澄清：`apt-get update` 只是**刷新本地软件列表缓存**，不是升级；升级是 `apt upgrade`。apt 建立在 dpkg 之上（dpkg 管本地 deb，apt 管仓库+依赖）。

### 4. systemd 自启动单元解析（2.8.2 节）

```ini
[Unit]
Description=Run a Custom Script at Startup
After=network.target              ← 网络就绪后再启动
[Service]
ExecStart=/root/auto_run_script.sh
[Install]
WantedBy=default.target           ← 挂到 default.target
```

- `/lib/systemd/system` 是发行版维护者的目录（升级会被覆盖）；**自己的服务一律放 `/etc/systemd/system`**（本地管理员目录，优先级更高）。
- 套路三连：`daemon-reload`（重读 unit）→ `enable`（建开机链接）→ `start`（立即运行）。禁用 `disable`，彻底删除删 unit+脚本。
- 对比 Buildroot：sysvinit 靠**文件名序号**（S50systemui 在 S49weston 后）表达顺序；systemd 靠 **After=/WantedBy= 依赖声明**。同一问题的两种答案。

### 5. 摄像头链路（2.11 节）——和 Buildroot 侧 Camera 手册同源

- `media-ctl -p -d /dev/media3 | grep -E -A 2 'rkisp_mainpath|rkisp_selfpath'`：过滤出**支持采集**的节点（原文实测 video22/video23 可同时采集；video24/25 等有特殊功能）。注意 media 节点号可能是 media0/1/2…，要确认过滤结果。
- 分辨率规则：**SP（selfpath）最大 1920x2160；MP（mainpath）最大支持到 sensor 的最高输出**（imx415 可到 4K 3840x2160）。
- OpenCV 采集格式：默认 UYVY，`VideoCapture` 解码后给的是 **BGR** 通道序（BGR 不是颜色空间只是通道顺序约定）。用 NV12 等其他格式采集容易偏色，需 `cv2.cvtColor()` 转换。
- `cap.set(cv2.CAP_PROP_FOURCC, ...('U','Y','V','Y'))` 设格式，`cap.set(3/4/5/10)` 分别是宽/高/帧率/亮度（数字索引是 OpenCV 老式 API）。

### 6. nmcli 与 connman 的关系（2.12 节）

- NetworkManager（Redhat 起源，GNOME 维护）与 ConnMan 都是**连接管理守护进程**，都通过 D-Bus 上报状态，**底层都是 wpa_supplicant** 干实际的 WiFi 认证。Debian12 出厂用 nmcli。
- 接口名 `wlx4ca38f7b40c5` = `wlx` + MAC 地址（udev 命名规则），所以每块板/每个网卡名字不同，**照抄手册必错，要替换成自己的**。
- 默认加载驱动即开启；关/开用 `nmcli radio wifi off|on`。
- AP 模式分工：**hostapd** 负责 beacon/认证（变成 AP 角色），**dnsmasq** 负责 DHCP 发 IP + DNS，`ifconfig` 手动给网卡配网关 IP。三者缺一不可。
- 手册 AP 配置里 `wpa=3`（WPA1+2 混合）、`wpa_pairwise=TKIP` + `rsn_pairwise=CCMP`（兼容老设备）、`hw_mode=g`（2.4G）+ `channel=6`、`ignore_broadcast_ssid=0`（广播 SSID）。

### 7. 蓝牙协议栈与依赖（2.13 节）

- 手册列出九个协议，重点：**RFCOMM**（远程串口，本次演示）、**A2DP**（高质量音频）、**HFP**（耳机通话）、GATT/ATT（低功耗数据交换）。
- **依赖关系是关键坑**：rtk_btusb.ko 等 BT 驱动模块由 Buildroot 配置生成后打进 Debian 镜像——自编译 Debian 必须先编译 Buildroot。
- 配对流程：bluetoothctl 里 `power on → agent on → discoverable on → scan on → scan off → pair MAC → trust MAC`；**trust 不能省**（只 pair 不 trust 下次要重配对）。
- 测试：`hciconfig hci0 piscan`（可被发现+可连接）、`hcitool scan`（扫周围）、`l2ping MAC`（链路层 ping，验证连接质量）。

### 8. 第三章 loop 挂载 + chroot 原理

- rootfs.img 本质是 ext4 磁盘镜像，`mount -o loop` 挂成目录后直接增删改文件。
- 要**在镜像里执行 aarch64 程序**（如 apt）就需要 chroot + **qemu-user-static**（binfmt 把 aarch64 ELF 透明转发给 qemu 模拟执行）。
- chroot 前必须 bind 进去的目录：`/proc`（ps 等要用）、`/sys`、`/dev`、`/dev/pts`（终端）；拷宿主 `/etc/resolv.conf` 进去让 chroot 里能解析域名；补 dev 节点（console/null/zero）和 apt 缓存目录。
- 手册给的 `mount.sh` 脚本把这些都自动化了：`-m` 挂载、`-c` 进 chroot、`-u` 卸载（自动清理 qemu 拷贝、反 bind、强卸残留），还处理了 MBR 分区镜像算 offset 的情况。

## 三、操作步骤

以下命令均在 **Debian 系统**终端执行（串口 1500000 或 SSH）。你的板子当前跑的是 Buildroot——先做批次 0。

### 批次 0：烧写 Debian 镜像（前提）

按《10、用户手册 → 03、辅助文档 → 03【正点原子】ATK-DLRV1126B 出厂镜像烧录指导》烧写 Debian 固件。
预期：开机进 Debian 12 桌面，串口 root 自动登录。
⚠️ 覆盖 Buildroot 系统，之前 Buildroot 侧的定制（静态 IP、S50systemui 等）全部失效；想回去随时烧回 Buildroot 镜像。

### 批次 1：版本确认与串口准备

```bash
cat /etc/issue        # 预期：Debian GNU/Linux 12 \n \l
```

PC 侧：装 CH343SER.EXE（**装过 CH340 的跳过！装了反而乱码**）→ MobaXterm Serial → CH343 端口 → **波特率 1500000** → 接 UART 丝印 Type-C。

### 批次 2：开启 root SSH（1.5 节）

```bash
vi /etc/ssh/sshd_config      # #PermitRootLogin prohibit-password 改为 PermitRootLogin yes
systemctl restart sshd
passwd root                  # 设 root 密码（输入两次，不回显）
```

预期：PC 上 `ssh root@<板IP>` 用刚设的密码可登录。平时 SSH 也可用 linaro/linaro（只能写 /home/linaro）。

### 批次 3：串口安全登录（1.6 节，可选）

```bash
vi /lib/systemd/system/serial-getty@.service
# 注释 bash 行，恢复 agetty 行：
# ExecStart=-/sbin/agetty -o '-p -- \\u' --keep-baud 115200,38400,9600 %I $TERM
reboot
```

预期：串口出现 login 提示符，linaro/linaro 可登录。

### 批次 4：apt 校时 + 更新 + 增删演练（2.3~2.7 节）

```bash
# 1) 校时（先改 /etc/ntpsec/ntp.conf 的 server 为 0~3.pool.ntp.org iburst，如已是则跳过）
ntpd
# 2) 更新软件列表（须插网线且可上网；解析失败则 echo "nameserver 114.114.114.114" >> /etc/resolv.conf）
apt-get update
# 3) 增删演练
apt list --installed | grep vim     # 确认 vim 已装
apt remove vim                      # 卸载，输入 y
apt install vim                     # 装回
apt list                            # 查看仓库全部可装软件
```

预期：update 看到中科大源 hit/get；remove/install 全程无报错。
换源（可选）：`/etc/apt/sources.list` 整体替换为阿里云 bookworm 四段（main / bookworm-security / bookworm-updates / bookworm-backports，各含 deb-src），再 `apt-get update`。

### 批次 5：rc.local 自启动（2.8.1 节）

```bash
vi /etc/rc.local
# 在 exit 0 之前加：  echo "111111111111" > /dev/ttyFIQ0
reboot
```

预期：重启后串口打印 1111…。**语句必须在 exit 0 之前**。

### 批次 6：systemd 服务自启动（2.8.2 节）

```bash
# 1) 脚本
vi /root/auto_run_script.sh
#   #!/bin/bash
#   echo "2222222222222222222222222222" > /dev/ttyFIQ0
chmod +x /root/auto_run_script.sh
# 2) unit（cd /etc/systemd/system 后 vi auto_run_script.service，内容见解析 4）
systemctl daemon-reload
systemctl enable auto_run_script.service
systemctl start auto_run_script.service      # 立即验证一次
reboot
```

预期：立即执行时串口出现 2222…；重启后仍出现；`systemctl status auto_run_script` 显示 active。
回退：`systemctl disable auto_run_script.service`；彻底删除删 unit 文件和脚本。

### 批次 7：音频（2.9 节）

```bash
cat /sys/class/sound/card*/id        # 预期 es8390
amixer -c 0 contents | grep -A 5 "DAC. Playback Volume"    # 查音量范围
amixer -c 0 cset name='DACL Playback Volume' 190
amixer -c 0 cset name='DACR Playback Volume' 190           # 左右一致防偏音
arecord -D hw:0,0 -f S16_LE -r 48000 -c 2 -d 10 /tmp/test-mic.wav   # 录 10 秒
aplay -D hw:0,0 /tmp/test-mic.wav    # 底板喇叭回放
gst-play-1.0 --audiosink="alsasink device=hw:0,0" /oem/piano2-CoolEdit.mp3   # 播 mp3
```

arecord 参数：`-D` 设备、`-f` 采样格式、`-r` 采样率、`-c` 声道、`-d` 时长秒。

### 批次 8：视频播放（2.10 节）

```bash
gst-play-1.0 --audiosink="alsasink device=hw:0,0" /usr/local/test.mp4
```

### 批次 9：摄像头 OpenCV 开发（2.11 节）

```bash
# 1) 环境（须联网）
apt update
apt-get install python3-pip
pip3 install --upgrade pip --break-system-packages
python3 -m pip install opencv-python --break-system-packages   # pip 自动带 numpy
# 2) 找节点（MIPI imx415 上电前插好，不可热插拔，镜头不朝核心板）
media-ctl -p -d /dev/media3 | grep -E -A 2 'rkisp_mainpath|rkisp_selfpath'
v4l2-ctl --get-fmt-video -d /dev/video23
v4l2-ctl -d /dev/video23 --list-formats
v4l2-ctl -d /dev/video23 --list-formats-ext     # SP 最大 1920x2160；MP 到 sensor 最高（imx415 4K）
# 3) 图形方式也可用桌面"影音→茄子(cheese)"开摄像头
```

然后新建 `/root/camera_cap.py`（原文代码：`cv2.VideoCapture(23)` → 设 UYVY FOURCC → sleep 2s → `cap.set(5,30)/(3,640)/(4,480)/(10,50)` → 循环 `cv2.imshow("camera", frame)`，`waitKey(1)`，按 q 退出，`cap.release()`），执行：

```bash
python3 camera_cap.py          # 桌面显示采集画面，Ctrl+C 停止
v4l2-ctl -d /dev/video23 --all # 核对实际生效的格式/分辨率
```

预期：Debian 桌面出现 640x480@30 实时画面；`--all` 显示的格式与你 set 的一致。
（接了键盘的话选中图像窗口按 q 退出。）

### 批次 10：WiFi 连接（2.12 节）

```bash
ifconfig                        # 确认驱动已加载出 wlx… 接口（驱动模块 8733bu.ko 已内置）
nmcli device status             # 找到自己板子的 wlx4xxxxx 接口名（照抄手册必错，用你自己的！）
nmcli radio wifi on             # 若是关闭状态
nmcli device wifi               # 获取扫描结果（NM 自动周期扫描，一般 <30s 一次）
nmcli device wifi list --rescan yes    # 或立刻重扫；nmcli device wifi rescan 只触发不显示
nmcli device wifi connect "热点名" password "热点密码"    # 热点名带空格用英文双引号
nmcli device status             # 复查 connected
nmcli connection down "热点名"  # 断开（up 重新连）
nmcli connection delete "热点名"  # 删除（连密码一起删）
```

### 批次 11：WiFi AP 热点（2.12.10 节）

前提：**确保当前没有连接任何热点**（上一步连过且未删的话，开机驱动加载后会自动回连——先 delete）。

```bash
# 1) 装工具（须有线网络在线）
apt-get install hostapd dnsmasq
# 2) /root/dnsmasq.conf（interface 换成自己的 wlx 接口名）：
#    interface=wlx4ea38f7b40c5
#    dhcp-range=192.168.4.2,192.168.4.254,255.255.255.0,24h
#    port=111
# 3) /root/hostapd.conf：
#    interface=wlx4ea38f7b40c5
#    ssid=alientek_softap
#    driver=nl80211
#    channel=6
#    hw_mode=g
#    ignore_broadcast_ssid=0
#    auth_algs=1
#    wpa=3
#    wpa_passphrase=12345678
#    wpa_key_mgmt=WPA-PSK
#    wpa_pairwise=TKIP
#    rsn_pairwise=CCMP
# 4) 给网卡配网关 IP
ifconfig wlx4ea38f7b40c5 192.168.4.3
ifconfig                        # 核对
# 5) 启动
dnsmasq -C dnsmasq.conf
hostapd ./hostapd.conf -B       # -B 后台运行
```

预期：手机搜到 `alientek_softap`（密码 12345678）→ 连接后拿到 192.168.4.x（原文实测手机拿到 192.168.4.4），板子 192.168.4.3 充当网关。**此热点仅供局域网设备互联（如网络编程收发），不能给手机上网**。

### 批次 12：蓝牙配对与测试（2.13 节）

```bash
# 驱动模块（Buildroot 生成、Debian 内置）：
# /usr/lib/modules/6.1.141/kernel/drivers/bluetooth/bluetooth_usb_driver/rtk_btusb.ko
bluetoothctl
  power on
  agent on
  discoverable on
  scan on          # 等扫描到目标设备
  scan off
  pair 60:AB:67:65:93:E8      # 换成你自己的 MAC；手机端会弹配对码
  trust 60:AB:67:65:93:E8     # 信任，下次免重配
  quit
hciconfig hci0 piscan
hcitool scan
l2ping EC:81:50:75:4F:E6       # 换成对方 MAC，链路层 ping
```

图形方式：安卓手机蓝牙页点 "ATK-DLRV1126B" 配对，桌面弹窗点确认。

### 批次 13：第三章 离线修改 rootfs.img（Ubuntu 侧）

```bash
# 1) 环境（Ubuntu 虚拟机）
sudo apt-get install e2fsprogs qemu-user-static binfmt-support
# 2) 保存手册的 mount.sh 到 Ubuntu（挂载/卸载/chroot 三合一脚本），chmod +x mount.sh
#    脚本功能：识别 ext4/MBR 镜像 → loop 挂载到 /mnt/<name>_rootfs
#              → 拷 qemu-aarch64-static 进镜像 → bind /proc /sys /dev /dev/pts
#              → 拷 resolv.conf → 补 dev 节点 → 建 apt 缓存目录
# 3) rootfs.img 与脚本放同一目录后：
sudo ./mount.sh -m rootfs      # 挂载（预期输出挂载点 /mnt/rootfs_rootfs）
sudo ./mount.sh -c rootfs      # 进入 chroot（预期提示符变成镜像内 root 环境）
# 4) chroot 内装软件测试：
apt-get update
apt-get install vim
exit                           # 退出 chroot
# 5) 卸载（卸载干净才能烧写）：
sudo ./mount.sh -u rootfs.img
losetup -l                     # 确认无残留 loop 占用
```

预期：chroot 里 apt 正常工作（qemu 模拟 aarch64 跑 arm 版 apt/dpkg）；改完的 rootfs.img 烧写后定制即生效。

## 四、坑点与注意事项

1. **CH340/CH343 驱动冲突**：装过 CH340 的电脑不要再装 CH343SER.EXE，装了反而串口乱码（原文加粗强调）。
2. **波特率 1500000**：串口工具手动填，填 115200 全是乱码。
3. **烧 Debian 覆盖 Buildroot**：Buildroot 侧定制全部失效，实验完烧回。
4. **root 无密码自动登录是安全隐患**：任何人接串口就是 root；按批次 3 恢复 agetty 登录。
5. **先校时再 apt update**：时间不对 → 证书校验失败。
6. **rc.local 语句写在 exit 0 之后不会执行**。
7. **systemd unit 放错目录**：自己的服务放 `/etc/systemd/system`，别放 `/lib`（会被包升级覆盖）。
8. **改 unit 后必须 `daemon-reload`**。
9. **OpenCV 格式**：默认 UYVY→BGR 没问题；自己换 NV12 等格式采集容易偏色，需 `cvtColor()` 转换。
10. **摄像头不可热插拔**：上电前插好，注意方向，镜头不朝核心板。
11. **wlx 接口名照抄必错**：`wlx+MAC` 每块板不同，所有 nmcli/hostapd/dnsmasq 配置里的 interface 都要换成自己 `nmcli device status` 查到的名字（手册自己两处截图的 MAC 都不一样：wlx4ca38… 和 wlx4ea38…）。
12. **AP 前必须确保无连接**：连过的热点未删除时，开机加载驱动会自动回连，AP 起不来。
13. **AP 热点不能上网**：仅局域网设备互联用途。
14. **蓝牙依赖 Buildroot**：自编译 Debian 必须先编译 Buildroot，否则 rtk_btusb.ko 都没有。
15. **trust 不能省**：只 pair 不 trust，下次连接要重新配对。
16. **烧写前必须卸载干净**：loop 占用会导致镜像不完整；烧写前 `losetup -l` 确认。
17. **原文编号笔误**：2.12.10 节内部小节写作 3.12.10.x，实际都属于 2.12.10，不影响操作。

## 五、与 RV1126B 实战关联

- **两条产品路线**：你的 RTSP/摄像头/GStreamer 主线在 Buildroot 出厂系统上做；Debian 是"快速验证依赖"的路线（apt 十分钟装 OpenCV/FFmpeg 全家桶，不用动 menuconfig）。交付产品回 Buildroot。
- **rootfs 定制的另一半拼图**：Buildroot 侧学的是"改配方重编译"（fs-overlay/package/savedefconfig）；Debian 第三章是"改现成镜像"（loop+chroot）。两条路线解决同一个问题——把定制固化进 rootfs，看项目用哪套文件系统选哪条。
- **网络管理对比**：Buildroot 用 connman（静态 IP 需黑名单那个坑），Debian 用 NetworkManager（nmcli 直管，反而简单）——交付哪个系统就按哪个体系出配置。
- **摄像头链路同源**：media-ctl 找 mainpath/selfpath、SP 1920x2160 上限、MP 到 sensor 上限，与之前 Camera 应用开发手册的结论完全一致；OpenCV 采集适合算法验证（你 RTSP 项目的 self_path 算法路线可以先在 Debian 上用 python 快速原型）。
- **音频命令通用**：amixer/arecord/aplay/gst-play 全是 ALSA/GStreamer 层，两套系统命令一致，音视频手册的录音增益经验直接可用。
- **蓝牙补充**：Buildroot 手册侧实测 hci0 已 UP；Debian 这篇补了完整配对协议（pair/trust/l2ping），两边合起来蓝牙这块就闭环了。
- 明早学习路线建议：**批次 0（烧写）→ 2（root SSH）→ 4（apt 闭环）→ 5/6（自启动两法）→ 7（音频）**为核心闭环；9~13（摄像头/WiFi/蓝牙/第三章）按兴趣深入。批次 0 会覆盖出厂系统，做之前想清楚要不要这轮切系统。

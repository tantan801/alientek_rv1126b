# ATK-DLRV1126B SDK 开发手册 V1.2 — 学习笔记

> **来源**：[【正点原子】ATK-DLRV1126B_SDK开发手册V1.2](https://alientek.yuque.com/nfzuim/tsl6qb/gaurx4hqz2u5ufxp#ENvsI)
> **整理日期**：2026-11-26
> **版本记录**：V1.0 初稿（2025.12.04）→ V1.1 更新 IPC 相关配置（2026.03.20）→ V1.2 IPC 系统镜像增加 sample_* 说明（2026.07.22）
>
> **标注约定**：
> - 【原文】= 手册内容；【补充】= 我的整理/推断，非手册原文
> - ⚠️ 手册中 1.4 节依赖清单、3.4/3.5 节正文在网页中以**图片**呈现无法文字抓取，相关小节标注"图片内容，待人工补录"

---

## 0. 前言要点【原文】

- 手册只讲 **SDK 编译及使用**，不再讲内核/U-Boot/Buildroot 概念（概念参考正点原子 ALPHA 开发板教程，即 i.MX6ULL 系列）。
- 前提：熟练 Ubuntu 基本操作（解压、创建/修改文件）。
- **重要结论**：无额外功能定制时，不用开发内核/U-Boot/Buildroot，直接基于现成 SDK 做**应用开发**更省事；要改功能才需要动 SDK。

---

## 1. SDK 源码安装及注意事项

### 1.1 SDK 源码安装【原文】

- SDK 包：`atk_dlrv1126b_linux6.1_sdk_release_v1.0.0_20251202.tar.gz`
  - 网盘路径：开发板网盘 B 盘 → 开发环境及SDK → 02、ATK-DLRV1126B开发板SDK → 01、linux6.1_sdk
  - `v1.0.0` = 发布版本号；`20251202` = 发布日期
- 操作：拷贝到 Ubuntu 虚拟机**家目录**，在家目录解压、编译。
- **三大禁令（手册反复强调两次）**：
  1. ❌ 不要用 root 用户编译/解压 SDK 源码
  2. ❌ 不要用 sudo 权限解压 SDK 源码
  3. ❌ 不要解压到含**中文字符**的路径
- **repo 机制**：检出后源码目录里有隐藏目录 `.repo`。Rockchip 用 Google 的 **repo** 工具管理多仓库 Git 结构（统一管理所有子仓库的版本、依赖、同步状态）。
- 检出完成后可删除原 tar.gz 释放空间。

【补充·结合我自己的环境】
- 虚拟机（alientek@192.168.1.103，Ubuntu 20.04）家目录下已有 `~/atk_dlrv1126b_linux6.1_sdk/`，说明 SDK 包已解压过；待检查 `.repo` 是否完整检出。
- 交叉编译工具链：SDK 自带一份在 `prebuilts/`（见 2.1）；我昨天又按第四讲单独装了 `/opt/atk-dlrv1126b-toolchain`（gcc 13.4.0 Buildroot）。两者功能一致，SDK 全量编译用 SDK 自带的即可。

### 1.2 主机环境配置【原文】

| 项目 | 要求 |
|------|------|
| Ubuntu 版本 | 基于 **Ubuntu 20.04 LTS** 开发测试，建议同版本；高手可试更高版本，初学者严格用 20.04 |
| 磁盘 | **≥ 100GB**，建议 150GB+ |
| 内存 | 建议 ≥ 8GB；最低 4GB 需配交换空间 |
| CPU | 尽量多分核心 |

- 内存紧张 → 参考网盘 A 盘辅助文档【正点原子】Ubuntu 扩充 swap 交换空间参考手册。
- 完整编译耗时 **约 1.5~3 小时**（SSD 明显快于机械盘，取决于 CPU 核数/主频/内存）。

### 1.3 特别注意事项【原文】

同 1.1 三大禁令（root / sudo / 中文路径）。

### 1.4 主机安装依赖库和工具

> ⚠️ **图片内容，待人工补录**：手册此节仅保留一句文字——"若使用其他版本 Ubuntu，请根据安装包名称采用对应的安装命令；若编译遇到报错，可以视报错信息，安装对应的软件包。"具体 apt 包清单是截图，需看原文档。

【补充·非手册原文】RK 系列 SDK 常见主机依赖（编译报缺包时按报错补装）：

```bash
sudo apt-get install repo git ssh libncurses-dev flex bison openssl \
libssl-dev dkms libelf-dev libudev-dev libpci-dev liblzo2-dev libisl-dev \
gcc-multilib g++-multilib libsdl1.2-dev lib32stdc++6 gcc-aarch64-linux-gnu \
device-tree-compiler lzop u-boot-tools mtools mtools4 dosfstools dcfldd \
lrzsz openssh-server parted python3-pip
```

注意：以上为通用参考清单，以原手册截图为准。

---

## 2. SDK 编译

### 2.1 SDK 目录介绍【原文】

SDK 根目录下每个目录（或其子目录）基本对应一个 git 工程：

| 目录 | 作用 |
|---|---|
| `app/` | 上层应用及其它 C/C++ 应用程序 |
| `buildroot/` | 基于 buildroot 开发的根文件系统 |
| `device/rockchip/` | 各芯片**板级配置文件**、**Parameter 分区表**、编译与打包固件的脚本及预备文件 |
| `docs/` | 芯片模块开发指导、平台支持列表、Linux 开发指南等 |
| `external/` | 第三方库：音频、视频、网络、recovery 等 |
| `kernel/` | Linux 6.1 内核源码 |
| `prebuilts/` | **交叉编译工具链** |
| `rkbin/` | Rockchip 相关 Binary 和工具 |
| `rockdev/` | **编译输出固件**（编译后才生成） |
| `tools/` | Linux/Windows 常用工具：RKDevTool、Linux_Upgrade_Tool、SD 卡升级启动制作、批量烧录工具等 |
| `u-boot/` | U-Boot 源码 |

（另有一些链接文件，手册未列出。）

### 2.2 build.sh 初探【原文】

- `build.sh` 是 RK 编译脚本：可一键全自动编译整个 SDK，也可单独编 U-Boot / Kernel / Buildroot 并打包镜像。
- 它是**软链接**，实际指向 `device/rockchip/common/build.sh`。
- 用法：`Usage: build.sh [OPTIONS]`，**默认选项为 `all`**。
- 常用示例：

```bash
./build.sh clean-kernel   # 清除内核编译产物
```

【补充·按功能归类的常用项】（完整选项见手册 2.2，此处摘高频使用）

| 类别 | 命令 |
|---|---|
| 板级选择 | `lunch`、`chip`、`defconfig`、`<板级名>_defconfig` |
| 板级配置编辑 | `menuconfig`、`olddefconfig`、`savedefconfig` |
| 内核 | `kernel-6.1` / `kernel`、`kernel-modules`、`kernel-config`、`kernel-make`、`clean-kernel` |
| U-Boot | `uboot` / `u-boot`、`loader`、`clean-loader` |
| Buildroot | `buildroot-config`(bconfig)、`buildroot-make`(bmake)、`buildroot-shell`(bshell)、`buildroot`、`rootfs` |
| 打包 | `firmware`、`updateimg`、`ota-updateimg`、`all`、`all-release` |
| 清理 | `cleanall`、`clean-rootfs`、`clean-firmware`、`clean-updateimg` 等 |

### 2.3 选择 SDK 板级文件【原文】

编译前先选板级配置（决定编什么类型的镜像、用哪个设备树/内核配置/文件系统）：

```bash
./build.sh lunch
```

可用 defconfig（在 `device/rockchip/rv1126b/` 下）：

| 序号 | defconfig | 说明 |
|---|---|---|
| 01 | `atk_dlrv1126b_automipi_defconfig` | **自动识别**正点原子在售 MIPI 屏（不确定分辨率就选它） |
| 02 | `atk_dlrv1126b_automipi_amp_mcu_defconfig` | automipi + AMP/MCU（要验证 AMP 就选带 AMP 的） |
| 03 | `atk_dlrv1126b_automipi_ipc_defconfig` | **IPC 摄像头**配置（Rockit 框架，见 3.1.4） |
| 04 | `atk_dlrv1126b_mipi720x1280_defconfig` | 单设备树 720x1280 |
| 05 | `atk_dlrv1126b_mipi800x1280_defconfig` | 单设备树 800x1280 |
| 06 | `atk_dlrv1126b_mipi1080x1920_defconfig` | 单设备树 1080x1920 |

- 工业级 RV1126BJ 与商业级 RV1126B 配置**一样**，无需区分。
- 01~05 可随意切换编译测试，**无需重新清除编译**。

### 2.4 SDK 全自动编译【原文】

- 前提：**必须先执行一次 `./build.sh lunch`** 选板级（之后不用再选，直接 `./build.sh` 即可）。
- 编译命令：

```bash
./build.sh
```

- 耗时：约 3 小时左右（受磁盘速度、CPU 核数、内存影响）。

### 2.5 生成的镜像文件【原文】

- 输出路径：`SDK/rockdev/`（其下是软链接）。
- ⚠️ 拷到 Windows 烧录用 **WinSCP**，**不要**用 MobaXterm 的 ssh 拷贝或 Ubuntu 拖拽方式，防止传输不全。

| 镜像 | 作用 | 烧写分区 |
|---|---|---|
| `MiniLoaderAll.bin` | U-Boot 之前的 Loader：**TPL**（初始化 DDR，跑在 SRAM）+ **SPL**（跑在 DDR，加载引导 uboot.img） | — |
| `uboot.img` | FIT 镜像：trust（ARM Trusted Firmware + OP-TEE OS）+ u-boot + u-boot dtb | uboot |
| `boot.img` | FIT 镜像：内核 + 内核 DTB + resource.img | boot |
| `misc.img` | BCB（Bootloader Control Block），用于系统/U-Boot/recovery 间通信 | misc |
| `parameter.txt` | RK **分区表**（分区名 + 起止地址），不烧进 Flash，仅用于定义分区 | — |
| `recovery.img` | recovery 镜像（ramdisk + 内核 + DTB + resource.img），设备修复/升级 | recovery |
| `rootfs.img` | 根文件系统镜像（库、可执行文件等） | rootfs |
| `oem.img` | 厂家 APP/数据，启动后挂载 `/oem` | oem |
| `userdata.img` | 用户 APP/数据，启动后挂载 `/userdata` | userdata |
| `update.img` | 把上述全部打包成的**单一完整固件** | — |

---

## 3. SDK 开发

### 3.1 SDK 板级配置文件开发

#### 3.1.1 位置【原文】

```
<SDK>/device/rockchip/rv1126b/
```

#### 3.1.2 板级配置文件详解【原文】

以 `04_atk_dlrv1126b_mipi720x1280_defconfig` 为例：

```
RK_ROOTFS_PREBUILT_TOOLS=y
RK_UBOOT_SPL=y
RK_UBOOT_CFG="alientek_rv1126b"
RK_KERNEL_CFG="alientek_rv1126b_defconfig"
RK_KERNEL_DTS_NAME="rv1126b-alientek-mipi720x1280"
RK_BUILDROOT_CFG="alientek_rv1126b"
RK_RECOVERY_BASE_CFG="alientek_rv1126b"
RK_ROOTFS_HOSTNAME_CUSTOM=y
RK_ROOTFS_HOSTNAME="ATK-DLRV1126B"
RK_USE_FIT_IMG=y
RK_WIFIBT=n
RK_ROOTFS_INSTALL_MODULES=y
```

| 字段 | 含义 | 对应文件位置 |
|---|---|---|
| `RK_ROOTFS_PREBUILT_TOOLS=y` | 使能预编译工具 | — |
| `RK_UBOOT_SPL` | 使能 SPL，一般都需要 | — |
| `RK_UBOOT_CFG` | U-Boot defconfig = `alientek_rv1126b_defconfig` | `SDK/u-boot/configs/alientek_rv1126b_defconfig` |
| `RK_KERNEL_CFG` | 内核 defconfig | `SDK/kernel/arch/arm64/configs/alientek_rv1126b_defconfig` |
| `RK_KERNEL_DTS_NAME` | 内核设备树名 | `SDK/kernel/arch/arm64/boot/dts/rockchip/rv1126b-alientek-mipi720x1280.dts` |
| `RK_BUILDROOT_CFG` | Buildroot defconfig | `SDK/buildroot/configs/alientek_rv1126b_defconfig` |
| `RK_ROOTFS_HOSTNAME_CUSTOM=y` | 自定义 hostname 使能 | — |
| `RK_ROOTFS_HOSTNAME` | 主机名 → `/etc/hostname` | "ATK-DLRV1126B" |
| `RK_USE_FIT_IMG=y` | 使用 FIT 镜像 | — |
| `RK_WIFIBT=n` | 失能 RK 自定义 WiFi/BT 驱动 | — |
| `RK_ROOTFS_INSTALL_MODULES=y` | 内核模块装进 rootfs 的 `/lib/modules` | — |

#### 3.1.3 如何修改板级配置文件【原文】

```bash
./build.sh menuconfig                                # 已 lunch 过
./build.sh 04_atk_dlrv1126b_mipi720x1280_defconfig menuconfig   # 直接指定板级
```

- ⚠️ 改了板级配置里的**设备树名字**，内核必须存在**同名 DTS**，否则编译/启动出错。
- ⚠️ `auto_mipi` 系列是**多设备树配置**（同时编多个 DTS，开机按 HWID 自动识别屏幕加载）。是正点原子专用的，识别其所有在售 MIPI 屏。**用户自定义板级请参考 04 这种单设备树配置**。

#### 3.1.4 IPC 板级配置文件（Rockit 框架）【原文】

- v1.2.0（20260320）及以后版本板级配置包含 IPC 配置；`03_atk_dlrv1126b_automipi_ipc_defconfig` 是 IPC 摄像头配置。
- **MIPI 摄像头必须插 CSI0**（默认 IPC 设备树只配了 CSI0，插 CSI1 看不到画面），且**断电才能插拔**。
- 两条技术路线：
  - IPC 板级 → **Rockit 框架**，对外提供 **MPI（Media Process Interface）** 接口做应用开发
  - 其他板级 → **GStreamer 框架**
- 固件来源：网 A 盘 `08、系统镜像/01、Linux_buildroot系统镜像/update_ipc.img`，或自己选 03 配置编译出的 `update.img`。
- **IPC 固件使用要求**：
  - MIPI 摄像头插 CSI0（否则 `/etc/init.d/S99rkipc` 启动失败）
  - 插网线自动获取 IP，浏览器访问 `http://<开发板IP>`，账号/密码 **admin/admin**
- **不想开机跑 rkipc**：改 `/etc/init.d/S99rkipc` 禁止它杀 `rkaiq_3A_server`，并改 `/usr/bin/RkLunch.sh` 注释掉 rkipc。
  - ⚠️ **不要直接删除 S99rkipc**——它调用的 `RkLunch.sh` 负责加载 rockit/rkmpp 驱动、初始化 `/dev/mpi`。
- 双 MIPI 摄像头：默认只开一个；要在 IPC 设备树启用 CSI1（如 `rv1126b-alientek-mipi720x1280-ipc.dts` 里把 CSI1 节点的 `"disabled"` 改 `"okay"`）。**开了两个就必须两个都插**，只插一个 rkipc 运行失败。
- IPC 系统镜像**没有** Qt/lvgl/python/gstreamer（主打网络摄像头）。
- rkipc 配置文件：`/userdata/rkipc.ini`；更多资料：`SDK/app/rkipc/doc`。

#### 3.1.5 如何禁用 IPC（只想用 ROCKIT）【原文】

1. 把 `/etc/init.d/S99rkipc` 改名为 `/etc/init.d/K99rkipc`（开机就不跑 rkipc）。
2. `S99rkipc` 会调 `/usr/bin/RkLunch.sh` 装驱动模块；也可手动装，装完用 `lsmod` 确认 ROCKIT 所需模块齐了。

**跑 sample 例程**【原文】：
- 运行前**必须先关 rkipc、开 rkaiq_3A_server**。
- 例程位置：`SDK/external/samples`（默认已编进 IPC 系统镜像），用法看各 Demo 的 `-h`；指令示例见 `SDK/external/samples/simple_test/simple_cmd_rv1126b.txt`。
- ROCKIT 官方文档没更新，只能自己研究：
  - `SDK/external/rockit/` 说明与例程
  - `SDK/docs/cn/Linux/Multimedia/Rockchip_User_Guide_Linux_Rockit_CN.pdf`（**太老，可能与 SDK 不对应，仅参考**）

### 3.2 U-Boot 开发

#### 3.2.1 如何修改 defconfig【原文】

- 配置文件：`SDK/u-boot/configs/alientek_rv1126b_defconfig`
- 方法一：直接编辑该文件。
- 方法二：进 `SDK/u-boot` 用 menuconfig 修改后保存回该 defconfig。

【补充·标准 U-Boot 操作】（手册正文此处有截图，命令为通用形式）：

```bash
cd SDK/u-boot
make alientek_rv1126b_defconfig
make menuconfig        # 修改
# 手动保存：用 scripts/kconfig/save config 或 diffconfig 生成新 defconfig
```

- ⚠️ 手册强调：**只有 U-Boot 不用 `./build.sh` 保存 defconfig**（build.sh 管不了它），其它都能用 build.sh 存配置。

### 3.3 Kernel 开发

#### 3.3.1 如何修改 defconfig【原文】

- 文件：`SDK/kernel/arch/arm64/configs/alientek_rv1126b_defconfig`
- 用 `./build.sh` 打开 menuconfig 修改，**保存时自动写回**该 defconfig。
- 手册**强烈建议**统一用 `./build.sh` 改内核 defconfig（保持一致性）；只有 U-Boot 例外。

【补充】对应 build.sh 命令：`./build.sh kernel-config`（别名 `kconfig`）。

#### 3.3.2 修改 dts【原文】

- **必须改"当前板级配置指定的那个 dts"**——不同板级配置用的 dts 不一样！
- 路径模板：`SDK/kernel/arch/arm64/boot/dts/rockchip/<RK_KERNEL_DTS_NAME>.dts`
- 例：`rv1126b-alientek-mipi720x1280.dts`；IPC 变体：`rv1126b-alientek-mipi720x1280-ipc.dts`

### 3.4 buildroot 开发

> ⚠️ **正文为图片/未加载，待人工补录**：含 3.4.1 如何修改 defconfig、3.4.2 如何添加用户固件、3.4.3 如何重新编译某个 Package。

【补充·由 2.2 的 build.sh 选项可推的通用操作】（以手册截图为准）：

- defconfig 路径：`SDK/buildroot/configs/alientek_rv1126b_defconfig`
- 改配置：`./build.sh buildroot-config`（bconfig）→ 菜单界面，保存回 defconfig
- 重新编译单个包：进入 `./build.sh buildroot-shell`（bshell）后用 `make <pkg>-dirclean && make <pkg>` 或 `make <pkg>-rebuild`（buildroot 惯例）
- 整个 rootfs 重编：`./build.sh buildroot` / `./build.sh rootfs`

### 3.5 如何烧写固件

> ⚠️ **正文为图片/未加载，待人工补录**。

【原文可确定的部分】：
- 固件在 `SDK/rockdev/`；烧录用 **RKDevTool**，参考网盘用户手册/辅助文档下的**出厂镜像烧录文档**。
- 拷镜像到 Windows 必须用 **WinSCP**（不要 MobaXterm ssh 拷贝/拖拽，防止传输不全）。
- 烧写工具也在 `SDK/tools/`（RKDevTool、Linux_Upgrade_Tool）。

---

## 4. 我的环境对照与下一步【补充】

| 手册要求 | 我的状态 |
|---|---|
| Ubuntu 20.04 | ✅ alientek@192.168.1.03（20.04，kernel 5.15） |
| 家目录 SDK | 有 `~/atk_dlrv1126b_linux6.1_sdk/`，**待查 `.repo` 完整性** |
| 磁盘 ≥100G | ✅ 364G 可用 |
| 交叉工具链 | ✅ `/opt/atk-dlrv1126b-toolchain`（第四讲装的）；SDK 内 `prebuilts/` 还有一份 |
| `./build.sh lunch` | ⬜ 未执行 |
| 全量编译 | ⬜ 未执行（预计 1.5~3h） |

**建议下一步**：
1. `ls -a ~/atk_dlrv1126b_linux6.1_sdk/` 确认 `.repo` 和 build.sh；
2. `df -h` / 内存检查后 `./build.sh lunch` 选 `01_atk_dlrv1126b_automipi_defconfig`（不确定屏分辨率时的安全选择）；
3. `./build.sh` 全量编译（约 3h，后台跑）。

# Buildroot 入门与学习笔记（语雀快速使用手册 + 正点原子官方手册中文版）

> **材料来源**：  
> ① 语雀《【正点原子】Buildroot快速使用手册 V1.0》（<https://alientek.yuque.com/nfzuim/tsl6qb/gydyivunnpho2k3g）>  
> ② 《Buildroot用户手册中文版(正点原子翻译)\_V1.0.pdf》（官方手册全译，约 400 页）  
> **状态**：✅ 已连 Ubuntu(192.168.1.103) 实测 SDK 内 buildroot 结构；本文所有"实测"标注均来自该次核查。**尚未做任何 buildroot 编译实操，操作步骤见第 8 节。**

---

## 1. Buildroot 是什么（两份材料的核心思想）

**一句话**：Buildroot 是一个用交叉编译自动化构建完整嵌入式 Linux 系统的工具——能生成**交叉编译工具链、rootfs、内核镜像、bootloader**，四者可任意组合（只用它编 rootfs、用现成工具链，也完全可以）。

### 1.1 原版 Buildroot vs 瑞芯微 SDK 的关系（语雀第 1 章重点）

|      | 原版 Buildroot                 | 瑞芯微 SDK 里的 Buildroot                             |
| ---- | ---------------------------- | ------------------------------------------------ |
| 本质   | 纯 rootfs/工具链构建系统             | 基于官方某版本二次开发，把 kernel/uboot 构建也集成进来               |
| 构建入口 | `make menuconfig` + `make`   | **顶层用 `./build.sh`**（SDK 脚本分发），buildroot 原生命令仍可用 |
| 定制方式 | configs/ + board/ + package/ | 同原版，外加 device/、fs-overlay 等板级适配                  |
| 使用原则 | 看官方手册                        | **优先按 SDK 手册构建；想深入理解才钻 buildroot 原生指令**          |

**心智模型**：`./build.sh` 是"总指挥"，它内部最终调用 buildroot 的 make 体系。学会 buildroot 原生命令，才能看懂 `./build.sh` 每一步在干什么。

### 1.2 它解决什么问题

没有 buildroot 时，编一个 rootfs 要：手工交叉编译几十上百个开源库 → 解决依赖关系 → 处理编译选项 → 拼目录结构。buildroot 把这一切声明式化：**菜单里勾选要什么，`make` 一条命令出镜像**。交叉编译工具链本身也可以由它生成（我们的 SDK 用的是现成的 buildroot 工具链 `/opt/atk-dlrv1126b-toolchain`，就是 buildroot 构建产物之一）。

---

## 2. 你环境里的实际 Buildroot（2026-11-28 实测）

位置：`~/atk_dlrv1126b_linux6.1_sdk/buildroot/`

| 事实        | 实测结果                                                                                                                                 |
| --------- | ------------------------------------------------------------------------------------------------------------------------------------ |
| defconfig | `configs/` 下 3 个：`alientek_rv1126b_defconfig`（标准版）、`alientek_rv1126b_ipc_defconfig`（IPC版）、`alientek_rv1126b_recovery_defconfig`（恢复版） |
| 输出目录      | `output/alientek_rv1126b/`（含 build/host/staging/target/images/Makefile），另有 `_recovery` 输出和 `latest`/`recovery_latest` 软链             |
| 产物        | `images/`：rootfs.ext4、rootfs.squashfs、rootfs.tar、rootfs.cpio(.gz)                                                                    |
| 下载缓存      | `dl/` 共 **1.3G**（acl、alsa-lib、lvgl-8.4.0 等几百个包的源码压缩包）                                                                                |
| 规模        | `package/` 下 **2914 个**软件包目录                                                                                                         |
| 版本        | 顶层 Makefile 被瑞芯微改造未标版本号；按包版本特征（bash 5.2.15、alsa-lib 1.2.11）对应 **2024.02 前后的新版**（语雀手册写 2022.11 时已过时，别按它对版本）                           |
| board 定制  | `board/alientek/atk-dlrv1126b/fs-overlay/`（etc/init.d 下 S10lv_demo、S50systemui——**就是 LVGL 路径 B 用的那个 fs-overlay**）                    |
| 现状        | **已完整编译过**（output/ 齐全），所以你的板子 rootfs 就是它产的                                                                                           |

**一句话总结现状**：你不需要"从零搭环境"，已经有一套编好的 buildroot。学习目标是**看懂它 + 会安全地改它**。

---

## 3. output/ 目录结构逐个讲透（官方手册第 4 章，必须吃透）

```
output/alientek_rv1126b/
├── images/   ← ★ 烧到板子上的东西（rootfs.ext4 等），唯一"交付物"
├── build/    ← 每个组件一个子目录（alsa-lib-1.2.11/、busybox-1.36.1/…）
│                内含 .stamp_<step> 文件，记录该包构建到了哪一步
├── host/     ← 宿主机工具 + 目标工具链的 sysroot
├── staging/  → host/ 内 sysroot 的软链（向后兼容保留）
└── target/   ← "几乎完整"的 rootfs（⚠️ 不能直接烧！）
```

**三个最容易误解的点**：

1. **target/ 不能直接用**：buildroot 不以 root 运行，所以 target/ 里**没有 /dev 设备文件、没有正确的 setuid 权限**。要烧 rootfs 只能用 images/ 下的镜像。想 NFS 启动就解压 images/rootfs.tar。
2. **staging = sysroot**：所有选中包的**头文件和库**都装在这里（含开发文件、未 strip）。这就是为什么交叉编译 LVGL 例程时 sysroot 里能找到 `liblvgl.so` 和 `lvgl/` 头文件——它们是 buildroot 装进 sysroot 的。**staging 是编 App 的，target 是跑 App 的。**
3. **build/ 的 stamp 机制**：每个包目录里的 `.stamp_configured`、`.stamp_built` 等文件记录构建进度。`make <pkg>-rebuild` 等命令本质就是删特定 stamp 强制重跑某步——理解这个，第 5 节的命令全通了。

---

## 4. 核心命令表（日常 90% 的操作）

在 **`~/atk_dlrv1126b_linux6.1_sdk/buildroot/`** 目录下执行：

| 命令                                   | 作用                                      | 什么时候用                         |
| ------------------------------------ | --------------------------------------- | ----------------------------- |
| `make alientek_rv1126b_defconfig`    | 载入板级默认配置 → 生成 .config                   | .config 丢失/想从出厂配置重来时          |
| `make menuconfig`                    | 图形菜单改配置（与内核 menuconfig 同款操作：`/`搜索、空格切换） | 增删软件包、改选项                     |
| `make`                               | 按 .config 增量构建，产出镜像到 images/            | 改完配置后                         |
| `make <pkg>-rebuild`                 | 只重跑某包的编译+安装（增量）                         | 改了包子选项后快速重编                   |
| `make <pkg>-reconfigure`             | 从配置步骤重跑某包                               | 改了包的配置参数                      |
| `make <pkg>-dirclean`                | **删除**某包的 build 目录（彻底重来）                | 编译失败排查、改了包 Makefile           |
| `make source`                        | 只下载所有源码到 dl/，不编译                        | 离线构建前、网络好时先囤包                 |
| `make clean`                         | 删全部构建产物（保留 .config）                     | 换架构/换工具链配置后                   |
| `make distclean`                     | clean + 连 .config 一起删                   | 彻底重置                          |
| `make help` / `make list-defconfigs` | 查目标 / 列所有板级配置                           | 忘记命令时                         |
| `make V=1`                           | 显示详细命令行                                 | 排查编译错误                        |
| `./build.sh rootfs`（SDK 顶层）          | 瑞芯微封装的 rootfs 构建入口                      | 正式出镜像走这个（内部即调 buildroot make） |

**注意**：buildroot 原生 `make` **不要加 -jN**（官方设计单线程顶层调度，内部各包已并行）；不要用 root 跑（会污染权限）。

---

## 5. 何时需要完全重建（官方手册 8.2，最值钱的经验法则）

Buildroot **不自动追踪配置变化的影响**，责任在你。判断表：

| 改了什么                                              | 需要的动作                                                                                  |
| ------------------------------------------------- | -------------------------------------------------------------------------------------- |
| 架构/工具链配置（编译器版本、C 库）                               | **完全重建**（make clean && make）                                                           |
| **新增**软件包                                         | 不用全量——buildroot 会编新包；**但**若新包给已编好的包提供可选能力（如后加 openssl 给 ctorrent），相关旧包要手动 rebuild      |
| **删除**软件包                                         | 文件不会被移除，要**完全重建**才真正删掉（可不急，等下次全量）                                                      |
| 改包的**子选项**                                        | 只 `make <pkg>-rebuild` 通常够                                                             |
| 改 **rootfs overlay / post-build / post-image 脚本** | 直接 `make` 即生效（**每次 make 都重新应用**——这就是 LVGL 路径 B 里 fs-overlay 改完 build.sh rootfs 就生效的原因） |
| 改 skeleton（根文件系统框架）                               | 完全重建                                                                                   |
| 拿不准                                               | **完全重建**（慢，但可靠）                                                                        |

**为什么删包要全量**：buildroot 不记录"哪个文件是哪个包装的"，无法反向卸载。

---

## 6. Ubuntu 环境要求（语雀第 3 章 + 官方手册第 2 章）

**必装工具**（一次性）：

```bash
sudo apt install which sed make binutils build-essential gcc g++ bash patch \
  gzip bzip2 perl tar cpio unzip rsync file bc findutils wget python3 libncurses-dev
```

- `make` ≥ 3.81、gcc/g++ ≥ 4.8
- **你的虚拟机已满足**（SDK 编译过 = 环境已验证），此步仅在新机器需要
- 语雀 3.1/3.2 的换源建议：Ubuntu 用国内源（阿里云/清华）加速 apt；buildroot 自身下载源码走 `dl/` 缓存机制，见第 7 节
- ⚠️ **全程普通用户运行**，不要 sudo make

---

## 7. 常见问题对策（语雀第 5 章 + 官方手册第 10 章）

> 语雀本章正文在网页里是截图抓不到文字，下表按官方手册 + 通用实践重建，语义与语雀目录对应。

| 问题                                               | 原因                                         | 对策                                                                                                                           |
| ------------------------------------------------ | ------------------------------------------ | ---------------------------------------------------------------------------------------------------------------------------- |
| **① 报错找不到配置**（`make menuconfig` 后直接 `make` 产物不对） | 忘了先 `make alientek_rv1126b_defconfig` 载入配置 | 养成顺序：defconfig → menuconfig → make                                                                                           |
| **② 新增/删除包后行为不对**                                | 见第 5 节经验法则                                 | 新增→直接 make（必要时 rebuild 依赖方）；删除→计划一次全量                                                                                        |
| **③ 想单独重建一个包**                                   | —                                          | `make <pkg>-dirclean && make <pkg>`（彻底）或 `make <pkg>-rebuild`（增量）；**改完记得 `make` 重出 rootfs 镜像**——单包命令不会自动重打镜像                 |
| **④ 编译时下载失败**                                    | 官方源被墙/超时                                   | 三个办法：a) 重跑 make 续传（dl/ 有断点缓存）；b) 手动下载放 `dl/<pkg名>/` 下（文件名按 build/ 对应包 Makefile 里 `FOO_SOURCE`）；c) menuconfig 里该包如有镜像列表，选国内镜像 |
| **⑤ 某包编译源码失败**                                   | 补丁/版本/依赖问题                                 | `make <pkg>-dirclean` 后重试；不行就 `make V=1 <pkg>` 看详细命令定位；再不行进 build/<pkg>/ 手动复现                                                |
| **⑥ Qt/OpenCV 等大包失败**                            | 内存/磁盘不足居多                                  | 检查 `free -g`、`df -h`；虚拟机内存建议 ≥8G；失败后 dirclean 重来                                                                             |
| target 上找不到 gcc（官方 10.2）                         | **设计如此**——buildroot 默认不给目标板装编译器            | 要在板上编译需勾选对应选项（一般不这么做，交叉编译才对）                                                                                                 |

---

## 8. 怎么操作：两条学习路线（待执行）


### 路线 A（推荐）：在现有 SDK 里"看懂 + 轻动手"【保姆级分批版】

**总原则**：

- 所有命令都在 **HOST（Ubuntu 虚拟机）** 终端敲，板子全程不用碰；
- 每批做完**停下来，把输出贴给 AI 验证**，确认后再进下一批；
- 前 3 批零风险（只读），批 4 才第一次改配置，批 5~8 学增量构建和回滚；
- 开始前建议 `conda deactivate` 留个干净终端（不是必须，但避免干扰）。

---

#### 批 1：认识家底（只读，5 分钟）

**目的**：搞清楚"你的 buildroot 已经有什么"，后面所有命令都在这个目录下敲。

```bash
# HOST（Ubuntu）
cd ~/atk_dlrv1126b_linux6.1_sdk/buildroot
pwd                        # 确认位置：/home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot
ls                         # 应看到：board/ configs/ dl/ output/ package/ Makefile 等
```

逐条看家底（每条都只读，随便跑）：

```bash
# ① 产物目录——"编出来的东西长什么样"
ls -l output/alientek_rv1126b/images/
```

**预期**：`rootfs.ext2 / rootfs.ext4 / rootfs.squashfs / rootfs.tar / rootfs.cpio(.gz)`（2026-11-28 实测）。**含义**：这就是你板子 rootfs 的四种打包格式，烧写用的就是这里的文件。

```bash
# ② build 目录——"每个软件包一个文件夹"
ls output/alientek_rv1126b/build/ | head -20
ls output/alientek_rv1126b/build/ | wc -l
```

**预期**：能看到 `alsa-lib-1.2.11/`、`bash-5.2.15/` 之类"包名-版本号"目录，总数上百。**含义**：buildroot 把每个包解压、编译、安装都在各自目录里完成。

```bash
# ③ target 目录——"将要变成 rootfs 的那个目录"
ls output/alientek_rv1126b/target/ | head -15
ls output/alientek_rv1126b/target/usr/bin/ | head -10
```

**预期**：`bin/ etc/ usr/ lib/ ...`——和你 SSH 登进板子看到的目录结构几乎一样！`usr/bin` 里能看到 `lv_demo`、`alsa*` 等。**含义**：呼应笔记第 3 节——target 就是 rootfs 的"原材料"。

```bash
# ④ 下载缓存
du -sh dl/
ls dl/ | head -10
```

**预期**：约 1.3G，几百个目录（acl、alsa-lib、lvgl…）。**含义**：每个目录存一个包的源码压缩包，下载失败的排障就靠它（笔记第 7 节问题④）。

```bash
# ⑤ make 能干什么
make help | head -30
```

**预期**：一屏目标列表（clean、menuconfig、source、<pkg>-rebuild 等）。**含义**：第 4 节命令表的"活字典"，忘了命令就查它。

**✅ 批 1 验收**：5 条全部有输出、无报错即可，输出截图/粘贴发给 AI 登记进度。

---

#### 批 2：第一次进 menuconfig（只逛不改，10 分钟）

**目的**：认识 buildroot 的"控制面板"。它和内核 menuconfig 是**同一套工具**，你第 2 章学过的按键直接复用。

```bash
# HOST，还在 buildroot 目录下：
make menuconfig
```

**预期**：几秒到一分钟的等待（第一次跑会先编译 ncurses 等宿主工具，屏幕滚一堆编译信息，属正常），然后弹出蓝色菜单界面。

**菜单分区逛法**（方向键移动，回车进入，Esc 返回上级）：

| 分区                    | 是什么                     | 进去看什么                                                                       |
| --------------------- | ----------------------- | --------------------------------------------------------------------------- |
| Target options        | 目标架构（ARM64 等）           | 扫一眼，别改                                                                      |
| Build options         | 构建行为（并行数、下载镜像站）         | 扫一眼，别改                                                                      |
| **Toolchain**         | 交叉编译器配置                 | 进去看到 "External toolchain" 等选项——这就是 `/opt/atk-dlrv1126b-toolchain` 的来历，看懂即退出 |
| **Target packages**   | ★ 要装进 rootfs 的软件包，按功能分类 | 本批重点                                                                        |
| **Filesystem images** | 生成哪些 rootfs 格式          | 印证批 1 ①：ext4/squashfs 等就是这里勾出来的                                             |

**用 `/` 搜索直达**（第 2 章学的技巧）：

1. 按 `/`，输入 `LVGL` 回车
2. 搜索结果显示 `Symbol: BR2_PACKAGE_LVGL [=y]` 和位置路径——`[=y]` 表示**当前已启用**（出厂 rootfs 带 LVGL 的原因）
3. 按结果里的数字键跳过去看一眼，Esc 退出搜索

**退出（关键动作）**：按 `Esc Esc`（或方向键移到底部 `< Exit >` 回车）。**如果弹出 "Do you wish to save your new configuration?" 询问框，说明你不小心改了东西——选 `< No >` 不保存**；正常逛完没改过任何选项，不会弹这个框。

```bash
# 回到终端后确认配置没被改动：
grep -c '=' .config        # 记下这个数字（例如 4800），批 3 会对比
```

**✅ 批 2 验收**：能说出 menuconfig 四大分区各是干什么的；`.config` 行数和退出前没变化。

---

#### 批 3：第一次真实改动——给 rootfs 加一个 htop（15 分钟）

**目的**：完整走一遍"勾选新包 → 确认进 .config → 增量编译 → 产物刷新"的标准流程。这是 buildroot 日常开发的核心动作。

**htop 是什么**：终端里的任务管理器（类似 Windows 任务管理器），轻量、编译快，加进 rootfs 没有任何风险。

**① 进菜单勾选**：=

```bash
# HOST，buildroot 目录下：
make menuconfig
```

导航路线（两条任选）：

- **手动走**：`Target packages --->` → `System tools --->` → 找到 `htop` → 按空格切到 `[*]`
- **搜索直达**：`/` 输入 `HTOP` 回车 → 按数字键跳转 → 空格勾选

**注意**：如果 htop 显示 `{ }` 或 `< >` 且选不中（灰色），说明它有未满足的依赖（依赖某个库没勾）——搜索结果里 "Depends on" 一行会写缺什么。遇到就贴给 AI，换一个包（备选：Target packages → Miscellaneous → `file`）。

**② 保存并退出**：底部 `< Save >` 回车 → 保持默认文件名 `.config` 回车 → `< Exit >` 退出（这次询问保存选 `< Yes >`）。

**③ 确认改动落进 .config**：

```bash
grep 'HTOP' .config
# 预期：CONFIG_BR2_PACKAGE_HTOP=y
grep -c '=' .config        # 应比批 2 记的数字多 1~3 行
```

**④ 增量编译**（本批核心命令，就是那个孤零零的 `make`）：

```bash
make
```

**预期过程（全程 3~15 分钟）**：

1. 先下载 htop 源码到 `dl/htop/`（几秒）
2. 编译 host 工具（如有缺失依赖）
3. `>>> htop 3.x.x Downloading / Extracting / Patching / Configuring / Building / Installing`——buildroot 把每个包的每一步都打在屏幕上，这就是"包构建生命周期"的现场演示
4. 最后重新打包 rootfs：`Generating root filesystem image rootfs.ext4` 等几行
5. 无 ERROR 结束

**⑤ 验证三连**：

```bash
# a) 新包进了 target：
ls output/alientek_rv1126b/target/usr/bin/htop
# 预期：文件存在

# b) 新包进了 build（有独立目录和 stamp）：
ls output/alientek_rv1126b/build/ | grep htop
# 预期：htop-3.x.x/
ls output/alientek_rv1126b/build/htop-*/ | head
# 预期：能看到 .stamp_downloaded .stamp_configured .stamp_built 等文件——笔记第 3 节说的 stamp 机制实物

# c) rootfs 镜像刷新了：
ls -l --time-style=full-iso output/alientek_rv1126b/images/rootfs.ext4
# 预期：时间戳是刚才几分钟内
```

**✅ 批 3 验收**：`make` 无 ERROR 结束；三连验证全部符合预期。**如果 make 中途报错**：把最后 30 行输出贴给 AI，常见原因在笔记第 7 节（下载失败/依赖缺失），一般 `make` 重跑即可续传。

---

#### 批 4：验证"删包与加包不一样"（回滚，10 分钟）

**目的**：亲手验证笔记第 5 节最重要的经验法则——**加包是增量的，删包文件不会被移除**。

**① 取消勾选**：

```bash
make menuconfig
# 找到 htop（/ 搜 HTOP），按空格切回 [ ]（或直接按 N）
# Save → .config → Exit
grep 'HTOP' .config
# 预期：# CONFIG_BR2_PACKAGE_HTOP is not set
make
```

**预期**：make 很快结束（不编任何东西），重打 rootfs。

**② 关键观察——文件还在吗？**

```bash
ls output/alientek_rv1126b/target/usr/bin/htop
```

**预期**：**htop 文件还躺在那里！** 这就是官方手册说的：删除软件包后 buildroot 不会从 target 里移除它的文件，**只有完全重建才会真正删掉**。亲眼看到这一幕，第 5 节那张表你就永远记住了。

**③ 彻底删干净（正确姿势）**：

```bash
make htop-dirclean        # 删掉 build/htop-x.x/ 目录
ls output/alientek_rv1126b/build/ | grep htop
# 预期：无输出
```

注意：`dirclean` 只删 build 产物，target 里那个文件仍要等下次全量重建才消失——这正说明"buildroot 不追踪谁装了哪个文件"。

**④ 恢复原状**（推荐，让配置回到出厂状态）：

```bash
grep -c '=' .config       # 先记数
make menuconfig           # 确认 htop 已取消（批 4 ①已做）→ Exit 不改任何东西
# 配置此时已和出厂一致；如不确定可载入出厂模板重置：
# make alientek_rv1126b_defconfig
```

**✅ 批 4 验收**：亲眼确认"取消勾选 + make 后 target 里 htop 仍在"；说出为什么。

---

#### 批 5：单包三兄弟——rebuild / reconfigure / dirclean（15 分钟）

**目的**：掌握"改了一个包，只想重编它"的日常操作（不用全量重建）。

**前提**：批 4 已把 htop 取消。为了练习，先重新勾上：

```bash
make menuconfig           # 重新勾选 htop → Save → Exit
make                      # 重新编出 htop（这次几分钟内完成）
ls output/alientek_rv1126b/target/usr/bin/htop   # 确认在
```

**练习 1：rebuild（增量重编）**：

```bash
make htop-rebuild
# 预期：输出很短——只是重新 make + install，不重新下载/解压/配置
ls -l output/alientek_rv1126b/build/htop-*/.stamp_built
# 时间戳刷新了，而 .stamp_downloaded 没变——说明只有后半段重跑了
```

**练习 2：reconfigure（从配置步骤重跑）**：

```bash
make htop-reconfigure
# 预期：比 rebuild 多跑一步 configure（对应 .stamp_configured 刷新）
```

**练习 3：dirclean + 全量重装某包（彻底重来）**：

```bash
make htop-dirclean
ls output/alientek_rv1126b/build/ | grep htop    # 目录没了
make htop                 # 单独构建一个包（buildroot 支持直接 make <pkg>）
ls output/alientek_rv1126b/build/ | grep htop    # 目录回来了
```

**⚠️ 重要陷阱现场验证**：单包命令**不会自动重打 rootfs 镜像**——官方手册原话：

```bash
ls -l --time-style=full-iso output/alientek_rv1126b/images/rootfs.ext4
# 时间戳还停留在批 3 ——证明单包命令不重打镜像！
make                      # 补一条，重打 rootfs
ls -l --time-style=full-iso output/alientek_rv1126b/images/rootfs.ext4
# 现在刷新了
```

**记忆口诀**：**单包命令管 build，总 make 管镜像**；改完包要出烧写镜像，最后必须跑一次 `make`（或 SDK 层的 `./build.sh rootfs`）。

**✅ 批 5 验收**：能说清 rebuild/reconfigure/dirclean 各重跑哪一步；亲眼确认"单包后镜像没刷新、补 make 才刷新"。

---

#### 批 6：读懂 make 的输出（排障预习，10 分钟）

**目的**：make 屏幕刷过的信息其实结构固定，会读它 = 会定位 90% 的编译问题。

**故意触发一次失败**（安全可控，用环境变量干扰下载地址）：

```bash
make htop-dirclean
rm -f dl/htop/*           # 删掉缓存（dl 里半截文件排障也是这么清）
BR2_BACKUP_SITE="http://127.0.0.1/nowhere" make htop 2>&1 | tee /tmp/htop_fail.log
```

**预期**：Downloading 阶段报 `Connection refused` / `Unable to fetch`，最后 `make: *** [package/pkg-generic.mk:xxx: ...] Error 1` 结束。**这就是"下载失败"的标准长相**（笔记第 7 节问题④）。

**读日志三步法**（对任何编译错误通用）：

```bash
grep -n 'ERROR\|Error 1' /tmp/htop_fail.log | tail -5    # ① 找报错行号
grep -n 'htop.*Downloading\|htop.*Building' /tmp/htop_fail.log | tail -5   # ② 看死在哪一步（Download/Patch/Configure/Build/Install）
tail -30 /tmp/htop_fail.log                                # ③ 看最后的详细报错
```

**恢复现场**（这次失败是故意的，恢复方法也是日常排障方法）：

```bash
make htop-dirclean
make htop && make          # 正常网络下重新下载即恢复
ls output/alientek_rv1126b/target/usr/bin/htop   # 回到存在状态
```

**✅ 批 6 验收**：能说出包构建的五步生命周期（Download → Extract/Patch → Configure → Build → Install）和"报错先看死在哪一步"。

---

#### 批 7：source / list-defconfigs / V=1（工具箱补全，10 分钟）

```bash
# ① 离线囤包——把当前配置所有包的源码一次下齐：
make source
# 预期：刷一屏下载（大部分秒完成，因为 dl/ 已有缓存）；断网也能 make 了

# ② 看所有板级配置：
make list-defconfigs | grep alientek
# 预期：alientek_rv1126b_defconfig / _ipc_ / _recovery_ 三行（实测清单）

# ③ V=1 看真实命令行：
make htop-rebuild V=1 | head -40
# 预期：能看到完整 gcc 命令行、-I 指向 staging sysroot 等——理解"包怎么用 sysroot 编译"
```

**✅ 批 7 验收**：三条都跑通；说出 `make source` 的用途。

---

#### 批 8（收尾）：配置回滚到出厂状态 + 总结

**目的**：结束实验，环境回到出厂，不留隐患。

```bash
# HOST，buildroot 目录下：
make htop-dirclean 2>/dev/null         # 清掉练习残留（无害）
make alientek_rv1126b_defconfig        # 用出厂模板重置 .config（批 4 ④若做过这步则可跳过）
grep 'HTOP' .config                    # 预期：is not set
make                                   # 最后跑一次，恢复出厂 rootfs 镜像
ls -l output/alientek_rv1126b/images/rootfs.ext4   # 时间戳刷新即可
```

**⚠️ 边界说明（重要）**：

- 本路线改的只是 buildroot **构建输出**，**没有烧写过板子**——板上系统从头到尾没变；
- 如果想把带 htop 的 rootfs 真正烧到板子验证（改动设备状态的操作），说一声，AI 给烧写链路（buildroot 产物 → `./build.sh` 打包 → rockdev → 烧写）；
- 学习期间**不要**跑 `make clean` / `distclean`（会把整个 output 删掉重来，耗时数小时，也没必要）。

**✅ 路线 A 总验收（全部走完后应能回答）**：

1. images/ build/ host/ target/ 各放什么？target 为什么不能直接烧？
2. 加包和删包分别需要什么动作？
3. rebuild / reconfigure / dirclean 差别？改完包怎么让镜像刷新？
4. 包构建五步生命周期？下载失败去哪看、怎么恢复？

### 路线 B（进阶，可选）：官网原版 Buildroot + QEMU 体验

体会"原版 buildroot 10 分钟出一个能跑的 Linux"：

```bash
# 官网下载最新版（语雀第 2.2 节，注意手册写 2022.11 已过时，用最新版）
wget https://buildroot.org/downloads/buildroot-<最新版>.tar.gz
tar xf buildroot-*.tar.gz && cd buildroot-*/
make defconfig                     # 或 make qemu_x86_64_defconfig
make                               # 首次约 20~60 分钟，dl/ 会全新下载
# 产物在 output/images/，配 QEMU 直接启动（官方手册 13.1 有引导镜像说明）
```

价值：与瑞芯微 SDK 对照，分清"哪些是 buildroot 本质、哪些是 SDK 定制"。

---

## 9. 排障速查

| 现象                           | 排查顺序                                                         |
| ---------------------------- | ------------------------------------------------------------ |
| make 报某包下载失败                 | 看 dl/ 有没有半截文件 → 删掉半截 → 重跑 make（续传）→ 手动下载放 dl/                |
| make 报 missing/stale .config | `make alientek_rv1126b_defconfig` 重新载入                       |
| 改了 menuconfig 但产物没变          | 是不是只改了子选项没 rebuild？或改完没跑 `make` 重打镜像                         |
| rootfs 烧上后某文件没出现             | 检查 fs-overlay 路径、包是否真的 `<*>`（`grep` .config）、target/ 里有没有该文件 |
| 编译中途 OOM/卡死                  | `free -g` 看内存；加 swap；大包（Qt/OpenCV）单独 dirclean 重编             |

---

## 10. 与已学内容的呼应（知识网络）

| 已学                              | buildroot 视角                                                       |
| ------------------------------- | ------------------------------------------------------------------ |
| LVGL 路径 B 的 fs-overlay          | = buildroot 的 **rootfs overlay 机制**（每次 make 自动应用，官方 9.5 节）         |
| 交叉编译用 sysroot 找 liblvgl         | sysroot 就是 buildroot 的 **host/<...>/sysroot**（staging 软链），由选中的包装进去 |
| 驱动手册的内核 menuconfig              | buildroot 的 `make linux-menuconfig` 同款（SDK 里改内核走 kernel 目录）        |
| AI 例程工具链 /opt/atk-...-toolchain | buildroot 工具链产物之一（外部工具链被 SDK 复用）                                   |
| 板端 /etc/init.d/S10lv_demo       | 出厂 rootfs 由 buildroot 生成，S 脚本来自 **fs-overlay/etc/init.d/**         |

---

## 11. 待办清单

- [ ] 批 1~5 路线 A 逐批执行，输出贴给 AI 验证
- [ ] （可选）路线 B 官网原版 + QEMU
- [ ] 语雀手册第 3~5 章正文为截图，执行时**对照截图核对**本文重建的命令表（尤其第 7 节问题①②的原文描述）
- [ ] 深入开发需求出现时再读官方手册：9.2 定制保留在树外（BR2_EXTERNAL）、17 章添加新软件包

---

## 12. PDF 官方手册（400 页）分档阅读路线图【路线 A 学完后用】

> **原则：官方手册是工具书，不是教材**。26 章 + 附录，从头读到尾必弃坑。按"已掌握→跳过 / 用得到→精读 / 用到才读→备查"三档处理，读任何一章前先问"我要做什么项目需要它"。

### 第一档：可以跳过（路线 A 实操已覆盖或与你无关）

| 章 | 内容 | 为什么跳 |
|---|---|---|
| 1~5 | 入门/系统要求/获取/快速入门/社区 | 路线 A 批 1 已实操；社区/邮件列表用不上 |
| 8.5~8.13 | 目录树外构建/环境变量/绘图/并行构建 | 高级用法，无需求不读 |
| 15、21~23 | 编码风格/为 Buildroot 做贡献/发布工程 | 给官方上游贡献代码才用 |
| 26 | 从旧版本迁移 | 你不做 buildroot 上游迁移 |

### 第二档：精读（每章都对应你的真实项目）

| 章 | 内容 | 读它对应你哪个实战 | 优先级 |
|---|---|---|---|
| **6** | Buildroot 配置（6.1 交叉编译工具链 / 6.2 软件包 / 6.3 初始化系统） | 看懂 Toolchain 菜单里 `External toolchain` 是什么——你 SDK 用的就是外部工具链 `/opt/atk-dlrv1126b-toolchain`；init 系统决定 rootfs 里是 busybox init 还是 systemd | ★★★ |
| **9** | 特定项目的定制（9.1 推荐目录结构 / 9.2 BR2_EXTERNAL / 9.4 存配置 / **9.5 自定义 rootfs** / 9.6 用户帐户 / 9.8 补丁） | **最重要的一章**。9.5 = 你 LVGL 路径 B 用的 fs-overlay 机制；9.2 = 想把定制放 SDK 树外的标准做法；9.6 = 往板子加用户 | ★★★ |
| **10** | 常见问题和故障排除（target 上没编译器/没开发文件/包不可见/加快构建） | 排障理论补全：解释了很多"设计如此"的现象（为什么板上没有 gcc、为什么某些菜单项灰色） | ★★ |
| **14** | Buildroot 如何工作（五步流水线内部机制） | 批 3 看到的 Download/Extract/Configure/Build/Install 每步内部干了什么；读完批 5 的 stamp 机制就通透了 | ★★ |
| **7** | 其他组件的配置（busybox/linux/u-boot 的 menuconfig） | 改 rootfs 里 busybox 的行为（加 applet）走 `make busybox-menuconfig` | ★★ |

### 第三档：用到才读（备查，按项目触发）

| 章 | 内容 | 什么项目才需要 |
|---|---|---|
| **17** | 添加新软件包（17.1~17.5 入门 + 17.6/17.7 autotools/CMake 基础结构 + 17.8 Python） | **想把自研 RTSP 应用/程序打成 buildroot 包**（开机自启、随 rootfs 分发）时精读；CMake 型项目直接抄 17.7 模板 |
| **16** | 添加对特定硬件板的支持 | 做新板卡 bring-up |
| **18** | 软件包应用补丁 | 某个包必须改源码（补丁放 package/<pkg>/） |
| **19、20** | 下载基础结构、调试 Buildroot | 批 6 的下载失败排障想深入 |
| 24、25 | Makedev/Makeusers 语法 | 需要在 rootfs 里建特殊设备节点/批量用户 |
| 12、13 | 法律许可、引导生成镜像 | 出正式产品前；NFS 启动时看 13.1 |

### 推荐执行顺序

1. **现在就读**：第 6 章（1 小时）→ 第 9 章 9.1/9.2/9.5（1 小时）——正好解释批 2 菜单里的 Toolchain 和 LVGL 路径 B 的 fs-overlay
2. **下次改 rootfs 前**：第 7 章 + 第 10 章
3. **要打包自研应用时**：第 17 章 17.1~17.7（对着 17.7 CMake 模板抄一个 rtsp-app 包）
4. 其余章节：目录放这，需要时按上表定位，别通读

### 读法建议

- 每读完一章，在 buildroot 里做一件对应的小事验证（读 9.5 → 改一个 fs-overlay 文件重 make 看生效；读 17.7 → 给 htop 之类现成包的 .mk 文件对照着读）
- 手册命令都在 `make` 层（原版视角），你的 SDK 用 `./build.sh` 分发——遇到不一致按第 1.1 节原则：SDK 层优先，原生命令用于理解
- 译名对照：rootfs overlay = 根文件系统 overlay；staging = sysroot；package infrastructrue = 软件包基础结构

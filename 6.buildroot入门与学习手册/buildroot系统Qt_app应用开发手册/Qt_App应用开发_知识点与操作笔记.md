# Buildroot 系统 Qt_App 应用开发（知识点与操作笔记）

> **文档来源**：《【正点原子】基于Buildroot系统Qt_App应用开发 V1.3》
> <https://alientek.yuque.com/nfzuim/tsl6qb/cd6p3d9de6ma1byb>
> **版本/适配信息**：V1.3（2026-04-14 添加 Qt 版权说明；V1.0 初稿 2024-05-07；V1.1 适配 ATK-DLRK3506；V1.2 该板 UI 路径改为 `/userdata/`）。Qt 5.15，QML + C++ 混编，GPLv3 开源。手册示例多为 RK3568/RK3588；本笔记按 **ATK-DLRV1126B（aarch64）/ Buildroot 出厂系统 / UI 根目录 `/opt/ui`** 落地。

---

## 一、核心结论

1. **出厂 UI 是 QML + C++ 混编的开源 Qt 5.15 项目**，源码在 Gitee `dengzhimao/rk3568-rk3588-rk3562-systemui` 或网盘 `systemui.tar.gz`，GPLv3；闭源商用须动态链接并保留版权声明，或购买 Qt 商业授权。
2. **桌面是"配置驱动"的**：`systemui` 主界面（Server）读取板级 `xxx.cfg` 文件决定显示哪些 App（Client），通过 `Repcs` 通信接口点击启动；改 cfg 即可增删桌面图标，不必改 C++/QML 主程序。
3. **编译遵循标准 Qt 流水线**：先装交叉编译器 → 单个项目进含 `xx.pro` 的目录 → 用交叉编译器的 `qmake` 生成 Makefile → `make -j16` → 得到可执行文件；全部编译直接 `./build.sh all`。
4. **替换 App 就是替换文件**：主界面替换 `/opt/ui/systemui`，其他 App 替换 `/opt/ui/src/apps/` 下对应程序；图标 120×120 PNG 放 `/opt/ui/src/apps/../appicons`（即 `src/appicons/`）。**RK3506 的 UI 根目录是 `/userdata` 而非 `/opt/ui`**。
5. **启动顺序不能乱**：`/etc/init.d/S50systemui` 必须在 Weston（`/etc/init.d/S49weston`）之后；Qt UI 跑在 Weston 上，序号 50 > 49 保证依赖就绪。

---

## 二、知识点解析

### 2.1 systemui 主界面与 App 的 client/server 模型

- 主界面 `systemui` 是 **Server**，所有其他 App（fileview/music/player/...）都是 **Client**，二者通过源码中的 `Repcs` 通信接口交互。
- 点击桌面图标 → 主界面通过 IPC 通知对应 App 启动/切换；App 按约定协议与主界面通信，因此**改造 App 时不能破坏 main.qml 的交互框架**（见 2.4）。
- 这种模型的好处：App 可独立编译、独立替换；桌面布局由配置数据（cfg）决定，类似 Windows 的快捷方式清单。

### 2.2 cfg 驱动的桌面设计（类 Windows 风格）

以板级目录（如 `src/ATK-DLRK3588`，RV1126B 应在对应板级 cfg 目录）下的三个文件为准：

| 文件 | 作用 |
| ---- | ---- |
| `apk1.cfg` | 第一页中间的 App |
| `apk2.cfg` | 第二页的 App |
| `apk3.cfg` | 第一页底部的 App |

- 每行格式：**`图标 app名称 程序名`**，三个字段用空格隔开。
  - 第 1 列：图标文件名（对应 `src/appicons/` 下的 PNG）；
  - 第 2 列：桌面上显示的文字；
  - 第 3 列：`src/apps/` 下的可执行程序名。
- 目前设计两页；要更多页需自行改 systemui 源码。
- **隐藏 App 最简单的办法**：删掉对应那一行（手册示例：删除 `pcba` 那一行，重启后 pcba 图标消失）。`pcba` 是出厂硬件检测，手册特别提醒用户不要自行测试。

### 2.3 单项目 qmake → make 流水线

Qt 用 `xx.pro` 管理项目，**必须进入含 `xx.pro` 的目录**才能编译。流程：

```
装交叉编译器 → 进项目目录 → 交叉编译器的 qmake 生成 Makefile → make -j16 → 可执行文件
```

- `qmake` 必须是**交叉编译器的 qmake**（带 sysroot 与 aarch64 目标），用 Ubuntu 本机 qmake 编出来的是 x86 程序，板子跑不了。
- `-j16` 的 16 是并行编译线程数，加快编译；内存小的虚拟机可适当调小。
- 也可按《Qt 开发环境搭建参考手册》在 QtCreator 配 Kit 编译，但命令行路径最直观。
- 传文件到板子可用 scp/adb/samba/ftp 等任意方式，手册不展开。

### 2.4 添加自定义 App 的关键约束

- 从模板 `template` 复制出新项目：**只改项目名与 main.qml 中的名字标识**，`main.qml` 里与主界面的交互、动画逻辑**不要动**。
- 自己的界面内容应写在 **`AppMainBody.qml`** 中，这样才能保留 App 与主界面的通信效果。若完全脱离该 UI 框架，则可自行写独立程序。

### 2.5 /opt/ui 目录结构速查

```
/opt/ui                         ← RK3506 为 /userdata
├── systemui                    ← 系统主界面可执行文件
└── src
    ├── appicons/               ← App 图标（PNG）
    ├── apps/                   ← 各 App 可执行程序
    │   └── resource/           ← App 资源：歌曲/歌词/mp4/文本
    │       └── images/         ← photoview/相机图片
    ├── ATK-DLRK356X/           ← 356X 板 cfg 配置（可自定义显示哪些 App）
    ├── ATK-DLRK3588/           ← 3588 板 cfg 配置
    └── iphone/                 ← 界面背景图，可替换
```

- `resource` 是各 App 共用的资源目录：歌曲、歌词、mp4、文本等。

---

## 三、操作步骤

### 步骤 1：获取源码并全量编译

**目的**：在 Ubuntu（用户 `alientek`）拿到 Qt UI 源码并用交叉编译器一次性编译全部项目。
**预期结果**：各 App 目录下生成 aarch64 可执行文件，`ui/` 目录内出现可用程序。

```bash
# 1) 先安装交叉编译器（详见《交叉编译器安装与使用》笔记）
source /opt/atk-dlrv1126b-toolchain/environment-setup

# 2) 将网盘里的 systemui.tar.gz 拷到 Ubuntu 家目录并解压【补充：手册原文为截图，此处为标准写法】
cd ~
tar -xzf systemui.tar.gz        # 若拿到的是 systemui.tar.bz2 则用 tar -xjf
cd systemui

# 3) 一键编译全部项目（手册原文为界面截图，命令为标准写法）
./build.sh all                  # 【补充：手册原文为截图，此处为标准写法】
```

### 步骤 2：单项目编译（以 systemui 主界面为例）

**目的**：掌握 Qt 项目 `qmake → make` 的独立编译流程，便于只更新某个 App。
**预期结果**：当前目录生成 `systemui` 可执行文件（`file systemui` 显示 ARM aarch64）。

```bash
cd ~/systemui/systemui          # 进入含 systemui.pro 的目录

# 用交叉编译器的 qmake 生成 Makefile【补充：手册原文为截图，此处为标准写法】
/opt/atk-dlrv1126b-toolchain/bin/qmake

make -j16                       # -j16 加速编译
file systemui                   # 预期：ELF 64-bit, ARM aarch64
```

### 步骤 3：替换板端程序并重启 UI

**目的**：把编译产物送到板卡对应路径，让主界面或 App 更新生效。
**预期结果**：重启后桌面显示新界面/新 App。

```bash
# PC（Ubuntu）上传到板卡【补充：手册原文为截图，此处为标准写法】
scp systemui root@192.168.1.104:/opt/ui/

# 主界面替换 /opt/ui/systemui；其他 App 替换 /opt/ui/src/apps/ 下对应程序，例如：
# scp qttest root@192.168.1.104:/opt/ui/src/apps/

# 板端重启 UI（Weston 已运行时）
/etc/init.d/S50systemui restart
# 或整个系统：reboot
# 停止 UI：/etc/init.d/S50systemui stop
```

### 步骤 4：修改 cfg 隐藏/显示 App

**目的**：通过增删 cfg 行改变桌面图标，不改程序。
**预期结果**：重启 systemui 后，被删行的 App 不再显示；新增行正确显示。

```bash
# 板端：进入板级 cfg 目录（RV1126B 用实际存在的板级目录名）
cd /opt/ui/src/
ls                               # 确认板级 cfg 目录名（如 ATK-DLRK3588 之类）
vi ATK-DLRK3588/apk1.cfg
# 删除 pcba 那一行 → 保存 → /etc/init.d/S50systemui restart → pcba 图标消失

# 新增一行示例【补充：手册原文为截图，此处为标准写法】
#   qttest.png  app测试  qttest
# 三个字段空格分隔：图标 显示名称 可执行程序名
```

### 步骤 5：添加自定义 App（qttest 模板）

**目的**：基于 template 模板做出自己的 App 并显示在桌面。
**预期结果**：主界面第一页出现名为"app测试"的图标，点击能进入自己写的界面。

```bash
# 1) Ubuntu 下复制模板、改项目名
cd ~/systemui
cp -r template qttest
cd qttest
mv template.pro qttest.pro

# 2) 把 main.qml 里所有 template 替换为 qttest【补充：手册原文为截图，此处为标准写法】
sed -i 's/template/qttest/g' main.qml
# 注意：不要改 main.qml 的交互内容；自己的界面写在 AppMainBody.qml

# 3) 编译并上传
/opt/atk-dlrv1126b-toolchain/bin/qmake
make -j16
scp qttest root@192.168.1.104:/opt/ui/src/apps/

# 4) 板端放图标 + 加 cfg 行
#    准备一张 120x120 PNG 命名为 qttest.png【补充：手册原文为截图，此处为标准写法】
scp qttest.png root@192.168.1.104:/opt/ui/src/appicons/
# 在 apk1.cfg 增加一行：qttest.png  app测试  qttest
/etc/init.d/S50systemui restart
```

### 步骤 6：为自带 App 添加资源文件

**目的**：给 music/player/photoview 放入自己的媒体资源。
**预期结果**：相应 App 重启后能读到新歌曲/视频/图片。

```bash
# music：歌曲放 audio/；歌词 .lrc 与歌曲同名且为 UTF-8；
#        专辑封面 jpg 与歌曲同名放 artist/（程序也会从 mp3 内嵌封面生成）
scp song.mp3  root@192.168.1.104:/opt/ui/src/apps/resource/audio/
scp song.lrc  root@192.168.1.104:/opt/ui/src/apps/resource/artist/   # 路径按实际目录调整
scp song.jpg  root@192.168.1.104:/opt/ui/src/apps/resource/artist/

# player：视频放 movies/，封面 coverplan 由程序自动生成
scp demo.mp4  root@192.168.1.104:/opt/ui/src/apps/resource/movies/

# photoview：图片放 resource/images/（相机拍照也存这里）
scp photo.jpg root@192.168.1.104:/opt/ui/src/apps/resource/images/
```

---

## 四、坑点与注意事项

1. **必须用交叉编译器的 qmake**：本机 qmake 编出 x86 程序，板子无法运行；某些 App 必须用正点原子提供的交叉编译器才能编过，且不适配 Windows/Ubuntu 原生运行某些效果。
2. **先装编译器再编 Qt**：手册明确要求先按《交叉编译器安装与使用》装好工具链，否则 qmake/make 直接失败。
3. **路径差异**：RK3506 的 UI 在 `/userdata/`；**RV1126B 用 `/opt/ui/`**，照抄 RK3506 的路径会找不到文件。
4. **cfg 三列用空格分隔，字段要对得上**：图标文件必须真实存在于 `appicons/`，程序名必须是 `apps/` 下的可执行文件名；写错则图标空白或点击无反应。
5. **`main.qml` 不要动交互**：改名字之外的内容会破坏与 systemui 的 client/server 通信；自定义界面写在 `AppMainBody.qml`。
6. **`pcba` 不要自行测试**：出厂硬件检测由专业人员操作，用户乱点会得到错误结果。
7. **S50systemui 依赖 Weston**：先有 `S49weston` 再 `S50systemui`；若 Weston 没起来，Qt UI 启动失败/黑屏。
8. **歌词编码必须是 UTF-8**，且文件名与歌曲同名，否则 music 读不到歌词。
9. **Qt 版权**：Qt 5.15 为 LGPLv3/GPLv3；闭源商用需动态链接、保留原始版权声明，或购买商业授权。参考/转载 UI 源码要附带原作者信息。
10. **图标规格**：120×120 或其他正方形 PNG；非正方形可能显示变形。

---

## 五、与 RV1126B 实战关联

- **路径对齐**：RV1126B 出厂 Buildroot 的 UI 根目录是 `/opt/ui`（不是 RK3506 的 `/userdata`）；SDK 位于 `/home/alientek/atk_dlrv1126b_linux6.1_sdk`，fs-overlay 中已有 `S50systemui` 启动脚本。
- **启动顺序**：`S49weston`（Weston）→ `S50systemui`（Qt UI）。用户此前 LVGL 实验停过 systemui，若桌面消失可用 `/etc/init.d/S50systemui restart` 恢复；若 Weston 也被停了，先恢复 `S49weston`。
- **编译器一致性**：编译 Qt App 用的交叉编译器就是 `/opt/atk-dlrv1126b-toolchain/` 这一套（与编内核/驱动同一 Buildroot 工具链），这套一致性在用户 chrdevbase 驱动实验中已实证。
- **传文件链路**：Ubuntu 用户 `alientek` → 板卡 `root@192.168.1.104`，可用 scp；也可 adb/samba/ftp（参见互传文件手册）。
- **实战建议**：先只改 `apk1.cfg` 删一行验证 cfg 机制 → 再编译一个 template 副本上板验证添加流程 → 最后把摄像头采集/模型推理等自定义界面写进 `AppMainBody.qml`，复用现成的 client/server 框架。
- **与截屏笔记联动**：改完桌面后可用 `weston-screenshooter`（见《截屏工具使用》笔记）截整屏效果，拷回 PC 做验证/配图。

# 替换开机 LOGO 和背景图片 — 知识点与操作笔记

> 来源文档：[【正点原子】基于Buildroot系统替换开机LOGO和背景图片参考手册 V1.0](https://alientek.yuque.com/nfzuim/tsl6qb/fnp9vbqh7es5vn91)
>
> 版本/适配信息：V1.0 初稿 2025.04.10（正点原子 linux 团队）。适配正点原子 ATK-DLRV1126B，Buildroot 出厂系统 + Weston 桌面。
>
> 板子 IP 192.168.1.104（root/root）。

## 一、核心结论

1. **开机 LOGO 分两个阶段：U-Boot 阶段 + 内核阶段**，因此要替换两张图：`SDK/kernel/logo.bmp`（U-Boot 阶段）和 `SDK/kernel/logo_kernel.bmp`（内核阶段），替换前需先编译 SDK 源码出自己的内核。
2. **LOGO 默认居中显示**，尽量不要用全屏大图——图片越大加载越耗时，会拖慢启动观感。
3. **背景图（进 Weston 桌面后的壁纸）**：修改 `/etc/xdg/weston/weston.ini.d/02-desktop.ini`，替换为用户图片路径即可。
4. 背景图**尽量与屏幕分辨率同尺寸**，免得被 Weston 裁剪或缩放。
5. rk3506 NAND 核心板出厂系统只读，需先烧写可读写固件（RV1126B 出厂系统可读写，直接操作即可，但改 `weston.ini.d` 类系统配置的通用习惯仍是改完 `sync` 再重启）。

## 二、知识点解析

### 2.1 为什么有两个 LOGO（两阶段机制）

RK 平台启动链路是 U-Boot → 内核 → 用户空间（Weston 桌面）。显示链路在两个阶段由不同主体接管：

- **U-Boot 阶段**：U-Boot 直接把 logo.bmp 解码写入显示控制器的 framebuffer 并使能显示。此时内核还没跑，屏幕上是"第一张图"，作用是尽早点亮屏幕、给用户启动反馈。
- **内核阶段**：内核起来后接管显示，绘制 logo_kernel.bmp 作为内核 logo（RK 平台由内核显示驱动读取该图并绘制到 framebuffer）。随后内核继续启动，直到 Weston 桌面接管屏幕、显示壁纸。

两张图分别打进 U-Boot 分区镜像和内核/资源镜像，所以必须替换 `kernel/` 目录下这两张 bmp 并重新编译烧写。只换一张会出现"前半段新 logo、后半段旧 logo"的现象。

### 2.2 为什么 LOGO 是 bmp 而不是 png

- U-Boot 和内核早期显示阶段**资源精简**：bmp 是无压缩位图，解码逻辑极简单（读文件头 + 裸像素拷贝到 framebuffer），不需要 zlib/libpng 这类解码库；png 需要完整的解码库支持，会增大 U-Boot/内核体积。
- LOGO 居中显示、要求加载快，bmp "大文件但零解码开销"恰好匹配启动阶段的需求（这也是文档提示"图片越大加载越慢"的原因——bmp 越大从存储读取和搬运的像素数据越多）。
- RK 的 BMP 打包机制直接把 `logo.bmp`/`logo_kernel.bmp` 编进资源镜像，格式约定固定。

### 2.3 weston.ini.d 多文件合并机制

Weston 支持从 `weston.ini.d/` 目录加载附加配置，**按文件名排序依次合并覆盖**到主配置之后：

- `weston.ini`：主配置（核心段如 `[core]`、输出等，Qt 横屏笔记里改的 `transform` 就在这）。
- `weston.ini.d/02-desktop.ini`：编号 `02` 的桌面配置片段，专门放壁纸路径。文件名前缀数字决定合并顺序。

优点：壁纸这类"常改"配置独立成小文件，改壁纸不用碰主 weston.ini，降低写错主配置导致起不来的风险。这与 Qt 笔记中"weston.ini 写错单词系统起不来"的坑互为印证——把高频修改项隔离到 ini.d 片段里更安全。

### 2.4 背景图与分辨率的关系

Weston 桌面壁纸按文件尺寸处理，不做自适应布局：尺寸小于屏幕会被平铺/缩放，大于屏幕则裁剪。所以背景图**按 MIPI 屏物理分辨率出图**（正点原子 MIPI 屏为竖屏，注意图的宽高方向）最稳。

## 三、操作步骤

### 3.1 替换开机 LOGO（1.1 节）

```bash
# 目的：准备两张 LOGO 图，格式 bmp、尺寸不超过屏（居中显示）
# 预期结果：得到 logo.bmp 和 logo_kernel.bmp 两张替换图
# 建议用制图工具导出 24 位 bmp（与原图格式一致）
ls your_logo.bmp
```

```bash
# 目的：替换 SDK 下的两张 LOGO 图（在 Ubuntu 开发机 SDK 源码目录操作）
# 预期结果：kernel/ 目录下两张图被覆盖
cd <SDK>
cp /path/to/your_logo.bmp kernel/logo.bmp
cp /path/to/your_logo.bmp kernel/logo_kernel.bmp
# 也可两张用不同图：U-Boot 阶段一张、内核阶段一张
```

```bash
# 目的：编译 SDK 出自己的内核（LOGO 编进镜像，必须重编译）
# 预期结果：编译成功，生成新的 boot 等镜像
./build.sh kernel    # 只编内核；首次或改动大时用 ./build.sh all 全量编译
```

```bash
# 目的：烧写镜像到板子
# 预期结果：板子开机先显示 U-Boot LOGO，再显示内核 LOGO，均为新图
# 用 RKDevTool/升级固件工具烧写生成的 boot 镜像（改动 LOGO 一般只需烧 boot 相关分区）
```

### 3.2 替换开机背景图片（1.2 节）

```bash
# 目的：把自制壁纸传到板子
# 预期结果：板子出现用户壁纸文件
scp my_wallpaper.png root@192.168.1.104:/root/
# 密码：root
```

```bash
# 目的：修改 Weston 桌面壁纸配置
# 预期结果：02-desktop.ini 中图片路径指向用户壁纸
ssh root@192.168.1.104
vi /etc/xdg/weston/weston.ini.d/02-desktop.ini
```

【补充：手册原文为截图，此处为标准写法】将该文件里的壁纸路径改为用户图片路径：

```ini
[background-image]
path=/root/my_wallpaper.png
# 键名/段名以板上原文件内容为准：
# 先 cat 原文件，只替换其中的图片路径字段，保留其余格式
```

```bash
# 目的：确保写入落盘并重启验证
# 预期结果：重启进入 Weston 桌面后壁纸已替换
sync
reboot
```

注意：图片尽量与屏幕分辨率一样大，免得被裁剪和缩放。

## 四、坑点与注意事项

1. **必须替换两张图**：只换 logo.bmp 不换 logo_kernel.bmp，内核阶段仍显示旧 LOGO。
2. **替换前先编译过 SDK**：文档明确"用户先编译 SDK 源码，编译出自己的内核"，没有编过 SDK 直接改 kernel/ 目录的图不会生效。
3. **LOGO 默认居中显示，不要用全屏大图**：越大加载越耗时，启动观感变差；建议尺寸小于屏、居中留边。
4. **bmp 格式位深与原图保持一致**（常见 24 位），避免 U-Boot/内核解码异常。
5. **背景图分辨率与屏幕一致**：否则被 Weston 裁剪或缩放；正点原子 MIPI 屏是竖屏，出图注意宽高方向。
6. **改 02-desktop.ini 只替换图片路径**，不要动文件其他内容；虽然 ini.d 片段比主 weston.ini 风险低，写坏路径壁纸会回退/空白。
7. **改完记得 `sync` 再 reboot**，防止文件未落盘（NAND/eMMC 场景尤其重要）。
8. NAND 核心板只读文件系统问题（rk3506）：先烧可读写固件；RV1126B 默认可读写，但如遇只读固件同理。
9. 烧写有风险：烧 boot 前确认镜像对应本板固件版本，烧错分区可能导致起不来。

## 五、与 RV1126B 实战关联

- ATK-DLRV1126B 启动链路：U-Boot LOGO（logo.bmp）→ 内核 LOGO（logo_kernel.bmp）→ Weston 桌面壁纸（02-desktop.ini），三层"面子"分别归属 U-Boot、内核、Weston 三个阶段，排查"哪一层没换掉"就按这个链路定位。
- `weston.ini.d/02-desktop.ini` 与 Qt 横屏笔记中的 `/etc/xdg/weston/weston.ini` 属同一套 Weston 配置体系：主 ini 管 rotation/transform，ini.d 片段管壁纸，二者合并生效，可组合出"横屏 + 自定义壁纸"的桌面。
- 开发机编译（`./build.sh kernel`）+ 板端 `ssh/scp`（192.168.1.104，root/root）的部署链路与 Qt/LVGL 笔记一致。
- 若同时做横屏（改 weston.ini transform）+ 换壁纸（02-desktop.ini），壁纸图片要按**横屏后的分辨率**出图，否则旋转后会错位/裁剪。

# ATK-DLRV1126B 嵌入式驱动开发手册 第10章 — Display子系统 操作笔记

> **来源**（正点原子语雀）：[第十章 Display子系统](https://alientek.yuque.com/nfzuim/tsl6qb/cm38ic4e0ev4cgvd)
> **整理日期**：2026-11-27　**标注**：【原文】=手册抓到的部分；【✅实测】=2026-11-27 板端/内核核对；【补充】=我的整理
> **⚠️ 内容完整性说明**：手册正文抓取只到"原理图分析"（MIPI DSI 电路截图段），**后续的设备树分析/测试部分未抓到**。实操与解析部分按本机内核实测补充并明确标注。
> **本章性质**：✅ 识别节点纯查看；⚠️ 真正的显示效果测试需接 MIPI 屏

---

## 0. 一句话看懂

显示子系统 = 从硬件（MIPI-DSI 接口 + 屏）到内核（DRM/KMS 驱动 + framebuffer）再到应用（Qt 直接写 `/dev/fb0`）的整套链路。本章认识板端的显示节点：`/dev/fb0`（帧缓冲）和 `/dev/dri/card0`（DRM），以及它们和第 5 章 PWM 背光的关联。

---

## 1. 显示子系统组成【原文速记】

| 组件 | 说明 |
|---|---|
| 显示驱动 | 直接控制显示硬件，依赖设备树描述 |
| 帧缓冲 Framebuffer | `/dev/fb0`，应用直接读写显存的经典接口 |
| DRM/KMS | 现代图形框架：Direct Rendering Manager + Kernel Mode Setting |
| GUI 库 | Qt/GTK/DirectFB 等，板端出厂 UI 用 Qt |
| 显示服务器 | X.Org/Wayland（嵌入式上通常不用，Qt 直写 fb） |

支持接口：HDMI、LVDS、MIPI-DSI、RGB——本板用 **MIPI-DSI（4 lane，RGB888）**。

---

## 2. 开发板显示资源【原文 + ✅实测】

### 2.1 硬件【原文】

底板 MIPI-DSI 接口接 5.5 寸 1080×1920 屏（设备树文件名 `rv1126b-alientek-mipi1080x1920.dts`）；核心板原理图（ATK-CLRV1126B V1.0.pdf 搜 dsi）可见 DSI 驱动电路。

### 2.2 板端显示节点【✅实测】

```bash
ls /dev/fb*                       # → /dev/fb0
cat /sys/class/graphics/fb0/virtual_size   # → 720,1280
ls /sys/class/graphics/           # → fb0
ls /dev/dri/                      # → card0  renderD128（还有 by-path）
```

【✅实测】没接屏时 fb0 和 DRM 节点也都在——**节点创建只依赖设备树 panel 节点存在（出厂 dts 已启用）**，不依赖屏幕物理插入。`virtual_size 720,1280` 是当前 fb 的虚拟分辨率（出厂 UI 参数；接屏后显示链路按 panel timing 走）。

### 2.3 设备树 panel 节点【✅实测（内核源码核对）】

`rv1126b-alientek-mipi1080x1920.dts` 关键内容：
```dts
backlight: backlight {
    compatible = "pwm-backlight";        /* ← 背光 = PWM！第 5 章的 pwmchip1 就是它 */
};
&dsi {
    dsi_panel: panel@0 {
        compatible = "simple-panel-dsi";
        backlight = <&backlight>;
        dsi,flags = <(MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_BURST ...)>;
        dsi,format = <MIPI_DSI_FMT_RGB888>;
        dsi,lanes  = <4>;                /* 4 条数据 lane */
        dsi0_timing0: timing0 { ... };   /* 屏的分辨率/时序 */
    };
};
```

---

## 3. 实验操作【补充 — 手册测试段未抓到】

### 3.1 查看节点（TARGET，现在就能做）【✅实测通过】

```bash
# TARGET
ls /dev/fb* /dev/dri/
cat /sys/class/graphics/fb0/virtual_size
cat /sys/class/graphics/fb0/bits_per_pixel 2>/dev/null
ls /sys/class/drm/ 2>/dev/null          # card0-* 各节点
```

### 3.2 显示效果测试（需接 MIPI 屏）

```bash
# TARGET（接屏后）
# 手册常用做法（内核 fb 测试标准套路，未抓到原文，供参考）：
cat /dev/urandom > /dev/fb0     # 向显存写随机数据 → 屏幕出雪花噪点
cat /dev/zero > /dev/fb0        # 全黑
# 测完重启出厂 UI：
/etc/init.d/S50systemui start
```

⚠️ 没接屏时这两条命令**不会报错但看不到效果**（写进的是 fb 显存）。别跳过 `S50systemui start`，否则 QT 界面不恢复。

---

## 4. 深度解析：fb0、DRM 与背光【对齐第 3 章规格】

### 4.1 `/dev/fb0` 是什么：应用直写显存

Framebuffer 是最古老的显示接口：内核把显存映射成一块连续缓冲区，`/dev/fb0` 就是它的字符设备。**应用 `write()`/mmap 写入的字节 = 屏幕上的像素**。布局由 `virtual_size`（720×1280）× `bits_per_pixel`（通常 32bpp=ARGB8888）决定。

出厂系统就是典型用法：Qt UI 渲染完成后直接把结果搬到 fb0 → 屏幕显示。没有 X11/Wayland 这一层，这就是"嵌入式 Qt 直写 fb"模式。

### 4.2 `/dev/dri/card0` 和 `renderD128`：新一代 DRM 接口

| 节点 | 角色 |
|---|---|
| `card0` | DRM 主节点：管理显示控制器（CRTC）、plane、connector、模式切换 |
| `renderD128` | 渲染节点：给 GPU（RV1126B 有 RGA/GPU）提交渲染任务用 |

RV1126B 的 Rockchip 显示驱动同时注册了 fb（兼容老应用）和 DRM（现代接口）两套。**Qt 侧走 fb，视频/图形加速侧走 DRM+RGA**——这是 Rockchip 平台的常见分工。

### 4.3 跨章关联：背光就是第 5 章的 PWM

dts 里 `backlight { compatible = "pwm-backlight"; }` + panel 的 `backlight = <&backlight>`：
- `pwm-backlight` 驱动用一路 PWM 调节屏背光亮度（亮度级表也写在节点里）
- **第 5 章实测警告"别动 pwmchip1（MIPI 背光）"的根源就在这**：改了那路 PWM 的 period/duty，屏幕亮度立刻变化甚至黑屏
- 顺便回答第 6 章的遗留：屏背光（PWM）和 work LED（GPIO）是两套控制方式，分别对应第 5、6 章两个子系统

### 4.4 `simple-panel-dsi` 节点逐字段拆

| 字段 | 含义 |
|---|---|
| `compatible = "simple-panel-dsi"` | 匹配 `drivers/gpu/drm/panel/panel-simple.c` 的 DSI 变体 |
| `dsi,lanes = <4>` | 4 条 MIPI 数据 lane（每 lane 按协议分时传 RGB 像素） |
| `dsi,format = RGB888` | 每像素 24bit，无压缩 |
| `MIPI_DSI_MODE_VIDEO_BURST` | Burst 模式：像素打包成突发传输，带宽利用率高 |
| `timing0` | 行/场同步+前后沿时序——屏 datasheet 的参数原样抄进 dts |

### 4.5 心智模型一句话

> 显示链路 = 应用（Qt）→ /dev/fb0 → DRM/CRTC → MIPI-DSI 4lane → 屏；亮度由 pwm-backlight（第5章 PWM）管。节点在 ≠ 屏亮了，屏的物理时序全靠 dts 里的 panel timing。

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| `/dev/fb0` + `/dev/dri/card0` 存在 | 都在 | ✅ 实测 |
| fb0 virtual_size | 720,1280 | ✅ 实测 |
| dts panel 节点（4lane/RGB888/pwm-backlight） | 源码核对一致 | ✅ 实测 |
| 接屏后 urandom 雪花测试 | 屏幕噪点 | ⏳ 待接屏 |

## 6. 已知注意点【补充】

- **手册测试段未抓到**：3.2 的命令是内核 fb 标准测试套路，拿到原文后回填核对
- **没接屏也看得到节点**：节点存在只说明驱动+dts 就绪，不代表显示正常
- **别在接屏测试后忘记恢复 UI**：`/etc/init.d/S50systemui start`
- **pwm-backlight 与第 5 章强关联**：背光那路 PWM 别乱改

## 7. 待办清单

- [ ] 板端查看 fb0/dri 节点（现在就能做）
- [ ] 接 MIPI 屏做雪花测试，贴结果回填
- [ ] （可选）拿到手册原文回填 3.2 节

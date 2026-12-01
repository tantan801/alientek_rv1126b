# Qt 横屏显示设置 — 知识点与操作笔记

> 来源文档：[【正点原子】基于Buildroot系统Qt横屏显示设置 V1.2](https://alientek.yuque.com/nfzuim/tsl6qb/xbtoh26654ndszt5)
>
> 版本/适配信息：V1.0 初稿 2024.05.10；V1.1 适配 ATK-DLRK3506（2025.04.10）；V1.2 新增 1.2、1.3、1.4、1.5 小节（2025.12.09）。适配正点原子 ATK-DLRV1126B，Buildroot 出厂系统 + Weston 桌面。
>
> 平台要点：**RV1126B 无 GPU**，所有屏幕旋转均由 CPU 完成；正点原子 MIPI 屏为竖屏（name=DSI-1）。板子 IP 192.168.1.104（root/root）。

## 一、核心结论

1. **Weston 旋转**：修改 `/etc/xdg/weston/weston.ini`，在 `[output]` 段添加 `transform=90`（可 90/180/270），`name=DSI-1` 对应 MIPI 屏；没有 `[output]` 段要自己加；单词写错系统起不来；重启生效。
2. **无 GPU 平台旋转 Weston 会带来性能下降**（RV1126B/RK3506 旋转靠 CPU），播放视频、频繁刷新界面的应用尤其明显。
3. **QWidget 代码层旋转**（QGraphicsView/旋转坐标系经典方法）：实测对 CPU 性能影响不大或略微下降（摄像头数据对比旋转 180 度测试，保证刷新区域相同）。
4. **QML rotation 属性旋转**：无 GPU 平台总体比 Weston 旋转 90 度好，但频繁刷新界面（如摄像头图像）性能大幅下降；建议摄像头图像用 RGA 加速旋转，静态控件用 rotation。
5. **Linuxfb 插件旋转**：显示有撕裂，但旋转后 CPU 无性能下降；需先禁用 Weston 和出厂 UI；触摸旋转可用 QT_QPA_GENERIC_PLUGINS（实测对不准）或改设备树 gt9xx 节点（推荐后者）。
6. **Weston 虽支持 RGA 加速，但实测加速效果不如 CPU**；正点原子 MIPI 屏不能改寄存器变横屏。

## 二、知识点解析

### 2.1 三层旋转位置模型

竖屏转横屏，"旋转"这件事可以放在显示链路的三个不同位置，各自代价不同：

| 旋转位置 | 典型手段 | 代价 |
| --- | --- | --- |
| 显示控制器层（硬件） | 改屏寄存器扫描方向 | 最理想，但正点原子 MIPI 屏不支持改寄存器 |
| Weston 合成层 | weston.ini `transform=90` | Weston 在合成每一帧时做像素搬运；无 GPU 时每个像素旋转都是 CPU 搬运，所有经过 Weston 的内容（含出厂 UI、Qt app）都要付出这个代价，视频/频繁刷新场景下降明显 |
| 应用绘制层 | QWidget 坐标系旋转、QML rotation、Linuxfb 插件 rotation | 代价被限制在本应用内部，不影响系统其他进程 |

**关键理解：RV1126B 没有 GPU，`transform=90` 这类"声明式旋转"最终仍是 CPU 逐像素搬运。** 旋转的位置越靠近应用层，受影响的面就越小，越容易控制性能。

### 2.2 QWidget 旋转原理（1.2 节）

经典方法：在窗口里放一个 QGraphicsView / 或对绘制内容施加旋转变换（`QTransform::rotate()`），把整个界面内容绕中心旋转 90/180/270 度后绘制。本质上只是绘制时的坐标变换矩阵，Qt 自己在软件渲染时处理，无需 GPU。

性能测试方法论（文档实验，RV1126B 平台）：
- 对比"不旋转"与"旋转 180 度"两种情况读取摄像头数据显示的性能。
- **为什么用 180 度而不是 90 度**：摄像头图像旋转 180 度只是倒置方向、不超出屏幕；旋转 90 度图像会超出屏幕，刷新区域改变，变量不唯一无法对比。必须保证频繁刷新的区域相同，才能公平对比 CPU 占用。
- 结论：该方法对 CPU 性能影响不大，或程序性能略微下降。

### 2.3 QML 旋转原理（1.3 节）

QML 元素有内置 `rotation` 属性（绕 transformOrigin 旋转），同样属于应用绘制层。无 GPU 平台上 Qt Quick 是软件渲染，但只旋转本应用的场景树，总体比让 Weston 全局旋转 90 度要好。

注意：频繁刷新的界面（如摄像头预览逐帧刷新）下，rotation 会让每帧都重新做旋转变换，性能大幅下降。**优化思路：动态/高频内容（摄像头图像）先用 RGA 硬件加速旋转成横屏数据再送显，静态控件（按钮、标签）才用 rotation 属性旋转。**

### 2.4 Linuxfb 插件旋转原理（1.4 节）

- `QT_QPA_PLATFORM=linuxfb:rotation=90`：Qt 不再跑在 Weston 之下（wayland 插件），而是直接写 framebuffer，由 Qt 的 linuxfb 后端在 blit（位块搬运）阶段完成旋转。
- 优点：blit 旋转通常合并进正常的像素搬运流程，**旋转后 CPU 无额外性能下降**。
- 缺点：绕过了 Weston 合成器，缺少垂直同步/双缓冲保护，**显示可能有撕裂**。
- 前提：必须先停掉 Weston 和出厂 UI，否则抢不到 framebuffer。

### 2.5 触摸旋转原理

显示旋转后触摸坐标系没变，就会"点哪儿都不对"。两种解法：

1. **应用层**：`QT_QPA_GENERIC_PLUGINS` 方式加载带旋转参数的触摸插件（`evdevtouch:...` 参数形式）。文档作者经验：**不好用，界面可能存在对不准的情况**，需自行测试。
2. **驱动层（推荐）**：改设备树 gt9xx 触摸节点，加两行属性让驱动上报时交换/翻转 X-Y 坐标：
   - `touchscreen-swapped-x-y`：交换 X、Y 轴
   - `touchscreen-inverted-x` / `touchscreen-inverted-y`：翻转对应轴
   
   RV1126B 设备树位置：`<SDK>/kernel/arch/arm64/boot/dts/rockchip/rv1126b-alientek.dtsi`，找到 gt9xx 节点添加，重新编译烧写内核。

> 文档建议：嫌改设备树麻烦，就退回 1.2/1.3 的应用层旋转方法（应用层旋转时触摸跟随界面自动变换，无需额外处理）。

## 三、操作步骤

### 3.1 Weston 旋转（1.1 节）

【补充：手册原文为截图，此处为标准写法】weston.ini 完整段示例：

```bash
# 目的：让 Weston 桌面旋转 90 度（竖屏 MIPI 屏变横屏）
# 预期结果：重启后桌面横屏显示；若单词写错，系统起不来
ssh root@192.168.1.104
vi /etc/xdg/weston/weston.ini
```

在文件中添加（如已有 `[output]` 段则在其中追加）：

```ini
[output]
name=DSI-1
transform=90
```

说明：`name=DSI-1` 即 MIPI 屏；`transform` 可取 90 / 180 / 270。保存后重启：

```bash
# 目的：使 weston.ini 配置生效
# 预期结果：开发板重启后进入横屏 Weston 桌面
sync
reboot
```

坑：旋转后默认出厂 UI 是按竖屏适配的，可能错位。若要恢复，把 `transform=90` 删掉或改回 `transform=normal`。

动态旋转【补充：手册原文为截图，此处为标准写法】Weston 提供了运行时旋转接口，原理与改 ini 相同（都是旋转 Weston）：

```bash
# 目的：不重启动态旋转 Weston 输出（效果同 ini，重启后失效）
# 预期结果：屏幕立即旋转到指定角度
weston-viewer 2>/dev/null; # —— 若板上有 weston 终端，可用下面方式：
# 在 Weston 自带终端中执行：
# WESTON_...（不同版本用法不同）
# 常见写法：weston.ini 方式最稳妥；动态方式仅调试用
```

> 注：文档此处截图指令依 Weston 版本而异，稳妥做法仍是改 weston.ini + 重启。

### 3.2 QWidget 旋转（1.2 节）

【补充：手册原文为截图，此处为经典旋转写法】

```cpp
// 目的：在代码层面把 QWidget 界面整体旋转 90 度（经典 QGraphicsView 方法）
// 预期结果：界面内容旋转显示，触摸跟随变换，无需改系统配置

// 方法一：QGraphicsView 旋转场景（经典方法）
QGraphicsScene *scene = new QGraphicsScene(this);
QGraphicsView *view = new QGraphicsView(scene, this);
view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
view->setAlignment(Qt::AlignCenter);
view->setFrameStyle(QFrame::NoFrame);
view->setStyleSheet("background:transparent");

// 把你的主界面 widget 放进场景
MyWidget *uiWidget = new MyWidget();
QGraphicsProxyWidget *proxy = scene->addWidget(uiWidget);
proxy->setTransform(QTransform().rotate(90).translate(0, -height()));
// 90 度时需配合平移把内容移回可视区域；180 度则 rotate(180) 即可
view->resize(width(), height());

// 方法二：paintEvent 中旋转坐标系
void MyWindow::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.translate(width() / 2.0, height() / 2.0);   // 移到中心
    p.rotate(90);                                  // 旋转 90 度
    p.translate(-height() / 2.0, -width() / 2.0); // 回移（注意宽高互换）
    // ... 绘制界面内容
}
```

### 3.3 QML 旋转（1.3 节）

【补充：手册原文为截图，此处为标准写法】

```qml
// 目的：QML 界面整体旋转 90 度
// 预期结果：静态控件旋转正常；频繁刷新内容（摄像头）性能下降明显
import QtQuick 2.15
import QtQuick.Controls 2.15

ApplicationWindow {
    id: root
    width: 800   // 竖屏面板宽（旋转后逻辑宽=屏高）
    height: 1280

    // 整体旋转容器：静态控件用 rotation 属性旋转
    Item {
        id: rotatedContent
        anchors.centerIn: parent
        width: root.height   // 旋转后宽高互换
        height: root.width
        rotation: 90

        // ...放置你的按钮、标签等静态控件
    }

    // 摄像头图像不建议用 rotation 逐帧旋转；
    // 建议先用 RGA 加速把图像旋转成横屏数据，再直接显示
}
```

### 3.4 Linuxfb 插件旋转（1.4 节）

```bash
# 目的：禁用 Weston 和出厂 UI，为 linuxfb 直写 framebuffer 让路
# 预期结果：重启后不再启动 Weston 桌面和出厂 UI
ssh root@192.168.1.104
mv /etc/init.d/S49weston /etc/init.d/S49weston.bak
mv /etc/init.d/S50systemui /etc/init.d/S50systemui.bak
sync
reboot
```

```bash
# 目的：以 linuxfb 插件 + rotation=90 启动 Qt 应用
# 预期结果：应用横屏显示；显示可能有撕裂，但 CPU 无性能下降
export QT_QPA_PLATFORM=linuxfb:rotation=90
./your_qt_app        # 启动你的 Qt 应用（换成本应用的可执行文件名）
```

触摸旋转（应用层方式，实测可能对不准，自行测试）：

```bash
# 目的：linuxfb 模式下旋转触摸
# 预期结果：触摸坐标随显示旋转；文档作者经验：可能对不准
export QT_QPA_PLATFORM=linuxfb:rotation=90
export QT_QPA_GENERIC_PLUGINS=evdevtouch:/dev/input/event1:rotated-90
./your_qt_app
```

> 注：`QT_QPA_GENERIC_PLUGINS` 参数形式为【补充：手册原文为截图，此处为标准写法】，设备节点名以板上实际为准（`cat /proc/bus/input/devices` 查看）。

触摸旋转（驱动层，推荐）：

```bash
# 目的：改设备树让 gt9xx 触摸驱动上报时旋转 90 度
# 预期结果：重新编译烧写内核后，触摸与横屏显示一一对应
# 在 Ubuntu 开发机的 SDK 源码目录操作：
vi <SDK>/kernel/arch/arm64/boot/dts/rockchip/rv1126b-alientek.dtsi
```

在 gt9xx 节点下【补充：手册原文为截图，此处为标准两行属性】添加：

```dts
&i2cX {
    gt9xx: gt9xx@5d {
        /* ...原有属性... */
        touchscreen-swapped-x-y;    /* 交换 X/Y 轴 */
        touchscreen-inverted-x;     /* 按实际方向再翻转 X 或 Y */
        /* 旋转 90 度一般 swapped-x-y + inverted-x（或 inverted-y）二选一组合，
           方向不对就换 inverted 的轴 */
    };
};
```

```bash
# 目的：重新编译内核并烧写
# 预期结果：板子以新设备树启动，触摸方向正确
./build.sh kernel     # 只编译内核（也可 ./build.sh all 全量编译）
# 之后烧写 boot 分区镜像，触摸与显示即匹配
```

## 四、坑点与注意事项

1. **weston.ini 单词写错系统起不来**——编辑 `[output]` 段时逐词核对 `name`、`transform`，改完先 `sync` 再重启。
2. **没有 `[output]` 段要自己添加**，不要在错误位置（如 `[core]` 段内）追加键值。
3. **旋转后默认 UI 错位**：出厂 UI 按竖屏适配，Weston 旋转 90 度后布局可能错乱，属正常现象，需应用自身适配横屏。
4. **无 GPU 平台 Weston 旋转性能下降明显**：视频播放、频繁刷新界面的应用慎用；旋转 Weston 后其上跑的所有应用都要承担旋转代价。
5. **不要指望 RGA 加速 Weston**：RK 文档虽提及 weston 支持 RGA 加速，但作者在本平台及其他平台实测"加速效果不如 CPU"，不要多想，有兴趣自行测试。
6. **正点原子 MIPI 屏不能改寄存器变横屏**：市面上部分低分辨率 MIPI 屏可以改寄存器切换横竖，本屏不行。
7. **QWidget/QML 性能对比实验要控制变量**：摄像头测旋转性能必须用 180 度（图像不超出屏幕、刷新区域相同），90 度会改变刷新区域导致对比无效。
8. **Linuxfb 有撕裂**：图像质量换 CPU 性能，对撕裂敏感的界面不要用。
9. **触摸应用层插件方式（QT_QPA_GENERIC_PLUGINS）实测可能对不准**，优先改设备树（gt9xx 两行属性），或干脆退回 1.2/1.3 应用层旋转。
10. 改设备树需重新编译内核并烧写，流程成本高；文档原话"嫌麻烦就用 1.2 和 1.3 的方法"。

## 五、与 RV1126B 实战关联

- ATK-DLRV1126B 出厂 Buildroot 系统 Qt 跑在 Weston（wayland 插件）上，出厂 UI 是 S50systemui 服务。禁用 Weston/UI 后用 Linuxfb 插件是"无桌面"部署的典型路线。
- 选型建议（RV1126B 无 GPU 前提下）：
  - 简单界面 + 想要全局横屏 → Weston `transform=90`，接受性能下降；
  - 单个 Qt 应用横屏、界面不频繁刷新 → QWidget/QML 应用层旋转（1.2/1.3），QML 总体优于 Weston 旋转；
  - 摄像头/视频类高频刷新 → 应用层为主 + **RGA 加速旋转图像数据**（静态控件用 QML rotation），或 Linuxfb 插件（接受撕裂换 CPU 性能）。
- RV1126B 的 Weston 旋转同样改 `/etc/xdg/weston/weston.ini`，MIPI 屏 name 为 `DSI-1`；正点原子 MIPI 屏为竖屏原生方向，横屏需求全部依赖软件旋转。
- 板子通过 `ssh root@192.168.1.104`（root/root）操作；改设备树的编译在开发机 SDK 下进行，用 `./build.sh kernel` 编译后烧写 boot 分区。

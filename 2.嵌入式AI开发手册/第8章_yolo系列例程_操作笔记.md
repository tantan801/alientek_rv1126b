# ATK-DLRV1126B 嵌入式AI开发手册 第8章 — yolo系列目标检测例程 操作笔记

> **来源**（正点原子语雀）：[第八章 yolo系列目标检测模型+RKNN的AI例程](https://alientek.yuque.com/nfzuim/tsl6qb/vys36e3hphqg35fs)
> **整理日期**：2026-11-27　**标注**：【原文】=手册内容；【补充】=我的整理（已核对本地例程包源码）
> **状态**：✅ **yolov5 已板测通过（2026-11-30）**——编译→推板→摄像头实时检测→画框→终端打印 `类别@(坐标)置信度`→Ctrl+C 干净停流，全部验证；其余 7 个 yolo 包源码已逐包核对同构（同参数规则/同 tools 链），运行传 `23` 即可通，实测待跑。

---

## 0. 本章在链路中的位置【补充】

```
第7章 分类网络 —— 输出 Top5 类别（整图一个结果）
第8章 本章    —— 目标检测：输出 N 个框（类别 + 位置 + 置信度），
                例程从 07_yolov5 到 14_ppyoloe 共 8 个，全是摄像头实时检测
第9章及以后   —— 分割（15_yolov5_seg、16_yolov8_seg、17_ppseg）、人脸/OCR 等
```

**8 个例程源码完全同构**（我逐包核对过）：`main.cc` 一模一样（只换了工程名），后处理 `postprocess.cc` 按算法家族不同，模型 zip 自带。**跑通 yolov5 一个 = 跑通全部**，其余只是换模型文件名。

我的环境速查（同第 4~7 章笔记）：
- **2026-11-30 现行网络**：板子 `root@172.18.152.155`（root/root），虚拟机 `alientek@172.18.30.212`（alientek/1234）
  - 旧网段 `192.168.1.104` / `192.168.1.103` 仅历史笔记中出现，现已不用；下文命令已替换为现行 IP。
- **scp 替代手册全部 adb push**
- 本地例程包：`C:\media\dr.m_rv1126b\01、AI例程\01、源码\{07_yolov5 ~ 14_ppyoloe}\`
- 测试图：`C:\media\dr.m_rv1126b\01、AI例程\02、测试文件\coco数据集测试图片\coco_testimg.zip`（COCO 80 类，检测目标可对着屏幕举）

---

## 1. 例程总览【原文摘编+已核对源码】

| 手册小节 | 例程 | 本地包 | 检出思路 | 后处理关键 |
|---|---|---|---|---|
| 8.2 | yolov5 | `07_yolov5/yolov5.zip` | anchor-based（3 输出，3 组 anchor） | sigmoid 解码 + anchor 还原 |
| 8.3 | yolov6 | `08_yolov6/yolov6.zip` | anchor-free | 直出框 |
| 8.4 | yolov7 | `09_yolov7/yolov7.zip` | anchor-based（结构同 v5） | 同 v5 |
| 8.5 | yolov8 | `10_yolov8/yolov8.zip` | anchor-free + 解耦头 | CXYWH 直接回归 |
| 8.6 | yolov10 | `11_yolov10/yolov10.zip` | anchor-free + 无 NMS 训练策略 | 仍保留 NMS 兜底 |
| 8.7 | yolo11 | `12_yolo11/yolo11.zip` | v8 改进版 | 同 v8 |
| 8.8 | yolox | `13_yolox/yolox.zip` | anchor-free（解耦头+SimOTA） | 同 v5 风格解码 |
| 8.9 | ppyoloe | `14_ppyoloe/ppyoloe.zip` | 百度 PP 系 anchor-free | PP 风格解码 |

8 个例程的**公共参数完全一致**（已逐一 grep 核对）：
- `OBJ_CLASS_NUM 80`（COCO 80 类）、`NMS_THRESH 0.45`、`BOX_THRESH 0.25`、`OBJ_NUMB_MAX_SIZE 128`
- 摄像头 `cv::VideoCapture cap(31)`、采集 640×480、`ROTATE_90_CLOCKWISE`（IMX415）
- 运行参数：`./rknn_yolovX_cam <model_path> <camera_index>`——⚠️ **修正笔记**：help 里虽写 `[camera_index]`，但源码 `if (argc <= 2 || argc > 3) return -1`，即**必须传满 2 个参数**（模型路径 + 摄像头号），不传第二个参数直接退出。默认号 31 只在传参时才生效；本板 CSI0 要传 **23**。8 个包全部如此（已逐包核对 main.cc）。

**8.1 节是各 yolo 版本的原理介绍**（单阶段检测、CSPDarknet、anchor-free、无 NMS 头等），了解即可，不影响操作。

---

## 2. 测试前准备【原文+补充】

### 2.1 关闭 QT 桌面【原文】

例程要自己开全屏窗口画检测框，QT 桌面占着显示要先退出：
- **RV1126B**：点屏幕设置图标 → 通用 → 退出
- （RK3568/3588 的 `/etc/init.d/S50systemui stop`，RV1126B 用不到）

### 2.2 摄像头设备号

```bash
ls -l /dev/video-camera0 | awk -F 'video' '{print $3}'   # 本板 CSI0 = 23（手册写的 31 是 CSI1 假设）
# 不用改代码！运行第二参数直接传实际号：./rknn_yolov5_cam ./model/yolov5.rknn 23
# ⚠️ 第二个参数必填（源码 argc<=2 直接 return -1），这是与第7章分类例程不同的地方——分类要改代码，yolo 传参即可。
```

---

## 3. 通用操作流程（以 yolov5 为样板）【原文+已核对源码】

```
① Windows scp yolov5.zip → 虚拟机
② 虚拟机解压 → yolov5/cpp/ 里 ./build-linux.sh（TARGET_SOC=rv1126b 已写死在脚本里）
③ scp -r install/rv1126b_linux_aarch64/atk_rknn_yolov5_cam/ → 板 /userdata/aidemo/
④ 板端 cd /userdata/aidemo/atk_rknn_yolov5_cam → ./rknn_yolov5_cam ./model/yolov5.rknn
```

⚠️ **手册目录名笔误（已核对 build-linux.sh）**：手册推送 `atk_rknn_yolov5_cam` 后又让"进到 `/userdata/aidemo/atk_rknn_yolov5_demo`"——实际目录就叫 **`atk_rknn_yolov5_cam`**，可执行文件名是 **`rknn_yolov5_cam`**（不是手册图里的 atk_rknn_yolov5_demo）。

### 3.1 完整命令（照抄，其余 7 个只换名字）

```bash
# ── ① Windows → 虚拟机（Git Bash），zip 约 161MB 耐心等
scp "C:/media/dr.m_rv1126b/01、AI例程/01、源码/07_yolov5/yolov5.zip" \
    alientek@172.18.30.212:~/software/

# ── ② 虚拟机编译（HOST）——yolov5 无需改任何代码
cd ~/software && unzip -q yolov5.zip && cd yolov5/cpp
bash build-linux.sh
# 脚本内已 export GCC_COMPILER=/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu（同第7章 GCC 13.4.0）
# 产物：install/rv1126b_linux_aarch64/atk_rknn_yolov5_cam/
#        ├── rknn_yolov5_cam          可执行文件
#        ├── lib/librga.so librknnrt.so   （RPATH=$ORIGIN/lib，自带库，无需 export LD_LIBRARY_PATH）
#        └── model/yolov5.rknn + coco_80_labels_list.txt

# ── ③ 虚拟机 → 板子（scp 替代 adb push）
ssh root@172.18.152.155 "mkdir -p /userdata/aidemo"
scp -r install/rv1126b_linux_aarch64/atk_rknn_yolov5_cam root@172.18.152.155:/userdata/aidemo/

# ── ④ 板端运行（TARGET，先退出 QT 桌面）
cd /userdata/aidemo/atk_rknn_yolov5_cam
[ -f /userdata/scaling_frequency.sh ] && /userdata/scaling_frequency.sh
./rknn_yolov5_cam ./model/yolov5.rknn 23    # ⚠️ 23 必填（第2参数=摄像头号），本板 CSI0
# 识别到目标时终端打印：person @ (x1 y1 x2 y2) 0.87 之类
# 屏幕：目标画蓝框 + 顶部绿字 "类别 置信度%"
# 退出：q 或 ESC（本次实测用 Ctrl+C，干净停流）
```

### 3.2 其余 7 个例程对照表【补充整理，目录名已核对 zip】

| 例程 | 包 | 编译目录 | 推送目录（install/rv1126b_linux_aarch64/ 下） | 运行 |
|---|---|---|---|---|
| yolov6 | 08_yolov6/yolov6.zip | yolov6/cpp | atk_rknn_yolov6_cam | `./rknn_yolov6_cam ./model/yolov6.rknn` |
| yolov7 | 09_yolov7/yolov7.zip | yolov7/cpp | atk_rknn_yolov7_cam | `./rknn_yolov7_cam ./model/yolov7.rknn` |
| yolov8 | 10_yolov8/yolov8.zip | yolov8/cpp | atk_rknn_yolov8_cam | `./rknn_yolov8_cam ./model/yolov8.rknn` |
| yolov10 | 11_yolov10/yolov10.zip | yolov10/cpp | atk_rknn_yolov10_cam | `./rknn_yolov10_cam ./model/yolov10.rknn` |
| yolo11 | 12_yolo11/yolo11.zip | yolo11/cpp | atk_rknn_yolo11_cam | `./rknn_yolo11_cam ./model/yolo11.rknn` |
| yolox | 13_yolox/yolox.zip | yolox/cpp | atk_rknn_yolox_cam | `./rknn_yolox_cam ./model/yolox.rknn` |
| ppyoloe | 14_ppyoloe/ppyoloe.zip | ppyoloe/cpp | atk_rknn_ppyoloe_cam | `./rknn_ppyoloe_cam ./model/ppyoloe.rknn` |

批量推板：编译完后 `scp -r install/rv1126b_linux_aarch64/atk_rknn_yolo*_cam/ root@172.18.152.155:/userdata/aidemo/` 一条全推。
其余 7 个运行同样**必须带第 2 参数 `23`**：`./rknn_yolov6_cam ./model/yolov6.rknn 23`（逐个替换名字），源码规则 8 个包完全一致（已核对）。

---

## 4. 回板后的建议执行顺序【补充】

1. 退出 QT 桌面 → 定频（`/userdata/scaling_frequency.sh`）
2. 8 个包全传虚拟机，逐个 `./build-linux.sh`（注意要**在各自 cpp 目录里跑**）
3. 一次全推板子，逐个跑，对着 COCO 测试图（屏幕显示或打印）看检测框
4. 记录每个模型的流畅度和检测效果对比（yolov5n/yolov8n 级别的模型 RV1126B NPU 跑实时没问题）

板测验收点：
- [x] yolov5 编译通过 + 推板 + 摄像头实时检测（2026-11-30 实测，见 4.1）
- [x] yolov5 能检测并画框，终端打印 `类别 @ (坐标) 置信度`（2026-11-30 实测输出 remote/toilet）
- [x] Ctrl+C 干净停流（2026-11-30 实测，内核 stream off + s_stream:0）
- [ ] 其余 7 个各跑一次确认通（源码已核对同构，传 `23` 即可，实测待跑）

### 4.1 yolov5 板测实测记录（2026-11-30）✅

**操作**：完全照 3.1 四步（现行 IP + 传 `23`），先退出 QT 桌面，`bash build-linux.sh` 一次过。

**实测终端输出解读**（关键行）：

| 输出 | 含义 |
|---|---|
| `src width=480 height=640 fmt=0x1` | 摄像头采 640×480 后 `ROTATE_90_CLOCKWISE` 旋转成 480×640 送入 letterbox |
| `dst width=640 height=640 fmt=0x1` | letterbox 输出 640×640（模型输入尺寸，来自 rknn_query，非写死） |
| `src_box=(0 0 479 639)` / `dst_box=(80 0 559 639)` | 等比缩放后左右各留 padding（`_left_offset=80`），图片宽 480 → 缩放填到 640 高，两侧灰边各 80 |
| `color=0x72` / `fill dst image ... with color=0x72727272` | 灰边填充值 114（0x72），与 5.2 节 letterbox 一致 |
| `scale=1.000000 ... padding_w=160 padding_h=0` | letterbox 等比缩放系数=1（480×640→640×640 高度刚好，宽度补 160），逆变换还原框坐标靠这几个量 |
| `rknn_run` | NPU 推理完成 |
| `remote @ (315 535 369 557) 0.268` | 检出 remote（遥控器），框坐标 + 置信度 0.268 |
| `toilet @ (54 2 321 640) 0.257` | 检出 toilet（马桶），置信度 0.257，画框覆盖大部分画面 |
| 连续多帧类别/置信度变化 | 数据在流动；现场实时画面不是标准 COCO 测试图，检测结果是"看着像"的近似判定 |

**检测效果说明**：本次对着现场实时画面跑，检出的是 remote/toilet 这类置信度 0.1~0.3 的低分框——属正常（画面不是标准测试物）。yolov5n 模型小、阈值 `BOX_THRESH=0.25`，低置信度框也会显示。**这只验证链路通，不代表精度**；要测准确率需举 `coco_testimg.zip` 里的标准图（见第 8 节遗留）。

**退出**：本次用 `Ctrl+C`，内核 `rkcif-mipi-lvds: stream[0] stopping finished` + `imx415 s_stream: 0` + `mipi0-csi2: stream off`，干净停流无崩溃（与第7章分类例程一致）。

**与第7章分类例程的关键差异（实测印证）**：
- 分类例程必须改 `cap(31)→cap(23)` 重编；yolo 例程**不用改代码**，把设备号作为运行第 2 参数传 `23` 即可——因为 main.cc 用了 `camera_index` 变量而非写死。
- 但两者都要求"参数/设备号给对"，给错就打不开摄像头。手册 help 里 `[camera_index]` 的方括号是误导（源码实际必填）。

---

## 5. 例程代码解析（yolov5 深度解析，其余 7 个只讲差异）【补充·已读源码】

### 5.1 目录结构（与第 6 章 modelzoo demo 同源，多了一个 install 预编译产物）

```
yolov5/
├── cpp/
│   ├── main.cc            # 主流程：摄像头→letterbox预处理→推理→后处理→画框→显示
│   ├── yolov5.h           # rknn_app_context_t 上下文定义（model_width/height/is_quant 等）
│   ├── postprocess.cc/.h  # 后处理：解码+NMS（yolov5/yolov7 用 anchor 版）
│   ├── rknpu2/yolov5.cc   # 模型 init/inference/release（RV1126B 走 rknpu2）
│   ├── utils/             # image_utils（RGA 加速的 letterbox 缩放）、draw_utils（画框写字）
│   ├── 3rdparty/          # librknnrt、librga、opencv 等预编译库
│   ├── build-linux.sh     # TARGET_SOC=rv1126b 已写死，无参数直接跑
│   └── install/           # 出厂预编译好的产物（重新编译会覆盖）
└── model/                 # yolov5.rknn + coco_80_labels_list.txt(80类) + anchors_yolov5.txt
```

### 5.2 与第 7 章分类例程的三大区别（检测比分类多出来的东西）

```
分类：整图 → resize 224 直接喂 → Top5
检测：整图 → letterbox 缩放 → 推理 → 解码出若干候选框 → 置信度过滤 → NMS 去重 → 画框
              ①                ②          ③              ④            ⑤
```

**① letterbox 预处理（区别于分类的暴力 resize）**：
- 分类直接 `cv::resize` 到 224 会把图拉变形，分类无所谓；
- 检测要保持长宽比，否则框的位置就错了。所以用 `convert_image_with_letterbox()`（utils 里 RGA 硬件加速）：等比缩放填到 640×640，空边填灰色（bg_color=114），并记录 `letter_box.scale / x_pad / y_pad` 三个量——**后处理把模型坐标系的框还原回原图坐标系就靠它们**（见 5.4 最后一步）。

**② 量化输出取回**：`outputs[i].want_float = (!rknn_app_ctx.is_quant)`——INT8 模型**不让 SDK 反量化**，拿原始 int8，在后处理里手动用每个输出张量自己的 zp/scale 反量化（分类例程是 want_float=1 全交给 SDK，检测为了性能/精度控制自己算）。

**③ 后处理解码 + NMS**（检测核心，见 5.3）。

### 5.3 post_process 解析（yolov5/7 的 anchor 路线，~600 行 postprocess.cc 的骨架）

```cpp
// 常量（postprocess.h）：OBJ_CLASS_NUM=80, BOX_THRESH=0.25, NMS_THRESH=0.45
// anchor（postprocess.cc）：3 个检测头各 3 组 anchor
//   {10,13, 16,30, 33,23}          → 8 倍下采样，80×80 网格，小目标
//   {30,61, 62,45, 59,119}         → 16 倍，40×40，中等目标
//   {116,90, 156,198, 373,326}     → 32 倍，20×20，大目标

for (i = 0..2) {                                   // 3 个输出头各处理一遍
    grid = 输出张量 dims[2]/dims[3]（NCHW 布局）
    stride = 640 / grid_h
    validCount += process_i8(输出int8指针, anchor[i], ..., zp, scale, ...)
}

// process_i8 核心（逐 grid 逐 anchor 扫）：
//   ① 先用量化域比较做粗筛：thres_i8 = qnt_f32_to_affine(0.25, zp, scale)
//      —— int8 直接比 int8，不达 BOX_THRESH 的格子直接跳过（避免 80×80×3 次反量化）
//   ② 过阈值的格子才反量化：float = (int8 - zp) × scale
//   ③ yolov5 的框公式（训练时的编码逆运算）：
//        x = (sigmoid 域的 tx × 2 - 0.5 + 列号 j) × stride     中心点 x
//        y = (ty × 2 - 0.5 + 行号 i) × stride                  中心点 y
//        w = (tw × 2)² × anchor_w       宽高是 anchor 的倍数（平方！）
//        h = (th × 2)² × anchor_h
//      （tx~th 取值域被压到 [-0.5, 1.5]，防框飘出格子）
//   ④ 类别分：在 80 个类分里找最大者 maxClassId/maxClassProbs
//   ⑤ 最终置信度 = obj_conf(有物体概率) × cls_conf(类别概率)，再过一次阈值
//      → 存入 filterBoxes/objProbs/classId，validCount++
```

```cpp
// 解码完的候选框收敛流程：
quick_sort_indice_inverse(objProbs, ...)   // 快速排序按置信度降序（同步交换索引）
for (每个出现的类别 c)                      // 按类别分别做 NMS（同类的框才互相抑制）
    nms(validCount, filterBoxes, classId, indexArray, c, NMS_THRESH)
    // CalculateOverlap 算 IoU，与更高分框重叠 > 0.45 的低分框 indexArray[i] = -1 标记淘汰

// 最后一步：模型坐标系 → 原图坐标系（letterbox 的逆变换）
x1 = (解码x - letter_box->x_pad) / letter_box->scale
y1 = (解码y - letter_box->y_pad) / letter_box->scale
// 上限 128 个框（OBJ_NUMB_MAX_SIZE），存进 object_detect_result_list
```

### 5.4 main.cc 主循环（与第 7 章骨架对比）

```cpp
init_post_process()                        // 读 ./model/coco_80_labels_list.txt 建 80 类标签表
init_yolov5_model(model_path, &ctx)        // rknn_init + query 张量属性（打印 dims/zp/scale）
                                           // 按 input fmt(NCHW/NHWC) 解析 W/H/C 存进 ctx
while (true) {
    cap >> src_frame;                      // 640×480
    cv::rotate(...ROTATE_90_CLOCKWISE);    // IMX415 旋转
    src_image = {...};                     // 包成 image_buffer_t（utils 的通用图像结构）
    convert_image_with_letterbox(&src_image, &dst_img, &letter_box, 114);  // RGA 加速 letterbox
    inputs[0] = {UINT8, NHWC, dst_img};    // 喂输入（量化 mean/std 在模型里，SDK 内部做）
    rknn_run / rknn_outputs_get            // 推理，取原始 int8 输出
    post_process(&ctx, outputs, &letter_box, BOX_THRESH, NMS_THRESH, &od_results);  // 5.3
    rknn_outputs_release(...)
    for (每个检测框) {
        printf("%s @ (%d %d %d %d) %.3f\n", coco_cls_to_name(id), ...);  // 终端打印
        draw_rectangle(&src_image, ..., COLOR_BLUE, 3);                   // 蓝框
        draw_text(&src_image, "person 87%", ..., COLOR_GREEN, 10);        // 绿字标签
    }
    cv::imshow("out", Mat(src_image));     // 全屏显示（直接把 image_buffer_t 包成 cv::Mat）
    if (key == 'q' || key == 27) break;    // q 或 ESC 退出
}
```

要点：
- **检测画的是"类别名+百分比"**（有标签文件），不像第 7 章分类只画数字索引；
- 摄像头采 640×480 再旋转，喂 letterbox 后是 **640×640**（模型输入尺寸从 query 得来，不是写死——换输入尺寸的模型不用改代码）；
- `deinit_post_process()` 释放标签内存，`release_yolov5_model()` 释放 NPU 上下文，配对完整。

### 5.5 其余 7 个例程的代码差异（只看后处理）

| 例程 | 输出头 | 解码方式 | 备注 |
|---|---|---|---|
| yolov6/8/10/yolo11 | anchor-free，输出即框 | 不用 anchor/sigmoid，直接反量化出 cx/y/w/h + 类别分 | yolov8 起解耦头（分类和回归分开算），代码更短 |
| yolov10 | anchor-free | 同上，且训练时带一对一匹配 | 理论上可免 NMS，例程仍保留 NMS 兜底 |
| yolox | anchor-free（解耦头） | 结构与 v5 相近但无 anchor 乘算 | postprocess.h 保留了 PROP_BOX_SIZE 定义 |
| ppyoloe | anchor-free | PP 系解码（ distributes_focal 等） | 与 ultralytics 系不同源，看源码时别混着对照 |

全部例程的 NMS、letterbox 逆变换、画框部分**逐字相同**——理解 5.3 的 anchor 版解码（最复杂的一种），anchor-free 版反而更好懂。

### 5.6 改造成自己项目的检查点【补充】

1. **换自己的模型**：直接替换 `model/xxx.rknn` + 标签文件（若类别数≠80，改 `OBJ_CLASS_NUM` 重新编译）；
2. **换检测目标域**（COCO→自己的类）：重训/重转模型时 letterbox 和 NMS 参数按数据集特点调（小目标多→调低 BOX_THRESH）；
3. **帧率优化**：640 输入换成 320（yolov5n-320 模型）几乎翻倍；或降摄像头采集分辨率；
4. **不要 QT 窗口**（后台检测）：把 imshow/waitKey 段删掉即可，检测逻辑不依赖显示。

### 5.7 八包 main.cc 逐包源码核对明细（2026-11-30）【补充·已解压读源码】

逐包解压 grep `main.cc` / `build-linux.sh` / `model/`，确认 8 包**运行参数规则完全一致**，命令可统一模板：

| 例程 | `argc` 检查行 | `camera_index=atoi(argv[2])` 行 | `VideoCapture cap` 行 | 模型文件 | 产物目录 / 可执行文件 |
|---|---|---|---|---|---|
| yolov5 | 20 | 29（27 行默认 31） | 48 | `yolov5.rknn` | `atk_rknn_yolov5_cam` / `rknn_yolov5_cam` |
| yolov6 | 19 | 28 | 47 | `yolov6.rknn` | `atk_rknn_yolov6_cam` / `rknn_yolov6_cam` |
| yolov7 | 20 | 29 | 55 | `yolov7.rknn` | `atk_rknn_yolov7_cam` / `rknn_yolov7_cam` |
| yolov8 | 20 | 29 | 48 | `yolov8.rknn` | `atk_rknn_yolov8_cam` / `rknn_yolov8_cam` |
| yolov10 | 19 | 28 | 48 | `yolov10.rknn` | `atk_rknn_yolov10_cam` / `rknn_yolov10_cam` |
| yolo11 | 20 | 29 | 48 | `yolo11.rknn` | `atk_rknn_yolo11_cam` / `rknn_yolo11_cam` |
| yolox | 21 | 30 | 56 | `yolox.rknn` | `atk_rknn_yolox_cam` / `rknn_yolox_cam` |
| ppyoloe | 20 | 29 | 49 | `ppyoloe.rknn` | `atk_rknn_ppyoloe_cam` / `rknn_ppyoloe_cam` |

**核对结论**（决定命令写法）：
- 8 包 main.cc 都是 `if (argc <= 2 || argc > 3) return -1` + `int camera_index = 31; if (argc==3) camera_index = atoi(argv[2]); cv::VideoCapture cap(camera_index);`——**第 2 参数必填、不用改代码**，本板传 `23`。手册 help 的 `[camera_index]` 方括号误导。
- 8 包模型文件名一律 `<例程名>.rknn`、产物目录 `atk_rknn_<例程名>_cam`、可执行 `rknn_<例程名>_cam`——**完全规律化**，无第7章那种文件名笔误。
- `build-linux.sh` 8 包一致：`TARGET_SOC=rv1126b` + `BUILD_DEMO_NAME=<例程名>` + `export GCC_COMPILER=/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu`（同第7章 GCC 13.4.0）。

**待板测印证的代码点**（实测输出回来后回填此处）：
- 5.2 节 letterbox 逆变换：日志 `dst_box=(80 0 559 639)` / `_left_offset=80` / `padding_w=160` 已印证（yolov5 实测，见 4.1）；
- 5.3 节量化取回 `want_float=0` + 手写反量化：待抓模型加载段的输出张量 dims/zp/scale 印证；
- 各算法家族后处理差异（5.5 表）：待 7 个包实测输出逐个印证。

### 5.8 八种 yolo 后处理解码源码对照（2026-11-30）【补充·已读全部 8 份 postprocess.cc】

> 数据来源：8 个 zip 内 `cpp/postprocess.cc/.h`、`cpp/rknpu2/<name>.cc`、`cpp/main.cc` 真实源码（`unzip -p` 逐包提取）。包内统一结构 `<name>/cpp/{main.cc, postprocess.cc, postprocess.h, <name>.h, rknpu2/<name>.cc, utils/, 3rdparty/, build-linux.sh}`；仅 yolo11 多一个 `rknpu2/yolo11_zero_copy.cc`（未被 CMake 编译）。

**家族 A：anchor-based（yolov5 / yolov7）——3 输出 × 85 通道，obj_conf × cls_prob**

两份 `postprocess.cc` 解码逻辑逐字相同，唯一实质差异是硬编码 anchor 表：

```c
// yolov5/postprocess.cc
const int anchor[3][6] = {{10,13,16,30,33,23},
                          {30,61,62,45,59,119},
                          {116,90,156,198,373,326}};
// yolov7/postprocess.cc（仅 anchor 数值不同）
const int anchor[3][6] = {{12,16,19,36,40,28},
                          {36,75,76,55,72,146},
                          {142,110,192,243,459,401}};
```

解码入口 `process_i8`（量化）/`process_fp32`（非量化），每输出含 3 组 anchor（`PROP_BOX_SIZE = 5+80 = 85` 通道），三重循环 `a→i→j`，核心（v5/v7 一致）：

```c
float box_x = (deqnt_affine_to_f32(*in_ptr, zp, scale)) * 2.0 - 0.5;  // sigmoid 域缩放
...
box_x = (box_x + j) * (float)stride;                    // xy 相对 grid 偏移
box_w = box_w * box_w * (float)anchor[a * 2];           // wh 平方后乘 anchor
box_x -= (box_w / 2.0); box_y -= (box_h / 2.0);         // cxcwh → xywh 左上角
objProbs.push_back(deqnt(maxClassProbs) * deqnt(box_confidence));  // 得分 = cls_prob × obj_conf
```

要点：阈值比较在**量化域**做（`thres_i8 = qnt_f32_to_affine(threshold, zp, scale)`），过阈才反量化；grid 从 `output_attrs[i].dims[2]/dims[3]` 取（NCHW）。`process_i8_rv1106`（NHWC 版）被 `#if defined(RV1106_1103)` 包住，RV1126B 上是死代码；`sigmoid()/unsigmoid()` 定义了但未被调用（激活已内嵌进模型）。`model/anchors_yolov5.txt` 存在但 cpp 不读它——anchor 硬编码在 postprocess.cc。

**家族 B：anchor-free + DFL 分布式回归（yolov6 / yolov8 / yolo11 / ppyoloe / yolov10）——每分支 2~3 输出（box 4×dfl_len + score [+score_sum]）**

5 份 `postprocess.cc` 同源（Rockchip 参考代码），核心三步：

```c
int dfl_len = app_ctx->output_attrs[0].dims[1] / 4;   // 640 输入下 dims[1]=64 → dfl_len=16
int output_per_branch = app_ctx->io_num.n_output / 3;  // =2 无 score_sum，=3 多一个快筛张量

// compute_dfl：softmax 期望（分布式 focal 解码端）
for (int b=0; b<4; b++){
    for (int i=0;i<dfl_len;i++){ exp_t[i]=exp(tensor[i+b*dfl_len]); exp_sum+=exp_t[i]; }
    for (int i=0;i<dfl_len;i++){ acc_sum += exp_t[i]/exp_sum * i; }
    box[b] = acc_sum;                                  // ltrb 四边距离
}
x1 = (-box[0] + j + 0.5) * stride;   // 中心±半宽的 ltrb 形式，与 v5 的 cxcwh 完全不同
x2 = ( box[2] + j + 0.5) * stride;
```

类别得分**直接取 max class score**（无 obj_conf 相乘）：`objProbs.push_back(deqnt(max_score, score_zp, score_scale))`。score_sum 张量存在时先快筛：`if (score_sum_tensor[offset] < score_sum_thres_i8) continue;`。

家族内部真实差异（均在 postprocess.cc 核对过）：
- **yolov6**：保留 `if (dfl_len > 1)` 分支（dfl_len==1 时直读 4 通道不做 DFL），process 函数尾部带 `printf("validCount=%d\n", ...)` 调试打印；v8 之后删掉该 fallback。
- **yolov8**：无条件走 `compute_dfl`（`float before_dfl[dfl_len*4]` 直接解）。
- **yolo11**：与 v8 逐字同构，仅版权头 2024 + `nms()` 里一处老 bug 修复（v8 的 `classIds[i] != filterId` → yolo11 的 `classIds[n]/classIds[m] != filterId`，按排序后索引过滤）。
- **ppyoloe**：解码公式与 v8 完全一致；签名改为 `post_process(..., rknn_output *outputs, ...)`（直接收 `rknn_output*`，不再 `void*`），**删掉整个 RV1106_1103 分支**，是 6 输出家族里最干净的一份；仍做逐类别 `std::set<int>` + `nms()`。
- **yolov10**：box 解码**移进逐类别循环内**（每个过阈类别都解一次 DFL），且 `post_process` 尾部**删除了 `class_set` + `nms()` 调用**——端到端无 NMS（One-to-One 头已在模型内）。`nms()` 函数、`NMS_THRESH/BOX_THRESH` 常量仍在但成了死代码。

**家族 C：anchor-free 逐格回归（yolox）——3 输出 × 85 通道，exp 回归**

`yolox/postprocess.cc` 布局同 v5（`PROP_BOX_SIZE=85`），但无 anchor、无 `*2.0-0.5`，wh 用 exp 回归：

```c
box_x = deqnt(*in_ptr);                    // 直接回归，无 sigmoid*2-0.5
box_w = exp(box_w) * stride;               // w = exp(t_w) × stride（无 anchor）
objProbs.push_back(deqnt(maxClassProbs) * deqnt(box_confidence));  // 仍是 obj_conf × cls_prob
```

`post_process` 主体（3 分支 + 快排 + 逐类 NMS + letterbox 逆变换）与 v5 逐字同构，仅去掉 anchor 参数。

**共同尾部**（v5/v6/v7/v8/yolo11/yolox/ppyoloe 一致，v10 无 NMS 段）：`quick_sort_indice_inverse` 按分排序 → `std::set<int> class_set` 逐类 `nms()` → `filterBoxes[] - letter_box->x_pad/y_pad`、`/ letter_box->scale` 还原原图坐标。

### 5.9 各例程 main.cc 源码差异（2026-11-30）【补充】

8 份 `main.cc` **骨架完全同构**：参数解析（`<model_path> [camera_index]`，默认 31）→ `init_post_process()` → `init_<name>_model()` → `cv::VideoCapture cap(640×480)` → 循环内 `cv::rotate(ROTATE_90_CLOCKWISE)` → `convert_image_with_letterbox`（bg=114）→ `rknn_inputs_set`（UINT8/NHWC）→ `rknn_run` → `rknn_outputs_get`（`want_float = !is_quant`）→ `post_process` → 画框/`draw_text` → `imshow`。逐个 diff 结果：

- **yolov6**：仅函数名 + 两处注释差异，逻辑逐字同构。
- **yolov7**：额外 `#include "easy_timer.h"`，初始化/循环内加 `TIMER timer.tik/tok/print_time("convert_image_with_letterbox"/"rknn_inputs_set"/...)`，其余同构。
- **yolov8 / yolo11**：仅函数名、注释中文化、rotate 行尾加 `//ROTATE_90_COUNTERCLOCKWISE`，逻辑逐字同构。
- **yolov10**：同 v8 级注释差异 + 空行，逻辑逐字同构（NMS 阈值照传但 post_process 不用）。
- **yolox**：同 v7，加 easy_timer 计时，其余同构。
- **ppyoloe**：有一处真实新增逻辑——`rknn_outputs_get` 后补错误检查 `if (ret < 0) printf("rknn_outputs_get fail! ret=%d\n", ret);`（其余 7 个 main.cc 均未检查该返回值就直接调 post_process）。

`rknpu2/<name>.cc`（模型 init/inference/release）真实差异仅 3 处：
1. **yolov10.cc**：`rknn_init(&ctx, (char*)model_path, 0, 0, NULL)` 直接传路径，省掉 v5 的 `read_data_from_file` 读文件到内存；
2. **is_quant 判定**：v5/v7 用 `type != RKNN_TENSOR_FLOAT16`，v6/v8/v10/yolo11/ppyoloe 用 `type == RKNN_TENSOR_INT8`；
3. v7.cc/yolox.cc 在 `inference_yolov5_model`（内含一份与 main.cc 重复的推理函数）里同样插了 easy_timer。

另：yolo11 的 `yolo11_zero_copy.cc`（零拷贝版）真实存在，但 `CMakeLists.txt` 固定 `set(rknpu_yolo11_file rknpu2/yolo11.cc)`，**未参与编译**。

### 5.10 八例程源码常量与函数对照表（2026-11-30）【补充】

| 例程 | OBJ_CLASS_NUM | BOX/NMS_THRESH | PROP_BOX_SIZE | 输出张量数 | 解码函数入口 | postprocess 文件 | 家族 |
|---|---|---|---|---|---|---|---|
| yolov5 | 80 | 0.25 / 0.45 | `(5+80)=85` | 3 | `post_process → process_i8/fp32/u8` | `postprocess.cc`（anchor 硬编码） | anchor-based |
| yolov6 | 80 | 0.25 / 0.45 | 无 | 6 | `process_i8/fp32`（含 compute_dfl，保留 dfl_len>1 fallback） | `postprocess.cc` | DFL anchor-free |
| yolov7 | 80 | 0.25 / 0.45 | `(5+80)=85` | 3 | 同 v5（anchor `{12,16,...459,401}`） | `postprocess.cc` | anchor-based |
| yolov8 | 80 | 0.25 / 0.45 | 无 | 6 | `process_i8/fp32`（无条件 compute_dfl） | `postprocess.cc` | DFL anchor-free |
| yolov10 | 80 | 0.25 / 0.45 | 无 | 6 | 同 v8，box 解码在逐类循环内；**不调 nms()** | `postprocess.cc` | DFL + 无 NMS |
| yolo11 | 80 | 0.25 / 0.45 | 无 | 6 | 与 v8 同构（nms 内 classIds 索引修正） | `postprocess.cc` | DFL anchor-free |
| yolox | 80 | 0.25 / 0.45 | `(5+80)=85` | 3 | `process_i8/fp32`（exp 回归，无 anchor） | `postprocess.cc` | anchor-free 逐格回归 |
| ppyoloe | 80 | 0.25 / 0.45 | 无 | 6 | `process_i8/fp32`（DFL；收 `rknn_output*`、无 RV1106 分支） | `postprocess.cc` | DFL anchor-free |

补充核对（全部来自真实源码）：8 例程 `OBJ_NUMB_MAX_SIZE=128`，`post_process` 入口名与 `object_detect_result/_list` 结构体逐字相同；init/release 函数名形如 `init_<name>_model`，除 yolov10 直接路径初始化、v7/yolox 带计时外，归一化模型名后 diff 为零行或仅中文注释；grid 来源 v5/v7/yolox 读 `dims[2]/dims[3]`，DFL 家族读 `dims[2]/dims[3]` 且 `dfl_len=dims[1]/4`。

---

## 6. 已知坑汇总【补充】

- 手册 8.2~8.9 都写"进到 `/userdata/aidemo/atk_rknn_yolovX_demo`"，实际目录/可执行文件都是 **`atk_rknn_yolovX_cam` / `rknn_yolovX_cam`**（build-linux.sh 里 `TARGET_SDK=atk_rknn_${BUILD_DEMO_NAME}_cam`）。
- 例程必须**先退出 QT 桌面**再跑，否则窗口/显示冲突。
- 摄像头号 help 写 `[camera_index]`（看着可选），但源码 `argc<=2 return -1` **实际必填**；不用改代码重编，运行时把实际号作为第 2 参数传入即可（本板传 `23`）。8 个包全同。
- 各包的 `build-linux.sh` 都写死 `TARGET_SOC=rv1126b`，必须在**各自 cpp 目录**里执行。
- install/ 目录出厂带着预编译产物，看时间戳别误以为是自己编的（重新编译会覆盖）。
- yolov7 包的 postprocess.h 头文件宏还是 `_RKNN_YOLOV5_DEMO_POSTPROCESS_H_`（从 v5 复制没改宏名），不影响功能。

## 7. 待补/待确认清单

- [x] 板测 yolov5：编译 + 推板 + 摄像头实时检测 + 画框 + 干净退出（2026-11-30 通过，见 4.1）
- [ ] 板测其余 7 个 yolo 各跑一次（源码已核对同构，传 `23` 即可，实测待跑）
- [ ] 记录 yolov5 模型加载时打印的输出张量 dims/zp/scale（本次贴的日志从 letterbox 段开始，模型加载段未截到；下次重跑补抓）
- [ ] 顺带确认：8 个 demo 是否都需要板端 librknnrt 2.3.2（包内自带 lib/librknnrt.so，RPATH 优先用自己的，理论上与系统版本无关；yolov5 实测包内库直接跑通）
- [x] 修正 3.1/2.2 旧 IP → 现行 172.18.x；修正摄像头号"可选"→"必填"（2026-11-30 逐包核对 main.cc）

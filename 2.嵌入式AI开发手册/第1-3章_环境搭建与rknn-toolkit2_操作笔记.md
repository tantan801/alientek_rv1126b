# ATK-DLRV1126B 嵌入式AI开发手册 第1~3章 — 操作指南笔记

> **来源**（正点原子语雀）：
> - [第一章 RKNN AI例程测试开发环境搭建](https://alientek.yuque.com/nfzuim/tsl6qb/rkr6stl2niug40xb)
> - [第二章 更新NPU驱动](https://alientek.yuque.com/nfzuim/tsl6qb/cizt6idkht1836kt)
> - [第三章 安装rknn-toolkit2工具](https://alientek.yuque.com/nfzuim/tsl6qb/an2dgfmg5r28up6g)
> **整理日期**：2026-11-26　**标注**：【原文】=手册内容；【补充】=我的整理，非手册原文
> 手册部分命令/版本号以截图呈现、文字抓不到的，已标"⚠️ 截图待补"。

---

## 0. 三章在整个 AI 开发链路中的位置【补充】

```
PC(Ubuntu虚拟机)                          开发板(RV1126B)
─────────────────────────────            ──────────────────
第1章 环境: 工具链 + anaconda
第3章 rknn-toolkit2 (模型转换, x86)
    └─ .onnx/.tflite → .rknn
第2章 NPU连板服务 rknn_server/librknnrt ←→ adb/OTG 连板推理
    └─ 例程(py, 01、源码 19个) 在板上跑 NPU
```

- **rknn-toolkit2**（PC 端，Python）：把 TensorFlow/PyTorch/onnx 模型转成 RKNN 格式。
- **RKNPU2**（板端，C）：NPU 驱动 + librknnrt.so（推理库）+ rknn_server（连板服务）。两者**版本要一致**（这里统一 2.3.2）。
- 例程源码在网盘 `01、AI例程/01、源码/`：lenet、alexnet、vggnet、resnet/mobilenet 迁移学习、yolov5/6/7/8/10/11/x、ppyoloe、分割、scrfd 人脸、ppocr 共 19 个 + `rknn_model_zoo-2.3.2.zip` + `00_定频脚本/scaling_frequency.sh`。

## 1. 我的资料清单（C:\media\dr.m_rv1126b）【补充·已核对】

| 文件/目录 | 用途 | 对应章节 |
|---|---|---|
| `04、开发工具/03、交叉编译工具.zip`（615M） | 解压出 `atk-dlrv1126b-toolchain-*.run` | 第1章 1.2 |
| `Anaconda3-2023.03-1-Linux-x86_64.sh`（902M） | anaconda 安装包（也可从清华镜像直接下） | 第1章 1.3 |
| `01、AI例程/03、软件及驱动/rknn-toolkit2-2.3.2.zip` | 模型转换工具 + 板端 runtime/rknn_server | 第2、3章 |
| `01、AI例程/02、测试文件/`（animal/coco 图片） | 例程推理测试输入 | 后续章节 |
| `code_1.72.1-*.amd64.deb` | VSCode | 第1章 1.1 |
| `01、AI例程/01、源码/…` | 19 个例程 | 后续章节 |

## 2. 第1章 环境搭建

### 2.1 前提【原文】
- 主机：VMware + **Ubuntu 20.04/24.04**（手册建议 24.04，20.04 经测也可）+ VSCode + MobaXterm。
- 工具链安装包位置：网盘 A 盘 → 基础资料 → 04、开发工具 → 03、交叉编译工具。

### 2.2 安装交叉编译工具链【原文】

```bash
# 1) 拷到 ubuntu 任意目录（手册例子放 ~/toolchain），加执行权限
chmod a+x atk-dlrv1126b-toolchain-aarch64-buildroot-linux-gnu-x86_64_20251202-v1.0.run
# 2) 运行，路径回车(默认 /opt/atk-dlrv1126b-toolchain)，Y 确认，输密码
./atk-dlrv1126b-toolchain-aarch64-buildroot-linux-gnu-x86_64_20251202-v1.0.run
# 3) 完成。卸载方法：
sudo rm -rf /opt/atk-dlrv1126b-toolchain
```

【补充·我的现状】昨天已在 `alientek@192.168.1.103`（Ubuntu 20.04）装好 **v1.2.0(20260320)**——比文档示例的 v1.0(20251202) **更新**，bashrc 也配好了（`GCC_COMPILER` + `source environment-setup`）。若现在用的就是这台（新 IP 172.18.30.212 可能只是网络变了），**跳过本节**；先确认：
```bash
ls -d /opt/atk-dlrv1126b-toolchain && aarch64-buildroot-linux-gnu-gcc -v
```
若 `172.18.30.212` 是**另一台新虚拟机**（尤其手册建议的 Ubuntu 24.04），按上面命令重装一遍，并记得把 bashrc 两行加上：
```bash
echo 'export GCC_COMPILER=/opt/atk-dlrv1126b-toolchain/bin/aarch64-buildroot-linux-gnu' >> ~/.bashrc
echo 'source /opt/atk-dlrv1126b-toolchain/environment-setup' >> ~/.bashrc
```
已知坑（昨天实测）：① .run 无执行权限直接跑会报"找不到命令"，先 chmod；② 工具链环境里 `file` 被 SDK 自带的顶掉会报 magic 错，用 `/usr/bin/file`。

### 2.3 anaconda 安装与环境配置【原文】

```bash
# 安装（网盘包或清华镜像下载均可）
bash Anaconda3-2023.03-1-Linux-x86_64.sh
# 交互：回车开始 → 长按回车读 license → yes → 路径回车(默认~/anaconda3) → yes 初始化

# 关键：不自动进 base 环境（避免和 SDK 编译环境打架）
conda config --set auto_activate_base false
# 临时退出 conda 环境
conda deactivate

# 换清华源（默认只有 defaults）
conda config --show channels          # 查看当前源
conda config --add channels https://mirrors.tuna.tsinghua.edu.cn/anaconda/pkgs/main/
conda config --add channels https://mirrors.tuna.tsinghua.edu.cn/anaconda/pkgs/free/
conda config --set show_channel_urls yes
```
【补充】清华源官方推荐写法以 https://mirrors.tuna.tsinghua.edu.cn/help/anaconda/ 为准；手册后续添加源的具体命令是截图。

## 3. 第2章 更新 NPU 驱动（连板服务）

### 3.0 实测结论（2026-11-26 晚，家中网络）【补充·已验证 ✅ 本节整章可跳过】

板子 `root@192.168.1.104`（aarch64，SSH root/root）实测：

| 项目 | 板端现状 | 期望 | 结论 |
|---|---|---|---|
| RKNPU 内核驱动 | `Initialized RKNPU driver: v0.9.8 for 20240828`（dmesg） | 0.9.8 | ✅ 无需更新 |
| `/usr/bin/rknn_server` | `2.3.2 (1842325 build@2025-03-30T09:54:34)` | 2.3.2 | ✅ 与 zip 内 aarch64 版本串一致 |
| `/usr/lib/librknnrt.so` | `librknnrt version: 2.3.2 (429f97ae6b@2025-04-09T09:09:27)` | 2.3.2 | ✅ 与 zip 内 aarch64 版本串一致 |

- MD5 与 zip 内文件不同但版本串完全相同——出厂打包批次差异，功能版本一致，**不用 adb push 覆盖**。
- **rknn_server 不开机自启**（/etc/init.d 无脚本）：`/usr/bin/start_rknn.sh` 是 `while true; sleep 1; rknn_server` 守护循环，`restart_rknn.sh` 先 killall 再拉起。做连板调试前 `ps | grep rknn_server` 确认，没有就 `/usr/bin/start_rknn.sh &`。
- 以后若真要更新（版本不匹配时）：可用 scp 走网络替代手册的 adb push：
  `scp ~/software/rknn-toolkit2-2.3.2/rknpu2/runtime/Linux/librknn_api/aarch64/librknnrt.so root@板IP:/usr/lib/`
  `scp ~/software/rknn-toolkit2-2.3.2/rknpu2/runtime/Linux/rknn_server/aarch64/usr/bin/* root@板IP:/usr/bin/`

### 3.1 板端驱动版本确认【原文】

```bash
# 串口/adb shell 进板子执行
dmesg | grep -i rknpu     # 出厂固件 RKNPU 驱动已是 0.9.8
```

### 3.2 更新连板推理运行库【原文】

**RV1126B 板子截至 2025-11-07 已是 2.3.2 版本库，本节可以先跳过**；要更新时步骤如下：

```bash
# ① 解压 rknn-toolkit2-2.3.2.zip 到 ~/software（Windows传上去后）
cd ~/software && unzip rknn-toolkit2-2.3.2.zip
# 参考: rknn-toolkit2-2.3.2/rknn-toolkit2/doc/rknn_server_proxy.md

# ② ubuntu 装 adb
sudo apt install adb

# ③ 板子接电源，OTG(Type-C) 连电脑；在 rknpu2 目录下推两个文件
adb push runtime/Linux/librknn_api/aarch64/librknnrt.so /usr/lib
adb push runtime/Linux/rknn_server/aarch64/usr/bin/* /usr/bin
# ④ adb shell 里给可执行权限并重启服务

# ⑤ 版本验证（板端串口终端）
strings /usr/bin/rknn_server | grep build
strings /usr/lib/librknnrt.so | grep version
```

【补充】adb shell 卡死直接关终端；`exit` 退出板子系统回 ubuntu。

## 4. 第3章 安装 rknn-toolkit2（PC 端，模型转换）

### 4.1 新建 conda 环境【原文】

```bash
conda create --name py3.11-tk2-2.3.2 python=3.11   # Proceed 处按 y
conda activate py3.11-tk2-2.3.2                    # 前缀出现 (py3.11-tk2-2.3.2)
```

### 4.2 安装依赖 + 工具【原文】

```bash
# 必须先进 rknn-toolkit2-2.3.2/rknn-toolkit2/packages 目录
cd ~/software/rknn-toolkit2-2.3.2/rknn-toolkit2/packages
conda activate py3.11-tk2-2.3.2

# 依赖库（清华 pip 源，官方推荐）
pip install -r x86_64/requirements_cp311-2.3.2.txt -i https://pypi.tuna.tsinghua.edu.cn/simple/

# 本体 wheel
pip install x86_64/rknn_toolkit2-2.3.2-cp311-cp311-manylinux_2_17_x86_64.manylinux2014_x86_64.whl
```

### 4.3 测试【原文+实测 2026-11-26 已通过 ✅】

```bash
cd ~/software/rknn-toolkit2-2.3.2/rknn-toolkit2/examples/tflite/mobilenet_v1
python test.py
```

**实测结果**：模型加载 → INT8 量化 → Export rknn → 模拟器推理全部通过，TOP5 输出：

```
[ 156] score:0.928223 class:"Shih-Tzu"
[ 155] score:0.063171 class:"Pekinese, Pekingese, Peke"
[ 205] score:0.004299 class:"Lhasa, Lhasa apso"
[ 284] score:0.003096 class:"Persian cat"
[ 285] score:0.000171 class:"Siamese cat, Siamese"
```

### 4.4 实际踩坑与修复记录（按发生顺序）【补充·实测】

| # | 现象 | 原因 | 修复命令（实测有效） |
|---|---|---|---|
| 1 | `ModuleNotFoundError: No module named 'pkg_resources'`（初始化 RKNN 时） | 新环境 setuptools 84.x 已移除 pkg_resources，rknn-toolkit2 还在用老 API | `pip install "setuptools<81"`（实测装到 80.10.2） |
| 2 | `load_tflite: 'import tensorflow' failed!` Load model failed | 2.3.2 的 requirements 不含 TensorFlow，解析 tflite 模型必须要 | `pip install "tensorflow==2.14.0" -i https://pypi.tuna.tsinghua.edu.cn/simple/`（官方上限即 2.14.0；会自动把 ml_dtypes 降到 0.2.0） |
| 3 | `AttributeError: cannot import name 'float4_e2m1fn' from 'ml_dtypes'`（import RKNN 时） | TF 2.14 锁死 ml_dtypes==0.2.0，而 onnx 1.22 需要 ml_dtypes≥0.5.4，两者打架 | `pip install onnx==1.16.1`（rknn 要求 onnx≥1.16.1，1.16.1 不依赖新版 ml_dtypes，兼容） |

最终关键包版本：`rknn-toolkit2 2.3.2 + tensorflow 2.14.0 + onnx 1.16.1 + ml_dtypes 0.2.0 + numpy 1.26.4 + torch 2.4.0 + setuptools 80.10.2`。

> 以后转 onnx 模型时若提示 onnx 版本问题，优先在这套组合内调，不要盲目升级 onnx/ml_dtypes，会破坏 TF 2.14 的依赖。

## 5. 推荐操作顺序【补充】

1. 确认目标虚拟机身份：`lsb_release -a`（20.04 还是 24.04）、是否已有 `/opt/atk-dlrv1126b-toolchain`。
2. WinSCP/MobaXterm 把 4 个文件传上去：交叉编译工具.zip、Anaconda3-*.sh、rknn-toolkit2-2.3.2.zip、（可选）例程源码/测试图片。注意**手册和 SDK 手册都强调：传大文件用 WinSCP，别用 MobaXterm ssh 拷/拖拽**。
3. 第1章：工具链（已装则跳过）→ anaconda → 换源。
4. 第3章：conda 环境 → rknn-toolkit2 → mobilenet_v1 测试通过。
5. 第2章：板上 `dmesg | grep -i rknpu` 确认 0.9.8；连板服务已是 2.3.2 则跳过更新。
6. 之后才能开始跑 `01、源码` 里的 19 个例程（先把 `00_定频脚本/scaling_frequency.sh` 设好定频再测性能）。

## 6. 待补/待确认清单

- [x] 手册 4.3 节 onnx/tensorflow 指定版本 → 实测确定：tensorflow==2.14.0 + onnx==1.16.1（见 4.4 表）
- [x] pkg_resources 修复的 setuptools 指定版本 → 实测："setuptools<81"（装到 80.10.2）
- [x] mobilenet_v1 例程测试通过（2026-11-26，TOP5: Shih-Tzu 0.928）
- [ ] 172.18.30.212 这台 Ubuntu 是否已装工具链（第1章 1.2 是否重做；已知主机名 alientek、conda 环境 py3.11-tk2-2.3.2 可用）
- [ ] `04、开发工具/01、adb调试工具.zip` 还在下载中（.baiduyun.p.downloading）

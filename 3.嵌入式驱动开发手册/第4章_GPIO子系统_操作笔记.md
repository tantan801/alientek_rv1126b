# ATK-DLRV1126B 嵌入式驱动开发手册 第4章 — GPIO子系统 & GPIO 接口配置实验笔记

> **来源**（正点原子语雀）：[第四章 GPIO子系统](https://alientek.yuque.com/nfzuim/tsl6qb/lr37y36rw8y9x9wn)
> **整理日期**：2026-11-27　**标注**：【原文】=手册内容；【✅实测】=2026-11-27 SSH 实机核对
> **本章性质**：⚠️ **纯板端 sysfs 操作实验，不写驱动、不编译、不用交叉编译器**——和第 3 章（编 .ko 模块）完全不同，别惯性去 make
> **前置状态**：✅ 第 3 章 chrdevbase 闭环已完成；✅ 板端 GPIO103 导出/属性/释放已实测通过

---

## 0. 一句话看懂本章

**在板端用 `echo` 操作 `/sys/class/gpio/`，让一个 GPIO 引脚输出高低电平 / 读取外部输入**。
没有 C 代码、没有 Makefile、没有 insmod——是"不写驱动就能玩 GPIO"的入门实验，为后面第 5 章"platform + gpiod 驱动"打基础。

---

## 1. GPIO 基础知识【原文速记】

### 1.1 概念与配置模式

GPIO（General Purpose Input/Output）通用数字引脚，可配置为：

| 模式 | 用途 |
|---|---|
| 输入 Input | 读取外部信号（按键、传感器） |
| 输出 Output | 输出高低电平控制外设（LED、继电器） |
| 输入上拉 Input Pull-Up | 输入 + 内部上拉，悬空时为高电平 |
| 输入下拉 Input Pull-Down | 输入 + 内部下拉，悬空时为低电平 |

- **电平**：高=逻辑 1（板子 3.3V）、低=逻辑 0（0V）
- **中断**：电平变化可触发 ISR（按键、传感器触发）
- **上/下拉电阻**：避免悬空引脚受噪声干扰
- **高级应用**：PWM（调 LED 亮度/电机）、ADC 读模拟量、I2C/SPI/UART 串行通信

### 1.2 GPIO 子系统架构【原文】

| 组件 | 作用 |
|---|---|
| **gpiolib** | 内核核心库，统一 API，屏蔽不同硬件差异 |
| **GPIO 控制器驱动** | 具体平台的实现，注册到 gpiolib |
| **设备树** | 描述引脚编号、功能复用、默认状态 |
| **用户空间接口** | sysfs（老接口，本实验用）、GPIO character device（新接口，推荐但本实验不用） |

**用户态两种接口对比**：
- **sysfs**（`/sys/class/gpio`）：简单直观，echo 就能操作，但**缺乏同步机制和保护**，新项目不推荐；本实验用它教学
- **GPIO character device**（`/dev/gpiochipX`）：更安全高效，是现在的推荐方式（后续项目可用 `libgpiod`）

### 1.3 RV1126B 的 GPIO 编号算法【原文 + ✅实测】

Rockchip Pin ID = **控制器(bank) + 端口(port) + 索引(pin)**：
- 每个 bank 有 32 个引脚，端口 A/B/C/D 对应 0/8/16/24，索引 0~7
- **编号 = bank×32 + 端口偏移 + pin**

举例 **GPIO3_A7**：
```
GPIO3 控制器最小编号 = 3×32 = 96
端口 A 偏移 = 0
索引 = 7
→ 引脚号 = 96 + 0 + 7 = 103
```

【✅实测】板端 `/sys/class/gpio/` 下确有 8 个 gpiochip，与手册完全一致：

```
gpiochip0   base=0   label=gpio0    ← GPIO0
gpiochip32  base=32  label=gpio1    ← GPIO1
gpiochip64  base=64  label=gpio2    ← GPIO2
gpiochip96  base=96  label=gpio3    ← GPIO3  （本实验的 GPIO3_A7=103 归它管）
gpiochip128 base=128 label=gpio4
gpiochip160 base=160 label=gpio5
gpiochip192 base=192 label=gpio6
gpiochip224 base=224 label=gpio7
```

`ls /dev/gpiochip*` 也确认有 `gpiochip0`~`gpiochip7`（character device 接口可用）。

---

## 2. 实验操作：GPIO 输入/输出测试【原文 + ✅实测】

### 2.0 选哪个引脚

手册选 **GPIO3_A7（编号 103）**，理由：**出厂系统里这个引脚没被其他外设占用，默认就是 GPIO 状态**，最适合做实验。

【✅实测】我擅自导出测试了一下：初始未导出状态；`echo 103 > export` 后 `gpio103` 目录正常生成，四个属性齐全（direction=in / value=0 / active_low=0 / edge=none），`echo 103 > unexport` 后正常释放。**说明引脚确实空闲可用**。我已帮你释放，你从干净状态开始即可。

⚠️ 操作对象在 **板端**，命令全部在板子的串口/SSH 终端敲，不是在 Ubuntu。

### 2.1 导出引脚

```bash
# TARGET（板端）
cd /sys/class/gpio
echo 103 > export          # 导出 GPIO3_A7
ls                          # 应看到多出 gpio103/ 目录
```

反向操作（实验结束释放）：
```bash
echo 103 > unexport         # 取消导出，gpio103 目录消失
```

### 2.2 认识四个属性文件

进入 `cd /sys/class/gpio/gpio103/`，关注四个文件：

| 文件 | 作用 |
|---|---|
| `direction` | 方向：读=当前模式；写 `out`=输出 / `in`=输入 |
| `value` | 输出模式：写 `0`=低电平 / `1`=高电平；输入模式：读=当前电平（0/1） |
| `active_low` | 极性翻转：默认 0；设为 1 则逻辑反转 |
| `edge` | 中断触发（须先设 `in`）：`none` / `rising`（上升沿）/ `falling`（下降沿）/ `both`（双边沿） |

### 2.3 输出模式测试（重点）

```bash
# TARGET
cd /sys/class/gpio/gpio103
echo out > direction        # 设为输出
echo 1 > value              # 输出高电平（3.3V）
echo 0 > value              # 输出低电平（0V）

# 回读确认（cat 出来应该和你写的一致）
cat direction              # out
cat value                  # 0 或 1
```

**怎么看效果**：手册用**万用表量 GPIO3_A7 引脚对地电压**——写 1 时应约 3.3V，写 0 时约 0V。没万用表的话，接个 LED + 限流电阻到该引脚也能看到亮灭。

### 2.4 输入模式测试（⚠️ 有烧芯片风险，谨慎）

```bash
# TARGET
cd /sys/class/gpio/gpio103
echo in > direction         # 设为输入
cat value                   # 读当前电平：0=低，1=高
```

**手册的测试方法**：外接一个 **3.3V 电源**到该引脚，读 `value` 应为 1；断开/接地读 0。

> ⚠️⚠️ **烧芯片警告（手册原文）**：操作前先查底板原理图确认引脚电压是 1.8V 还是 3.3V！**本实验的 GPIO3_A7 是 3.3V 引脚**，外接电压**绝对不能超过 3.3V**，否则烧毁芯片。没有把握就**跳过输入测试，只做输出测试**（输出测试断电安全）。

### 2.5 中断触发测试（可选）

```bash
echo in > direction
echo rising > edge          # 上升沿触发（或 falling / both）
# 外部给一个边沿信号后可通过 poll/中断方式检测（本实验手册未展开，了解概念即可）
echo none > edge            # 恢复非中断
```

---

## 3. 验收清单

| 步骤 | 预期 | ✅ 状态 |
|---|---|---|
| `echo 103 > export` | 生成 `/sys/class/gpio/gpio103/` | ✅ 实测通过 |
| 四个属性文件 | direction/value/active_low/edge 齐全 | ✅ 实测通过（in/0/0/none） |
| `echo out > direction; echo 1/0 > value` | 引脚电平变化（万用表量 3.3V/0V） | ⏳ 待你实测（需万用表/LED） |
| `echo in > direction; cat value` | 外接 3.3V 读 1，接地读 0 | ⏳ 待你实测（⚠️注意电压） |
| `echo 103 > unexport` | gpio103 目录消失 | ✅ 实测通过 |

---

## 4. 关键概念解析【补充】

### 4.1 为什么 sysfs 能操作硬件

`echo 1 > /sys/class/gpio/gpio103/value` 这条命令的内核路径：

```
用户 space: echo → write() 系统调用
   ↓
sysfs 文件系统 → 该属性文件的 store() 回调
   ↓
gpiolib → gpio_set_value() → 对应 GPIO 控制器驱动
   ↓
操作寄存器 → 引脚电平变化
```

**这就是第 3 章学到的"用户空间通过文件接口操作内核驱动"的又一次实践**——只不过这次驱动是内核现成的 GPIO 子系统，我们不用自己写 .ko。

### 4.2 编号 103 是怎么来的（背下来）

`GPIO3_A7 = 3×32 + 0(A) + 7 = 103`。以后看到任何 Rockchip 引脚都能自己算：
- `GPIO0_C5`（就是板上的 work LED!）= 0×32 + 16(C) + 5 = **21**（对应 dtsi 里 `&gpio0 RK_PC5`，实测 `/sys/class/leds/work`）
- `GPIO7_A7`（LCD 复位）= 7×32 + 0 + 7 = **231**

### 4.3 sysfs GPIO 的局限（了解即可）

- **无同步保护**：多进程同时操作同一引脚会打架
- **编号不稳定**：内核版本/驱动变化可能导致编号漂移
- **逐渐被弃用**：新项目用 character device (`/dev/gpiochipX`) + libgpiod

本实验用它是因为**直观、零代码**，适合第一次理解 GPIO。

---

## 5. 已知注意点【补充，实测经验】

- **本章不用编译**：别再去 make，所有操作都在板端 echo（和第 3 章区分开）
- **export 后再操作**：没导出的引脚没有 `gpio103/` 目录，直接写 value 会报错
- **电压匹配**：输入测试外接电源前必查原理图，3.3V 引脚绝对不能接 5V（立刻烧）
- **引脚占用**：选 GPIO3_A7 是因为它空闲；换别的引脚前先确认没被设备树里的外设占用（查 `dtsi` 里的 `gpios = ` 属性）
- **持久化**：sysfs 的导出状态和方向**断电丢失**，开机要重新 export——正式项目用设备树或 udev 规则固化

## 6. 待办清单

- [x] 手册内容提取 + 内核 API/GPIO chip/引脚空闲状态实测核对 ✅ 2026-11-27
- [ ] 板端做输出测试：export → out → 1/0，万用表量电压（或用 LED 看亮灭）
- [ ] （可选，谨慎）输入测试：外接 3.3V 读 value；**不确定电压就跳过**
- [ ] 完成后 unexport 释放引脚
- [ ] 把实测 value 结果发我，回填笔记

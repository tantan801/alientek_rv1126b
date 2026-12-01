# ATK-DLRV1126B 嵌入式驱动开发手册 第5章 — PWM子系统 & PWM 接口配置实验笔记

> **来源**（正点原子语雀）：[第五章 PWM子系统](https://alientek.yuque.com/nfzuim/tsl6qb/gv7gs86pyst7k39r)
> **整理日期**：2026-11-27　**标注**：【原文】=手册；【✅实测】=2026-11-27 板端/内核核对；【⚠️纠错】=手册与实际不符处
> **本章性质**：⚠️ 手册实验是 **改设备树 → 重编内核烧写 → 板端 sysfs 测试**。烧写是改变设备状态的操作，本笔记只给步骤，不做烧写。
> **前置**：✅ 第 3/4 章已完成；板端 `/sys/class/pwm/` 有 pwmchip0/1/2 ✅

---

## 0. 一句话看懂

PWM（脉宽调制）= 用数字信号的高电平占比（**占空比**）模拟出连续电压/功率，用来调 LED 亮度、电机转速。
本章做两件事：① 把某个 GPIO 引脚在设备树里**复用成 PWM 功能**；② 板端用 `echo` 操作 `/sys/class/pwm/` 输出 PWM 波形，示波器看结果。

---

## 1. PWM 基础【原文速记】

| 概念 | 含义 |
|---|---|
| 占空比 Duty Cycle | 一个周期内高电平时间 / 周期时间（百分比） |
| 周期 Period | 信号重复一次的时间（ns，sysfs 单位） |
| 频率 Frequency | 1/周期（Hz） |

- 50% 占空比 = 高低各半 → 平均电压 = 电源电压一半
- 应用：电机调速、LED 调光、音频合成、开关电源、温度控制

---

## 2. PWM 子系统【原文速记】

Linux PWM 子系统 = 内核对定时器/PWM 硬件的抽象，特点：
- **多通道**：每个 PWM 控制器有多路独立通道
- **设备树绑定**：引脚复用、时钟、频率范围都在 dts 里描述
- **用户空间接口**：`/sys/class/pwm/`（本实验用）

组成：PWM 核心（framework+API）、PWM 控制器驱动、设备树绑定、用户空间接口、时钟管理、中断处理。

---

## 3. 开发板 PWM 资源【原文 + ✅实测】

### 3.1 SoC 的 PWM 模块【原文】

RV1126B 有 **PWM0~PWM3** 四个模块：PWM0 八通道 CH0~7、PWM1 四通道 CH0~3、PWM2 八通道 CH0~7、PWM3 八通道（手册写 CH0~8）。设备树节点在 `kernel-6.1/arch/arm64/boot/dts/rockchip/rv1126b.dtsi`。

【⚠️纠错】手册 paragraph 里写"pwm1 对应 8 路通道"，但同段又说 PWM1 是四通道——**手册自身矛盾**。以 dtsi 实际节点为准，不要照抄数字。

### 3.2 板端 sysfs 现状【✅实测】

```bash
ls /sys/class/pwm/     # → pwmchip0  pwmchip1  pwmchip2
cat /sys/class/pwm/pwmchip*/npwm   # → 每个都是 1
```

【⚠️重要】手册说 **pwmchip1 对应 MIPI 屏幕背光**（dtsi 里 `&backlight { pwms = <&pwm0_8ch_2 0 25000 0>; }`，实测确认在 mipi1080x1920.dts）。**别拿背光那路做实验**，改它会导致屏幕变暗/黑屏。

【✅实测】内核 pinctrl 里已有 PWM1 的复用节点定义：
```
/proc/device-tree/pinctrl/pwm1/pwm1m0-ch3-pins
/proc/device-tree/pinctrl/pwm1/pwm1m0-ch2-pins
/proc/device-tree/pinctrl/pwm1/pwm1m1-ch3-pins
```
说明 GPIO 复用成 PWM 的 pinctrl 基础已经在内核里备好。

---

## 4. 实验步骤：GPIO 复用为 PWM + 输出波形【原文 + 纠错】

### 4.1 手册的做法（GPIO0_C7 复用到 PWM1_CH3）

手册原文步骤：
1. 在 `kernel/arch/arm64/boot/dts/rockchip/rv1126b-pinctrl.dtsi` 找 GPIO0_C7 复用成 PWM 功能的节点
2. 在 `kernel/arch/arm64/boot/dts/rockchip/rv1126b-alientek.dtsi` **文件末尾追加**一段节点（把 GPIO0_C7 配成 pwm1m0-ch3）
3. 编译内核、烧录到开发板

⚠️【⚠️纠错】手册第 4.3 节又说"示波器接 **GPIO1_D2** 管脚测 PWM0 波形"——与 3.2 节的"GPIO0_C7 复用到 ch3"**前后矛盾**。原因：手册这段是从别的板子（RK3506）移植来的，引脚名没改干净。

**正确做法（磐石建议）**：不要盲信手册的引脚名，按这个原则自己定：
- 在 `rv1126b-pinctrl.dtsi` 里搜你实际要用的引脚（如 `GPIO0_C7`）对应的 `pwmXmY-chZ-pins` 节点名
- 设备树里 `pinctrl-0 = <&那个节点>;` + `pwms = <&pwmX Y period 极性>;`
- 测波形时示波器接的必须是**你配置的那一个引脚**

由于本节要改内核源码并烧写，**属于改变设备状态的操作**——请在理解 dtsi 后再做，且烧写前备份当前可用的 boot 分区/镜像。

### 4.2 编译内核（HOST）

```bash
# HOST（Ubuntu）
cd ~/atk_dlrv1126b_linux6.1_sdk
./build.sh kernel             # 单编内核 → rockdev/boot.img
# 然后按你平时的烧写方式把 boot.img 烧到板子
```

### 4.3 sysfs 操作 PWM（TARGET，板端）

```bash
# TARGET
cd /sys/class/pwm
ls                            # pwmchip0/1/2
cat pwmchip1/npwm             # 通道数

echo 0 > pwmchip1/export      # 导出通道 → 生成 pwmchip1/pwm0/
ls pwmchip1/

# 进导出后的目录（以导出的 pwmchip1/pwm0 为例）
cd pwmchip1/pwm0
echo normal   > polarity      # 极性：normal（普通）/ inversed（反转）；有些 SoC 不支持
echo 10000    > period        # 周期 = 10000 ns = 10 us
echo 5000     > duty_cycle    # 占空比 = 5000 ns = 5 us（=50%）
echo 1        > enable        # 使能输出

# 回读确认
cat period; cat duty_cycle; cat enable

# 关闭与释放
echo 0        > enable
cd .. && echo 0 > unexport
```

**属性文件说明**（手册原文）：
| 文件 | 作用 |
|---|---|
| `npwm`（pwmchipX 下） | 只读，该控制器有几路 PWM |
| `export` / `unexport` | 只写，导出/释放通道（写通道编号，对应生成 pwm0/） |
| `polarity` | 极性 normal/inversed（部分 SoC 不支持） |
| `period` | 周期，单位 **ns** |
| `duty_cycle` | 高电平时间，单位 **ns**，须 ≤ period |
| `enable` | 0=禁止，1=使能；**配置完再使能** |

### 4.4 预期现象

示波器/逻辑分析仪接你配置的引脚与 GND：
- 周期 10us（频率 100kHz）
- 高电平 5us（占空比 50%）的方波

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| `ls /sys/class/pwm/` | pwmchip0/1/2 | ✅ 实测 |
| `cat npwm` | 每个为 1 | ✅ 实测 |
| 设备树追加节点 + 编译烧写 | 新 pwmchip 出现 | ⏳ 待你做（需烧写） |
| export → period/duty_cycle → enable | 无报错，回读一致 | ⏳ 待板测 |
| 示波器测波形 | 10us 周期 / 5us 高电平 | ⏳ 待板测（需示波器） |

---

## 6. 已知注意点【补充】

- **别动 pwmchip1 的背光**：那是 MIPI 屏背光，改了会黑屏
- **单位全是 ns**：period=10000 才是 10us，别写成 10
- **顺序**：先设 period → duty_cycle → 最后 enable；duty_cycle > period 会写失败
- **手册引脚名有移植残留**：以 dtsi 实际节点为准，示波器接你配置的那个引脚
- **烧写谨慎**：改内核需烧 boot.img，先备份能用的镜像

## 7. 待办清单

- [ ] 确认要用的引脚，在 dtsi 里找到对应 `pwmXmY-chZ-pins` 节点
- [ ] 修改 dtsi 追加节点 → `./build.sh kernel` → 烧写（谨慎）
- [ ] 板端 export → 设 period/duty_cycle → enable → 示波器测波形
- [ ] 把新出现的 pwmchip 号和波形读数发我，回填笔记

---

## 8. 深度解析：sysfs 命令背后的内核机制【对齐第 3 章规格】

> 第 3 章解析的是 `chrdevbase.c` 源码；本章是 sysfs 实验、没有用户写的 C 代码，所以解析对象换成**每条 echo 命令触发的内核链路**。函数名/行号来自本机内核源码树 `kernel-6.1` 与 `Documentation/ABI/testing/sysfs-class-pwm`（2026-11-27 核对）。

### 8.1 一条 echo 命令的完整数据通路

```
用户 echo "10000" > period
  → sysfs 属性 period 的 store 回调（内核函数）
  → PWM core：pwm_config(pwm, duty_ns, period_ns)
  → Rockchip PWM 控制器驱动：写周期/占空比计数寄存器
  → 硬件定时器按新参数计数 → 引脚上输出对应波形
```

**关键认知**：sysfs 不是"写了个文本文件"，而是**写文件触发一个内核函数调用**——这是理解所有 sysfs 实验的钥匙，和第 3 章 App 调 `write()` 最终进内核是同一个道理。

### 8.2 `echo 0 > export` 做了什么

内核 ABI 文档原文（本机核对）：
- `/sys/class/pwm/pwmchip<N>/`：每个被 probe 到的 PWM 控制器建一个目录，**N 是该 chip 的 base 号**
- `npwm`：该控制器支持的通道数（板端实测 pwmchip0/1/2 各为 1）
- `export`：写入的是**通道索引**，取值范围 `0 ~ npwm-1`

所以 `echo 0 > pwmchip1/export` = "把 pwmchip1 的第 0 号通道导出给用户态"，生成 `pwm0/` 子目录。

⚠️ 注意 `pwm0/` 是 **chip 内的通道号**，不是全局 PWM 号；不同 chip 导出后都叫 `pwm0`，别混淆——这和 i2c 的 `1-0014`（适配器号-地址）是同一种"两级编号"思想。

### 8.3 单位为什么是 ns：`period=10000` → 10us

| 你写的 | 内核收到 | 实际时间 | 效果 |
|---|---|---|---|
| `period=10000` | period_ns=10000 | 10000 ns = 10 us | 频率 1/10us = 100 kHz |
| `duty_cycle=5000` | duty_ns=5000 | 5000 ns = 5 us | 占空比 50% |
| `duty_cycle=2500` | duty_ns=2500 | 2.5 us | 占空比 25% |

sysfs 接口**统一用纳秒(ns)**，与具体 SoC 的时钟频率解耦——同一条命令在不同主频芯片上产生相同波形，这就是抽象层的价值。常见错误"写 10 以为是 10us"就是把单位当成了 us。

### 8.4 `duty_cycle ≤ period` 的约束

占空比 = duty_cycle / period，定义上高电平时间不能超过一个周期。内核 store 时会校验，`duty_cycle > period` 写入失败。这也是**先写 period 再写 duty_cycle** 的原因：否则默认 period 较小，先写大的 duty_cycle 可能被拒。

### 8.5 `polarity` normal / inversed

- `normal`：duty_cycle 期间输出高电平
- `inversed`：duty_cycle 期间输出低电平（有效电平翻转），用于适配"低电平点亮"的外接电路

部分 SoC 控制器不支持硬件极性翻转，写 inversed 会报错——以你板子回读为准。

### 8.6 为什么 `enable` 必须最后写

`enable=0`（默认）时控制器不输出，此时改 period/duty_cycle 不会在引脚上产生毛刺；若先 `enable=1` 再改参数，中间会出现不完整波形。标准顺序：

```
export → polarity → period → duty_cycle → enable
关闭时反过来：enable=0 → unexport
```

### 8.7 设备树 `pwms` 属性四参数拆解

```dts
pwms = <&pwm1 3 25000 0>;
```

| 参数 | 含义 |
|---|---|
| `&pwm1` | 引用哪个 PWM 控制器节点 |
| `3` | 该控制器的通道号（对应 pwmchipN 里 export 的数字） |
| `25000` | 默认周期，单位 ns（=25us=40kHz），对应 sysfs 的 period 初值 |
| `0` | 极性标志：0=normal，非 0=inversed（同 sysfs polarity） |

配合 `pinctrl-0 = <&pwm1m0-ch3-pins>;` 把引脚从 GPIO 复用成 PWM 功能——**设备树管"哪只脚、什么功能、默认参数"，sysfs 管"运行时改参数"**，两者不重复。

### 8.8 心智模型一句话

> PWM 子系统 = 内核把"定时器 + 引脚"打包成 `pwmchip/通道` 两级对象；sysfs 是遥控器：export 选通道、period/duty_cycle 定波形、enable 开关；设备树决定遥控器能控制哪只脚。

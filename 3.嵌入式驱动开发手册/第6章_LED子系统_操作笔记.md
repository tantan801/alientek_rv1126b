# ATK-DLRV1126B 嵌入式驱动开发手册 第6章 — LED子系统 & LED 控制实验笔记

> **来源**（正点原子语雀）：[第六章 LED子系统](https://alientek.yuque.com/nfzuim/tsl6qb/yshgue4095vsorxt)
> **整理日期**：2026-11-27　**标注**：【原文】=手册；【✅实测】=2026-11-27 板端/内核核对；【⚠️纠错】=手册与实际不符处
> **本章性质**：✅ **纯板端 sysfs 操作实验**，不写驱动、不编译。板载 1 个心跳 LED（work）+ 1 个电源指示灯

---

## 0. 一句话看懂

板子上有一颗 work LED（绿灯），出厂默认是**心跳灯**（heartbeat 触发器，随 CPU 负载闪烁）。本章就是教你怎么用 `echo` 改它的 `brightness`（亮/灭）和 `trigger`（触发模式）。

**和你的关联**：第 2 章 menuconfig 实验你禁用了 `CONFIG_LEDS_GPIO`——但当前板端 `/sys/class/leds/work` 还在（因为板子跑的是出厂内核，没烧你改编译的版本）。这个状态差异要理解清楚，见第 6 节。

---

## 1. LED 基础【原文速记】

- LED = 发光二极管，PN 结正向导通发光
- 关键参数：正向电压 2~3.6V、正向电流 10~30mA、亮度、颜色
- **必须串限流电阻**，否则过流烧坏
- 嵌入式 Linux 里通过 GPIO 控制 LED（GPIO 输出高 → 三极管导通 → LED 亮）

---

## 2. LED 子系统【原文速记】

内核 LED 子系统 = LED 设备的统一抽象层，隐藏硬件差异，暴露 sysfs 接口 + 触发模式。

| 组件 | 位置 | 作用 |
|---|---|---|
| LED 类驱动 | `drivers/leds/led-class.c` | 创建 LED 设备节点，统一接口 |
| LED 设备驱动 | `drivers/leds/`（如 `leds-gpio.c`） | 具体硬件控制 |
| 触发器 Triggers | `drivers/leds/led-triggers.c` | 定义 LED 行为模式（heartbeat/timer 等） |
| sysfs 接口 | `/sys/class/leds/<name>/` | brightness/trigger/delay_on/delay_off |
| 设备树 | `rv1126b-alientek.dtsi` | 描述 LED 用的 GPIO 和默认触发器 |

**内核配置**：menuconfig 里 `CONFIG_LEDS_GPIO`（就是第 2 章你实验的那个）、`CONFIG_LEDS_TRIGGER_HEARTBEAT` 等。

**常见触发器**：`none`（手动）、`heartbeat`（心跳，随负载）、`timer`（定时闪，配 delay_on/off）、`default-on`（常亮）、`mmc0`（存储活动）等。

---

## 3. 开发板 LED 设备【原文 + ✅实测】

### 3.1 硬件与设备树【原文】

底板有 1 个心跳 LED（丝印 LED，WORK_PWM_LED），GPIO 输出高 → 三极管导通 → LED 亮。

设备树 `kernel/arch/arm64/boot/dts/rockchip/rv1126b-alientek.dtsi` 里的节点（【✅实测】与内核源码逐字一致）：
```dts
leds: leds {
    compatible = "gpio-leds";
    work_led: work {
        gpios = <&gpio0 RK_PC5 GPIO_ACTIVE_HIGH>;
        linux,default-trigger = "heartbeat";
        pinctrl-names = "default";
        pinctrl-0 = <&work_leds_gpio>;
        status = "okay";
    };
};
```
- `&gpio0 RK_PC5` = GPIO0_C5 = 编号 **21**（0×32 + 16(C) + 5）
- `GPIO_ACTIVE_HIGH` = 高电平点亮
- `linux,default-trigger = "heartbeat"` = 默认心跳

⚠️【⚠️纠错】手册 3.1 节原理图写的是 `ATK-DLRK3506B V1.0.pdf`、核心板 `CLRK3506B`——这是 **RK3568 板子的文件名，移植残留**，你的 RV1126B 板原理图应是 `ATK-DLRV1126B V1.0.pdf`。不影响实验，别被带偏。

### 3.2 板端 LED 现状【✅实测】

```bash
ls /sys/class/leds/          # → work
cat /sys/class/leds/work/brightness      # → 0
cat /sys/class/leds/work/max_brightness  # → 1
cat /sys/class/leds/work/trigger         # → none,rfkill-any,...,[none] 或 [heartbeat]
```

【✅实测】`work` LED 存在，`max_brightness=1`（GPIO 控制的 LED 只有亮/灭两档，无亮度等级）。当前 trigger 状态以你 `cat` 为准。

⚠️【⚠️纠错】手册 3.4.1 节把 GPIO 型 LED 的亮度说反了："只有LED亮（brightness 等于 0）和 LED 灭（brightness 为非 0 正整数）"——**写反了！** 正确是：**brightness=0 → 灭，brightness=1（非0）→ 亮**。以实测为准。

---

## 4. 实验操作（TARGET，板端）【原文 + 补充】

```bash
# TARGET
cd /sys/class/leds/work

# ① 查看当前触发模式（方括号 [] 内是当前值）
cat trigger
# 例：none rfkill-any ... [heartbeat]  timer ...

# ② 切到手动模式（必须先切 none，否则 heartbeat 会覆盖你的 brightness 写入）
echo none > trigger

# ③ 手动控制亮灭
echo 1 > brightness     # 亮（GPIO 高电平，三极管导通）
echo 0 > brightness     # 灭

# ④ 呼吸/心跳效果（恢复默认）
echo heartbeat > trigger

# ⑤ 定时闪烁模式（timer）
echo timer > trigger
echo 500 > delay_on     # 亮 500 ms
echo 500 > delay_off    # 灭 500 ms
cat delay_on; cat delay_off

# ⑥ 恢复
echo none > trigger
```

**属性文件**（手册原文）：
| 文件 | 权限 | 作用 |
|---|---|---|
| `brightness` | 读写 | 0=灭，非0=亮（本板只有 0/1 两档） |
| `max_brightness` | 只读 | 最大亮度（本板=1） |
| `trigger` | 读写 | 触发模式，写模式名切换；`cat` 看全部支持模式 |
| `delay_on`/`delay_off` | 读写 | timer 模式下的亮/灭时长（ms） |

---

## 5. 验收清单

| 步骤 | 预期 | 状态 |
|---|---|---|
| `ls /sys/class/leds/` | work | ✅ 实测 |
| `max_brightness` | 1 | ✅ 实测 |
| `echo none > trigger; echo 1/0 > brightness` | LED 亮/灭（肉眼可见） | ⏳ 待你实测 |
| `echo heartbeat > trigger` | LED 心跳闪烁 | ⏳ 待你实测 |

---

## 6. 关键概念：和第 2 章 menuconfig 实验的关系【补充】

你可能疑惑：第 2 章把 `CONFIG_LEDS_GPIO` 禁用了，为什么 `/sys/class/leds/work` 还在？

**原因**：板子当前跑的是**出厂内核**（6.1.141，2026-04-25 编译），不是你改配置后重编的内核。你在 Ubuntu 里改的 `.config` 只是源码树配置，**没烧写到板子**。所以板端行为不变。

- 只有当你 `./build.sh kernel` 重编 + 烧写 boot.img 后，禁用 `LEDS_GPIO` 才会让 work LED 消失
- 这也是为什么第 2 章实验我标注"待板测/暂不需要烧写"——改配置 ≠ 改运行中的系统

**规则记住**：内核配置改动必须通过"重编+烧写"才能真正影响板端行为。

---

## 7. 已知注意点【补充】

- **先 `echo none > trigger` 再改 brightness**：否则 heartbeat 触发器会持续覆盖你的写入，看起来"没反应"
- **brightness 只有 0/1**：GPIO 型 LED 无亮度等级（手册此处有笔误，见 3.2）
- **手册原理图文件名是 RK3568 残留**：忽略，用 RV1126B 的 pdf
- **测试完可重启 QT**：出厂系统有 `/etc/init.d/S50systemui start`（第 7 章触摸测试后也用这个）

## 8. 待办清单

- [ ] 板端 `echo none > trigger` → `echo 1/0 > brightness` 看 LED 亮灭
- [ ] `echo heartbeat > trigger` 恢复心跳
- [ ] （可选）`timer` 模式测 delay_on/off 闪烁
- [ ] 把实测现象发我，回填笔记

---

## 9. 深度解析：LED sysfs 背后的内核机制【对齐第 3 章规格】

> 函数名/行号来自本机内核 `kernel-6.1/drivers/leds/`（2026-11-27 核对）。

### 9.1 `echo 1 > brightness` 的完整调用链

```
echo 1 > /sys/class/leds/work/brightness
  → brightness_store()              [led-class.c:41]
  → led_set_brightness()            [led-class.c:61]
  → led_classdev->brightness_set 回调   ← leds-gpio 驱动注册
  → gpiod_set_value()               → 写 GPIO 数据寄存器
  → GPIO0_C5 输出高 → 三极管导通 → LED 亮
```

和 PWM 一样：**写 sysfs 文件 = 调用内核函数**，不是改普通文本。这条链把"应用层的一个 echo"一路追到"硬件引脚电平"，就是 LED 子系统的全部魔法。

### 9.2 trigger 是什么：一个"亮度提供者"的争抢机制

LED 子系统里亮度有两个来源：
- 用户手动写 `brightness`
- 触发器（trigger）通过定时器/事件周期性调用 brightness_set

`led_trigger_set()`（led-triggers.c:158）负责切换：切到新 trigger 时先调旧 trigger 的 `deactivate()`（:183），再调新的 `activate()`。

**这就是为什么必须先 `echo none > trigger`**：heartbeat 触发器有后台定时器周期性改 brightness，你写的值会立刻被覆盖，看起来"没反应"。`echo none` = 把 trigger 设为 NULL、停掉定时器，亮度才归你控制。

### 9.3 `max_brightness=1` 为什么只有亮/灭两档

`max_brightness_show()`（led-class.c:75）直接返回 `led_cdev->max_brightness`。本板 work LED 的 dtsi 节点没指定亮度上限，leds-gpio 驱动默认 `LED_FULL=1`——**GPIO 是数字输出，天生只有高/低两态**，所以 brightness 只有 0（灭）和 1（亮）。想要真正调光得用 PWM（第 5 章），不是 GPIO LED。这也印证了手册 3.4.1 节"brightness 写反"确实是笔误。

### 9.4 heartbeat / timer / default-on 的实现差别

| trigger | 谁改 brightness | sysfs 附加属性 |
|---|---|---|
| `none` | 只有用户写 | 无 |
| `heartbeat` | 内核定时器按 CPU 负载算闪烁频率 | 无 |
| `timer` | 内核定时器按固定周期翻转 | `delay_on` / `delay_off`（ms） |
| `default-on` | probe 时设为 max_brightness，之后不变 | 无 |

`echo 500 > delay_on` 是给 timer 的定时器设 500ms 高电平——和 heartbeat 的"随负载"是两套逻辑。多个 trigger 同时列在 `cat trigger` 里，方括号 `[]` 标出当前生效的那个。

### 9.5 心智模型一句话

> LED 子系统 = 把"GPIO + 三极管"包装成 `/sys/class/leds/<name>`；brightness 是手动开关，trigger 是自动驾驶员——想手动就得先把自动驾驶员请下车（`echo none > trigger`）。

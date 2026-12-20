# 4WD 麦克纳姆轮 FPV 智能小车完整升级实施方案书 v2.2（Yahboom 串口闭环适配版）

> **版本状态**：v2.2（已实物核实为 **Yahboom 亚博智能四路编码器电机驱动模块**，切换 UART1 115200 通信适配层并完成 `ChassisControl` 解耦与主机 12 项安全单测）  
> **安全准入原则**：在完成「第零章：实物准入核查」与「第七章：分级受控放行 SOP」测量记录前，**严禁直接接入 3S 30C 锂电整车满载上电**。

---

## 零、 v1 → v2 → v2.1 审计问题闭环总表（装车前必读）

本 v2.1 方案书针对 v1 与 v2.0 在三轮独立审计中暴露的硬件过流/过压隐患、GPIO 复位浮空、分压采样漏洞、双任务竞态及看门狗缺陷，进行了如下彻底闭环重构：

| 审计编号 | v1 原始隐患 / 失效路径 | v2 工程闭环整改措施 |
| :--- | :--- | :--- |
| **HW-01**<br>驱动板形态与板级降额 | 1. 未区分市面「16 针 PWM 直驱型」与「4 针串口闭环型」两种四路 AT8236 板；<br>2. 误将芯片首页峰值（4A/6A）当作四路同时连续工作能力（AT8236 V1.1 推荐工作条件为 **3.0A 连续 / 4.5A 峰值**）。 | 1. 设立实物准入门禁：核对 16 针 PWM/编码器接口、芯片丝印（`AT8236` vs `AT8236N`）、`R_ISEN` 与 `VREF` 接法，按 $I_{\text{trip}} = V_{\text{REF}} / (10 R_{\text{ISEN}})$ 实测单路硬件斩波阈值；<br>2. 按四路同时工作温升核定板级持续电流包络。 |
| **HW-02**<br>`PH2.0-6P` 端子过载 | 标准 JST `PH2.0` 额定仅 **2.0A（24AWG）**，无法长期反复承受 520 电机 `3.2A～4.5A` 堵转电流。 | **首选**将 2 根电机动力线（`M+/M-`）与 4 根编码器线物理分离，动力走独立端子（`KF301/XH2.54/VH3.96` 或 `20AWG` 直焊焊盘）；若受限于成品板 `PH2.0` 出口，强制启用 `config.h` 中的 `CONNECTOR_DERATE_2A_MODE = 1` 按 2A 最弱环节降额并加速卡滞切断。 |
| **HW-03**<br>总保险丝盲区与支路起火 | 1. `15A` 汽车插片保险丝在 135%（`20.25A`）下熔断时间长达 `0.75～600s`，**不能保护单路电机/芯片**，且 4kg 重载四轮齐起瞬态易误熔或欠保护；<br>2. `20AWG` 弱电 DC-DC 支路无独立过流保护；总开关未限定**直流分断能力**。 | 1. 明确总保险丝（距电池正极 `<5cm`，首调 `15A` / 重载按实测启动电流配 `15A～20A`）仅保护 `16AWG` 主干线束短路；单路过流完全由 `AT8236` 硬件斩波 + 固件双层卡滞锁止承担；<br>2. `20AWG` DC-DC 输入支路独立串接 **`3A` 插片/自恢复保险丝**；<br>3. 总开关强制要求 **DC 24V/32V $\ge 20\text{A}$** 直流额定（或直接插拔 `XT60`）。 |
| **HW-04**<br>再生制动 `VM` 泵升与 TVS/电容击穿 | 1. 减速时当 $D \cdot V_M < E_{\text{back}}$ 仍可能向 `VM` 反向泵升，且 `SMBJ15A`（钳位 24.4V）紧贴原 `25V` 电容上限；<br>2. 未限定 DC-DC 模块输入耐压；<br>3. 四路 PWM 同相导致母线电容纹波电流相干叠加。 | 1. 驱动运行期采用 **慢衰减（Slow Decay，`1 / 1-PWM`）**，整车 2~3J 动能由母线吸收，并在固件增加 **瞬态母线过压保护**（`rawVbat > 13.6V` 时减速制动改高阻滑行，降至 `13.2V` 恢复）；<br>2. 母线吸收升级为 **`2× 1000μF/35V` 低 ESR 电解 + `100nF/50V` 瓷片 + `SMBJ20A` 单向 TVS**（钳位 `32.4V < 35V < 36V < 40V`）；<br>3. 四路 PWM 采用 **90° 错相**（`hpoint = 0/256/512/768`）分散纹波电流峰值；DC-DC 输入耐压 **$\ge 36\text{V}$**。 |
| **HW-05**<br>线序、5V 上拉与双电源反灌 | 1. 6P 胶壳可插合不代表线序一致；<br>2. 编码器 `VCC` 接 `3.3V` 仍可能因驱动板预焊 `5V` 上拉电阻损坏 GPIO；<br>3. 单靠 `SS54` 不能证明外部 5V 与 USB `VBUS` 同时接入绝对安全。 | 1. 断电逐针核对 `M+/GND/VCC/A/B/M-`；<br>2. 接 ESP32 前悬空实测编码器 `A/B` 高电平严格 `≤ 3.3V`（若有板载 5V 上拉必须挑除）；<br>3. 确立 **USB 与外部 5V 物理二选一**规程（接电脑 USB 时拔开 `5V` 供电跳线或使用剪断 `VBUS` 红线的专用数据线）。 |
| **HW-06**<br>无保护板 3S 单节过放与 `P-` 接法 | 1. 仅测总压无法防范单节失衡过放；<br>2. 负极误接 `B-` 会旁路 BMS 保护板。 | 装车配 **`3S 30A` 均衡过放保护板（BMS）**，**动力地严格接 `P-`**（严禁接 `B-`，且平衡口负极为 `B-` 不得接入逻辑地）；`BB 响` 统一设 **`3.55V/片`**，软件预警 `10.80V`、切断 `10.50V`、复位恢复 **`10.95V`**。 |
| **FW-01 (P0)**<br>ISR 丢步与复位浮空 | 1. 高频编码器中断耗费 CPU 且存在 IRAM/丢步隐患；<br>2. ESP32 复位/烧录/卡死期间 IN 脚高阻浮空或保持最后 PWM 输出。 | 1. 编码器全面改用 **ESP32-S3 4 单元硬件 `PCNT`**（4x 正交解码 + `1μs` 硬件毛刺滤波），零中断占用；<br>2. 控制任务注册 **Task Watchdog**（`500ms` 超时硬件复位），任务栈升至 `6144B`；Stage 0 实测 IN 脚下拉，无则补焊 `10kΩ` 下拉。 |
| **FW-02 (P0)**<br>ADC 分压过压与下臂开路 | 1. `47k+10k` 在 TVS 32.4V 钳位下引脚达 `5.7V > 3.6V`；<br>2. 下臂 `10kΩ` 开路读数顶满，`<6.5V` 断线检测静默失效。 | 1. 分压比改为 **`100kΩ + 10kΩ`（11:1）**（32.4V 钳位下引脚仅 `2.95V < 3.6V`），固件 `VBAT_DIVIDER_RATIO = 11.00f`；<br>2. 新增**上下限断线检查**（`<6.50V` 或 `>14.50V` 均锁存故障码 `6`）；`BENCH_USB_NO_BATTERY_MODE` 仅编译期开启且遥测带标志位。 |
| **FW-03 (P0)**<br>并发写 PWM、急停锁存与看门狗下溢 | 1. 急停直接在 `loop()` 写 LEDC 与控制任务并发竞态；<br>2. `now - lastCmdMs` 无符号下溢误触发；<br>3. `E\n` 后 150ms 自动解锁，且 300ms 单级超时抖动即停车。 | 1. **PWM 单一写入者**：急停仅置位并 `xTaskNotifyGive` 亚毫秒唤醒控制任务切断；<br>2. **严格急停锁存**：`E\n` 锁存故障码 `7`，须手动点击解除并回中 5 帧；<br>3. 看门狗改有符号差值防下溢，升级为 **300ms 软超时刹停 + 1000ms 硬超时 DISARM**；首控端 IP 绑定（断联 1.5s 释放）。 |
| **FW-04 (P1)**<br>卡滞误报、饱和畸变与倒车顿挫 | 1. 绝对 ticks 判据在重载微速爬行误报故障；<br>2. 低电压单轮先饱和导致运动方向畸变；<br>3. 倒车转向过零跳变。 | 1. 改用 **相对速度判据**（目标速 `≥ 0.05 m/s` 且实测 `< 25%` 目标速）；<br>2. 增加四轮整体防饱和等比缩放、电压补偿及倒车转向过零平滑过渡；<br>3. 1024 真常高消除 49ns 低电平毛刺。 |
| **APP-01 & SOP**<br>双重死区与 SOP 纠偏 | 1. App 与固件重复死区导致实际死区膨胀至 ~15%；<br>2. Stage 1~3 测量供电、开漏判定及堵转时间口径与代码不符。 | 1. **死区仅保留固件一处**，App 透传原始摇杆值（HUD 显示端仍做滤波）；<br>2. 修正第 7 章 SOP：明确编码器 3.3V 供电来源、开漏判定改为 `≤3.4V`、堵转时间按越过阈值后 `240ms/800ms` 验收、Stage 4 增加 10 次合闸测试、Stage 5 记录电容温升。 |

---

## 一、 基础参数与四维极限电气包络（Worst-Case SOA）核算

### 1. 整车基础参数汇总

| 类别 | 参数项 | 设定规格 / 核算值 | 说明 |
| :--- | :--- | :--- | :--- |
| **底盘机械** | 驱动构型与轮径 | 4WD 麦克纳姆轮（俯视顶面 X 型），轮径 $D = 80\text{ mm}$（$R = 0.04\text{ m}$） | 单轮周长 $\pi D \approx 251.3\text{ mm}$ |
| | 轴距 / 轮距 | 前后轴距 $2l_x = 125\text{ mm}$，左右轮距 $2l_y = 190\text{ mm}$ | 几何旋转力臂 $L = l_x + l_y = 0.1575\text{ m}$ |
| | 预估总重与负载 | 整车 **2～4 kg**（含后期雷达 / 独立图传 / 传感器） | 按 4 kg 重载上限核算热耗与电流 |
| **动力电机** | 电机型号 | 4× **GM37-520**（DC 12V，320RPM，减速比 `1:30`） | 标称 12V 堵转 `3.2～3.5A`，**满电 12.6V 堵转 `3.7～4.5A`/路** |
| | 编码器规格 | 11 线 AB 相霍尔编码器（`3.3V` 供电，核查无 5V 上拉） | 4 倍频分辨率：$11 \times 4 \times 30 = \mathbf{1320\text{ 计数/圈}}$ |
| **供电电源** | 电池与保护 | 3S1P 11.1V 30C 2400mAh 锂电 + **3S 30A 逐节均衡过放保护板（BMS）** | 满电 $V_{\text{bat,max}} = 12.6\text{V}$；配平衡口 `BB 响`（`3.55V`/片）双重兜底 |
| **主控与驱动** | 主控板与环境 | **ESP32-S3-N16R8**（16MB Flash / 8MB OPI PSRAM，PlatformIO Arduino） | IO 严格 `3.3V`（绝对上限 `3.6V`）；板载 RGB 位于 `GPIO 48`（v1.1 板为 `38`） |
| | 驱动板准入规格 | **四路 AT8236 PWM 直驱驱动板**（4 颗独立芯片，独立动力端子优先） | AT8236 推荐连续 `3.0A` / 峰值 `4.5A`（极限 `6.0A`），耐压 `40V` |
| **通信与操控** | 网络与端口 | SoftAP `ESP32_S3_CAR`（`192.168.4.1`），UDP `8888` + HTTP `81` | 保持现有网络架构；本板 `ENABLE_CAMERA=0`，图传走独立 CAM 模块 |

### 2. `embedded-hardware-soa` 强制四维极限电气核验表

| SOA 维度 | 最坏极限工况计算（Worst-Case） | v2 硬件与控制保护边界 | 核验结论 |
| :--- | :--- | :--- | :--- |
| **① 瞬态峰值电流**<br>*(Stall & Reversal)* | • 单轮 12.6V 硬堵转：$I_{\text{stall}} \approx 3.7\text{～}4.5\text{A}$<br>• 按 AT8236 V1.1 手册：$I_{\text{trip}} = \frac{V_{\text{REF}}}{10 R_{\text{ISEN}}}$（如 $V_{\text{REF}}=3.3\text{V}, R_{\text{ISEN}}=0.11\,\Omega \Rightarrow 3.0\text{A}$；若用 `PH2.0` 建议配 $R_{\text{ISEN}}=0.15\,\Omega \Rightarrow 2.2\text{A}$）<br>• 换向反打：经固件 60ms 慢衰减过零互锁后，消灭 $2\times I_{\text{stall}}$ 尖峰 | • 单路靠 **AT8236 逐周期硬件斩波**（钳位 $\le 3.0\text{～}3.3\text{A} < 4.5\text{A}$ 推荐峰值）+ 固件 `240ms/800ms` 双层卡滞断电<br>• 主干配 `16AWG` 硅胶线 + 距电池 `<5cm` `15A/20A` 主保险丝；DC-DC 支路独立配 `3A` 保险丝 | **闭环通过**<br>需在 Stage 0 实测确认每路 $I_{\text{trip}}$ |
| **② 耐压与反电动势**<br>*($V_{\max} \ge 1.35 V_{\text{bat,max}}$)* | • 3S 满电 $12.6\text{V}$，`1.35x` 最低耐压红线：**$17.01\text{V}$**<br>• 重载急减速或 BMS 保护切断瞬态母线能量释放 | • **耐压阶梯对齐**：电池满电 `12.6V` < TVS `SMBJ20A` 关断 `20.0V`（击穿 `22.2V`、最大钳位 **`32.4V`**）< 储能电容 **`35V`** < 同步降压输入耐压 **`36V～40V`** < `AT8236` 极限耐压 **`40V`**<br>• ADC 分压 **`100kΩ+10kΩ`（`11:1`）**：`12.6V → 1.15V`，TVS 32.4V 钳位下引脚仅 **`2.95V < 3.6V`**；且固件对 `<6.5V` 与 `>14.5V` 双限判故障码 `6` | **闭环通过**<br>消除 `SMBJ15A` + `25V` 电容及 ADC 钳位过压隐患 |
| **③ 持续功耗与热降额**<br>*(Mecanum `1.8x` Scrub)* | • 4kg 直行单轮 `0.7～0.9A`；**麦轮持续横移（`1.8x` 摩擦倍增）单轮 `1.3～1.8A`**<br>• 单颗 AT8236 导通热耗：$P \approx 1.8^2 \times 0.5\,\Omega = 1.62\text{W}$（四路总计 `~6.5W`） | • 4 颗独立 SOP-8-EP 芯片分摊热量（$< 3.0\text{A}$ 推荐连续值），芯片顶面贴微型铝散热片并保持空气对流<br>• 动力线与编码器线分离（或启用 `2A` 端子软件降额模式） | **闭环通过**<br>Stage 5 实测芯片 `<85°C`、端子温升 `<+25°C` 放行 |
| **④ 供电轨隔离与抗跌落**<br>*(≥1.5x Rail Margin)* | • 数字 `5V` 轨峰值：ESP32-S3 Wi-Fi `0.45A` + 蜂鸣器/编码器/预留雷达与独立 CAM `0.85A` = **`1.30A`** | • 独立输入耐压 $\ge 36\text{V}$ 的 **`5V / 5A` DC-DC 稳压模块**（余量 **`3.8x`**）+ 逻辑端 `470μF/16V + 100nF` 就近储能<br>• 后续若加装树莓派 5 / RDK X5，从总开关后另拉第二路独立 5.1V/6A 降压 | **闭环通过**<br>强弱电分离、星型单点共地 |

---

## 二、 实物准入门禁与 v2 可靠设备清单（BOM）

### 1. Stage 0 实物准入红线（不满足则换件，禁止带病装车）

由于配件已备齐，动手焊接前请对照实物逐项核验以下 4 条红线：

1. **核对驱动板接口形态与限流电阻**：
   - 确认驱动板引出了 **8 个 PWM 输入脚（`M1~M4` 各 2 脚）和 8 个编码器输出脚（`E1~E4` 各 A/B）**。若板载有 STM32 且仅引出 `TX/RX/SDA/SCL`，属于串口闭环板，不可刷入本直驱固件。
   - 查看 4 颗驱动芯片丝印（`AT8236` 或 `AT8236N`）及芯片旁大封装采样电阻 `R_ISEN` 丝印（常见 `R100`=`0.10Ω`、`R150`=`0.15Ω`、`R050`=`0.05Ω`）：
     - 若 `R_ISEN` 处贴的是 **`0Ω` 跳线（丝印 `000`）**：**硬件限流已被厂家短接失效！严禁上电！** 必须改焊 `0.10Ω～0.15Ω / 1W`（2512 封装）采样电阻。
     - 若标准版 `AT8236` 的 `VREF` 脚直连 `5V` 且 `R_ISEN = 0.05Ω`，则 $I_{\text{trip}} = 5.0 / (10 \times 0.05) = 10\text{A}$（超过芯片 6A 极限，等同无限流！），必须将 `VREF` 分压至 `1.5V～2.0V` 或增大 `R_ISEN` 使实测 $I_{\text{trip}} \in [2.2\text{A}, 3.3\text{A}]$。
2. **核对电机动力端子（关闭 `PH2.0` 过热风险）**：
   - 若驱动板配有独立绿色螺钉端子（`KF301`）或 `XH2.54/VH3.96` 2P 动力座：电机 `M+/M-` 必须走独立动力座（`20AWG～22AWG`），编码器 4 线单独走 `PH2.0`。
   - 若驱动板仅有 `PH2.0-6P` 一体座：优先用镊子挑出电机 `M+/M-` 两根插针直接焊在驱动板背面对应的电机输出大焊盘上；若暂不改焊，**必须**将 `config.h` 中 `CONNECTOR_DERATE_2A_MODE` 设为 `1`。
3. **核对 DC-DC 模块芯片丝印（关闭 16V 击穿风险）**：
   - 查看 5V 降压板主芯片丝印：`XL4015`（耐压 36V）、`TPS5450`（耐压 36V）、`LM2596HV`（耐压 60V）、`MP1584EN`（耐压 28V，需配 `SMBJ18A`）均可；若为无丝印廉价航模 `2-3S UBEC`（常见 `MP2307` 耐压仅 `23V` 甚至 `16V`），必须更换为 **36V 输入耐压** 的 DC-DC 模块。
4. **核对 TVS 与母线电容耐压**：
   - 若手头备件是 v1 清单中的 `SMBJ15A` + `25V` 电解电容：**请更换为 `SMBJ20A`（或 `1.5KE22A / SMBJ24A`）+ `35V` 低 ESR 电解电容**后再做 3S 满电急减速测试。

### 2. v2 完整物料核对表（BOM）

| 序号 | 物料名称与推荐规格 | 数量 | 安全职责与审计整改说明 |
| :--- | :--- | :---: | :--- |
| **1** | **Yahboom 四路编码器电机驱动模块**（`65×56mm`，板载 MCU + 4×AT8236，UART1 `115200` 通信；核实独立 2P 口与板载电容耐压） | 1 块 | 内置防反接、逐周期硬件限流、TSD 过温与编码器采集；仅用 `TX/RX/GND` 三线连接 ESP32 |
| **2** | **主干熔断包**：`16AWG` 硅胶线 + 车用插片保险丝座（距电池正极 `<5cm`）+ **`15A` 与 `20A` 插片保险丝**各 3 片 | 1 套 | 保护主干线束与电池短路（首调用 `15A`，4kg 重载按实测启动电流选配） |
| **3** | **支路熔断包**：`20AWG` 硅胶线 + **`3A` 支路保险丝（或 30V/3A 自恢复保险丝）** | 1 套 | 独立保护较细的 DC-DC 输入支路，防止主保险丝未断而细线起火 |
| **4** | **直流大电流总开关**：额定 **DC 24V/32V $\ge 20\text{A}$** 开关（全供电路径走 XT60 防呆防反接；如需防打火改用 `XT90-S` 或 NTC 预充） | 1 个 | 严禁使用仅标 `AC 250V` 无直流分断能力的廉价小船型开关 |
| **5** | **宽压独立 DC-DC 降压模块**：输入 `9V～36V` → 输出 **`5.0V`（持续 $\ge 5\text{A}$）**（如 `TPS5450` / `XL4015`） | 1 块 | 输入耐压 $\ge 36\text{V}$，隔离电机拉低电压，专供主控与 5V 传感器 |
| **6** | **母线与逻辑储能吸收包**：<br>• `VM` 端：`1000μF / 35V` 低 ESR 电解电容 ×2 + `100nF / 50V` 瓷片电容 ×1 + **`SMBJ20A`（或 `1.5KE22A`）单向 TVS** ×1<br>• `5V` 端：`470μF / 16V` 低 ESR 电解电容 ×1 + `100nF` 瓷片电容 ×1 | 1 套 | 吸收减速/换向/BMS 切断时的母线能量尖峰（钳位 `<32.4V < 35V`），防止主控欠压复位 |
| **7** | **电池单节保护与监测包**：<br>• **3S 30A 锂电均衡过放保护板（BMS）**（或带保护板成品 3S 电池）<br>• 平衡口 **BB 响低压报警器**（设为 **`3.55V`/片**）+ 3S LiPo 专用平衡充电器 | 1 套 | 关闭无保护板 3S 电池单节失衡过放风险（`BB 响` 仅做声学辅助，停用必拔） |
| **8** | **电池总压 ADC 分压包**：`100kΩ` + `10kΩ`（1% 金属膜电阻）各 1 颗 + `100nF` 瓷片滤波电容 1 颗（注：Yahboom 板已内置驱动端下拉与防反接，不再需要 8 颗外置 `10kΩ` 下拉） | 1 套 | `11:1` 分压接入 `GPIO 1 (ADC1_CH0)`，TVS 钳位 32.4V 下仅 `2.95V < 3.6V`；双限断线锁止 |
| **9** | **声光告警外设**：`3.3V` 有源蜂鸣器模块（高电平触发，输入电流 `<15mA` 或带三极管驱动） | 1 个 | 故障锁止、采样异常、欠压实时声学告警 |

---

## 三、 双轨保护电气拓扑与 ESP32-S3-N16R8 零冲突引脚表

### 1. v2 电气连接拓扑图

```text
[3S 锂电池 11.1V/满12.6V + 3S 30A 逐节过放BMS] ──(平衡口)──> [BB响报警器 (设3.55V, 不用必拔)]
        │
        │ (16AWG 红线, 长度 < 5cm)
        ▼
  [15A/20A 主插片保险丝] ──> [DC 32V/20A 直流总开关 (或 XT60 主断路口)]
                                      │
        ┌─────────────────────────────┼──────────────────────────────┐
        │ (16AWG 动力主干)             │ (20AWG + 3A 支路保险丝!)      │ (电压采样高阻支路)
        ▼                             ▼                              ▼
  [就近并接于驱动板 VM/PGND:     [9~36V转5V/5A 宽压DC-DC]      [100kΩ ──┬── 10kΩ ── 单点GND]
   2×1000uF/35V + 100nF/50V           │ (先空载调准 5.05V)             │ (并 100nF 滤波电容)
   + SMBJ20A 单向TVS(阴极接VM+)]       │                              ▼
        │                             ▼ (USB烧录时断开此5V跳线!)  [ESP32-S3 GPIO 1 (ADC1_CH0)]
        ▼                       [并 470uF/16V + 100nF]         (<6.5V 或 >14.5V 立即锁死!)
 [Yahboom 四路驱动板 (蓝色DC5-12V端子)]  │
  ├── 4× 电机+编码器 (6P直插由板载3.3V供电; 动力优先走旁侧2P口)
  └── UART口: 仅连 TX/RX/GND 三线 (★严禁接5V线!) ──> [ESP32-S3 GPIO 17(TX)/18(RX)]
  
  ★ 星型共地铁律：BMS保护板负极(P-) ──(16AWG)──> 驱动板 PGND(-) 汇流点 <── 降压板 GND <── ESP32-S3 GND
    （严禁接电池本体 B- 旁路 BMS！平衡口负极为 B-，同样不得接入任何逻辑地！两板仅共 GND，严禁 5V 对接！）
```

### 2. 上电前必守 6 条防烧铁律

1. **断电逐针核对 6P 线序**：不同批次 GM37-520 尾线颜色顺序不同，常见顺序为 `M+(红) / GND(黑) / C1(黄) / C2(绿) / VCC(蓝) / M-(白)`，但也有镜像反序版！必须对照电机尾部 PCB 丝印与驱动板丝印逐针核通，**绝不按颜色盲插**。
2. **编码器 `3.3V` 供电与上拉核验**：编码器 `VCC` 统一接 `3.3V`。首次接入 ESP32 GPIO 前，先不插 GPIO 杜邦线，用独立 3.3V 稳压源或拔除外部 5V 跳线后由 USB 供电的 ESP32 3.3V 给编码器供电，转动车轮实测 `A/B` 排针高电平严格 **`≤ 3.4V`**（开漏无上拉型悬空接近 0V 属正常；若测出 `~5.0V`，说明驱动板上有接往 `5V` 的上拉电阻，必须移除！）。
3. **动力回流接 `P-` 且不走主控板**：电池组总负必须经过 BMS 保护板的 **`P-` 端**，再经 `16AWG` 主线直接进驱动板 `PGND`（或 WAGO 221 汇流排），再从汇流点单根引出逻辑 `GND` 到 DC-DC 与 ESP32-S3。严禁接 `B-` 旁路 BMS，且平衡口负极为 `B-`，不得接入逻辑地。
4. **USB 与外部 5V 严格二选一（全路径 XT60 防呆防反接）**：台式电源与电池供电路径统一走 XT60 防呆接头防反接；插电脑 USB 烧录或看日志时，**断开外部 5V 进入 ESP32-S3 `5V` 引脚的跳线**（或关闭总开关并确认无反灌）。保持仓库 `platformio.ini` 默认配置时，串口日志从标有 **`UART / COM`** 的 Type-C 口输出。
5. **TVS 与电解电容极性双人/复测核对**：单向 TVS（`SMBJ20A` / `1.5KE22A`）**带色环（阴极）接 `VM+`**，无色环端接 `PGND`（接反即等同主电源直接短路！）；`35V` 电解电容白条负极端接 `PGND`。
6. **麦轮俯视顶面严格呈 `X` 型**：从车顶向下俯视，四轮**最顶端可见滚子**斜向必须为：左前 `\`、右前 `/`、左后 `/`、右后 `\`（此时底面着地滚子呈菱形 `◇`）。

### 3. ESP32-S3-N16R8 极简零冲突引脚分配表（Yahboom 串口驱动板版）

> **禁区核验通过**：零占用 Octal PSRAM `35/36/37`、SPI Flash `26～32`、Strapping `0/3/45/46`、USB `19/20`、UART0 `43/44`；`ADC1` 避开 Wi-Fi 冲突的 `ADC2 (11～20)`。  
> **引脚全面释放**：改用 Yahboom 串口驱动板后，原 16 根直驱/编码器线全部省去（仅占 `GPIO 17/18` 两根 UART 线），释放全部 8 路 LEDC 与 14 个安全 GPIO 供后续传感器扩展。

| 分组 | 信号宏名 | GPIO | 硬件外设 / 电平安全说明 |
| :--- | :--- | :---: | :--- |
| **安全监测与声光** | `PIN_VBAT_ADC` | **GPIO 1** | `ADC1_CH0`（`100k+10k` 11:1 分压，`12.6V→1.15V`，32.4V 钳位下 `2.95V < 3.6V`；`<6.5V` 或 `>14.5V` 锁止） |
| | `PIN_BUZZER` | **GPIO 2** | `3.3V` 有源蜂鸣器控制（高电平鸣响，启动初态强制拉低） |
| | `PIN_ONBOARD_RGB` | **GPIO 48** | 板载 WS2812（DevKitC-1 v1.1 原厂板若不亮可改为 `38`） |
| **底盘 UART1 通信** | `PIN_DRV_UART_TX` | **GPIO 17** | 接驱动板 `RX`（`115200 8N1`，下发 `$pwm:M1,M2,M3,M4#` 与参数指令） |
| | `PIN_DRV_UART_RX` | **GPIO 18** | 接驱动板 `TX`（接收 10ms 周期 `$MTEP:m1,m2,m3,m4#` 脉冲增量；**严禁接 5V 电源线**） |
| **感知扩展预留** | `I2C_SDA` / `SCL` | **GPIO 8** / **9** | 预留 `TCA9548A` + `3×VL53L5CX` 激光复眼 + 9 轴 IMU |
| | `UART2 / 舵机预留` | **GPIO 4~7, 10~16** | 全部空闲可用（8 路 LEDC 已完全释放） |

---

## 四、 安全解锁状态机与双端向后兼容通信协议 v2（UDP 8888）

### 1. 车端三态安全状态机（彻底根除自启动与带杆飞车）

```text
                  ┌───────────────────────────────────────────────────────────┐
                  │         [FAULT_LATCHED 故障/急停锁死态]                    │
                  │  触发源: 堵转/闷流/极性反接/欠压(<10.5V)/采样断线(<6.5V或   │
                  │          >14.5V)/显式急停"E\n"(故障码7)                   │
                  │  动作: IN1=IN2=0 高阻断电 + 声光告警 + 永久锁存            │
                  └───────────────────────────┬───────────────────────────────┘
                                              │ 仅当收到 App 手动复位帧 "R\n"
                                              │ 且电压处于安全区间([10.95V, 14.5V])时退回待命!
                                              ▼
  (上电初始 / 1000ms硬超时) ───────────────> [DISARMED 待命未使能态]
                                              │ 电机保持 IN1=IN2=0 锁定;
                                              │ 必须连续收到 5 帧真实新鲜回中帧
                                              │ (thr=0, str=0, strafe=0, macro=0)
                                              ▼
                                     [ARMED 闭环使能运行态]
                                     (300ms软超时归零刹停仍保持ARMED; 过压>13.6V自动滑行)
```

### 2. UDP 8888 通信协议规范（100% 向后兼容旧版 4 字段）

| 方向与帧类型 | 协议格式 | 安全与兼容性规则 |
| :--- | :--- | :--- |
| **App → ESP32**<br>运动控制帧 | `C:<thr>,<str>,<light>,<mode>,<strafe>,<macro>\n`<br>• `thr`: `-100..100`（`+` 前进）<br>• `str`: `-100..100`（`+` 右转）<br>• `light`: `0/1`；`mode`: `0` 经济 / `1` 狂暴<br>• `strafe`: `-100..100`（`-` 左移，`+` 右移）<br>• `macro`: `0` 普通，`1` 左环绕，`2` 右环绕 | • 兼容旧版 4 字段 `C:t,s,l,m`（自动补 `strafe=0, macro=0`）；<br>• 绑定首控端 IP（断联 `1.5s` 自动释放），防第二台设备抢控；<br>• 同一轮 UDP 接收队列中若伴随收到 `E\n` 或 `R\n`，**当轮所有 `C:` 帧强制丢弃**。 |
| **App → ESP32**<br>显式急停帧 | `E\n`（点击 `急停 STOP` 或切后台时突发 3 帧） | **无条件放行（不受 IP 绑定限制）**；立即唤醒控制任务切断 PWM（`IN1=IN2=0`）并**锁存故障码 `7`（`MOTOR_FAULT_ESTOP`）**，必须手动点击解除后重新回中 5 帧方可使能。 |
| **App → ESP32**<br>故障复位帧 | `R\n`（点击顶部红色故障胶囊时突发 3 帧） | 仅在故障源已消除（含电压 `>= 10.95V` 且 `<= 14.50V`）时清除故障/急停锁存并退回 `DISARMED` 待命态（**绝不直接启动电机**）。 |
| **ESP32 → App**<br>状态遥测帧 | `T:<volt>,<rssi>,<faultCode>,<flags>\n`<br>• `0`: 正常；`1`～`4`: 四轮堵转/卡滞/极性反接<br>• `5`: 3S 电池欠压保护锁死<br>• `6`: 动力未接或分压上/下臂断线（`<6.5V` 或 `>14.5V`）<br>• **`7`: 显式急停锁定态（需手动解除）**<br>• `flags`（可选第 4 字段）：bit0=`BENCH` 调试模式，bit1=`ARMED` | 旧版 App 只读前 2/3 项完全兼容；新版 App 解析 `faultCode` 与 `flags` 驱动顶部红色告警胶囊与醒目 `BENCH` 调试角标。 |

---

## 五、 ESP32-S3 完整固件升级代码 (`firmware/esp32_car/`)

* 保持不变的文件：`firmware/platformio.ini`、`firmware/esp32_car/camera_stream.h`、`firmware/esp32_car/camera_stream.cpp`。
* 以下 **10 个完整源文件**（v2.2 Yahboom 串口闭环适配 + `ChassisControl` 深模块架构）已落地至 `firmware/esp32_car/` 并通过 `pio run` 与主机 12 项 C++17 安全单测。


### 1. `firmware/esp32_car/config.h`

```cpp
#pragma once
// ESP32-S3-N16R8 4WD 麦克纳姆轮 FPV 机甲遥控系统集中配置 (v2.2 Yahboom 串口闭环驱动板适配版)
// 硬件: 4x GM37-520 (12V 320RPM-i30, 11PPR霍尔) + 亚博 Yahboom 四路编码器电机驱动模块(AT8236/UART) + 3S 锂电(配BMS)

// ======================== 0. 调试与端子降额安全编译门禁 ========================
// 严禁在实车运行时开启! 设为 1 仅用于纯 USB 无电池桌面验证通信状态机(此时串口恒发 $pwm:0,0,0,0#)
#define BENCH_USB_NO_BATTERY_MODE  0

// 若电机动力线仍走板载 PH2.0-6P 一体座，保持 1 启用 2A 降额；
// 若已改走板上预留的独立 2P 动力口 (M1+/M1- 等) 且实测散热达标，可设为 0。
#define CONNECTOR_DERATE_2A_MODE   1

// Stage 3 单轮/四轮架空开环极性校准开关: 设为 1 时跳过 PID 闭环，直接按摇杆比例开环输出
#define OPEN_LOOP_CALIB_MODE       0

// ======================== 1. Wi-Fi SoftAP 与网络端口 ========================
#define AP_SSID                    "ESP32_S3_CAR"
#define AP_PASS                    "12345678"
#define AP_CHANNEL                 6
#define AP_MAX_CONN                4
#define AP_IP_ADDR                 192, 168, 4, 1
#define AP_GW_ADDR                 192, 168, 4, 1
#define AP_SUBNET_ADDR             255, 255, 255, 0

#define UDP_PORT                   8888
#define STREAM_HTTP_PORT           81
// 两级失联看门狗 (FW-F): 300ms 软超时归零速度柔和刹停(保持 ARMED), 1000ms 硬超时断电退回 DISARMED
#define CMD_SOFT_TIMEOUT_MS        300
#define CMD_HARD_TIMEOUT_MS        1000
// 首控端 IP 绑定释放超时 (FW-L): 断联超过 1.5s 自动释放绑定，避免重连卡死
#define UDP_CLIENT_BIND_TIMEOUT_MS 1500
#define ARM_NEUTRAL_FRAMES         5       // 待命态需连续收到 5 帧真实回中指令才解锁 ARMED
#define CONTROL_DEADZONE           8       // ±8% 中心死区 (仅固件侧唯一死区)
#define SERIAL_BAUD                115200

// ======================== 2. 底盘机械与编码器参数 ========================
#define WHEEL_DIAMETER_M           0.080f  // 80mm 麦克纳姆轮
#define WHEELBASE_M                0.125f  // 前后轴距 125mm
#define TRACK_WIDTH_M              0.190f  // 左右轮距 190mm
#define ENC_BASE_PPR               11      // 11 线霍尔编码器
#define MOTOR_GEAR_RATIO           30      // 减速比 1:30 (i30)
#define ENC_QUAD_MULT              4       // AB 相 4 倍频正交解码 (1320 ticks/rev)

// ======================== 3. Yahboom 四路编码器驱动板 UART1 通信引脚 ========================
// 铁律: 仅连 TX/RX/GND 三线! 严禁把驱动板 UART 口的 5V 与 ESP32 外部 DC-DC 5V 对接!
// 接线: ESP32 GPIO 17 (TX) -> 驱动板 RX; ESP32 GPIO 18 (RX) <- 驱动板 TX; 共 GND
#define PIN_DRV_UART_TX            17
#define PIN_DRV_UART_RX            18
#define DRV_UART_BAUD              115200
#define DRV_MTEP_TIMEOUT_MS        500     // 超过 500ms 未收到驱动板 $MTEP 回包时自动重发 $upload:0,1,0#

// 轮序: 0=FL(M1 左前), 1=FR(M2 右前), 2=RL(M3 左后), 3=RR(M4 右后)
// 装车极性校准（Stage 3 架空校准时，若某轮转向或编码器正负相反则改为 -1）
#define M1_DIR_SIGN                1
#define M2_DIR_SIGN                1
#define M3_DIR_SIGN                1
#define M4_DIR_SIGN                1

#define ENC1_DIR_SIGN              1
#define ENC2_DIR_SIGN              1
#define ENC3_DIR_SIGN              1
#define ENC4_DIR_SIGN              1

// ======================== 4. 闭环周期、任务看门狗与全向控制参数 ========================
#define CTRL_PERIOD_MS             20      // Core 1 独立 50Hz 确定性控制周期
#define CTRL_TASK_STACK_BYTES      6144    // 控制任务栈 (含 printf 浮点裕量)
#define CTRL_TASK_WDT_TIMEOUT_MS   500     // Task Watchdog 超时 (阻塞 500ms 触发硬件复位并立刻发停机帧)

#if CONNECTOR_DERATE_2A_MODE
  #define PWM_SAFE_LIMIT           0.68f   // PH2.0 2A 降额模式最大占空比上限 68%
  #define MAX_VX_MPS               0.72f   // 降额模式狂暴档最大前进线速度 (m/s)
  #define MAX_VY_MPS               0.52f   // 降额模式狂暴档最大横移线速度 (m/s)
  #define MAX_WZ_RADPS             2.80f   // 降额模式狂暴档最大旋转角速度 (rad/s)
  #define MAX_WHEEL_MPS            0.85f   // 单轮饱和线速度上限 (m/s)
#else
  #define PWM_SAFE_LIMIT           0.85f   // 独立 2P 动力端子模式最大占空比上限 85%
  #define MAX_VX_MPS               0.90f   // 狂暴档最大前进线速度 (m/s)
  #define MAX_VY_MPS               0.65f   // 狂暴档最大横移线速度 (m/s)
  #define MAX_WZ_RADPS             3.50f   // 狂暴档最大旋转角速度 (rad/s)
  #define MAX_WHEEL_MPS            1.05f   // 单轮饱和线速度上限 (m/s)
#endif

#define ECO_SPEED_SCALE            0.50f   // 经济模式限速比例 (50%)

// 目标环绕（Orbit）专属参数
#define ORBIT_TANGENT_MPS          0.40f   // 狂暴档环绕切向速度 (经济档自动×0.5)
#define ORBIT_RADIUS_M             0.55f   // 目标环绕中心距车体中心半径 (m)

// 三轴非对称斜坡限幅（平滑起步与减速）
#define ACCEL_VX_LIMIT             0.90f
#define DECEL_VX_LIMIT             2.00f
#define ACCEL_VY_LIMIT             0.65f
#define DECEL_VY_LIMIT             1.60f
#define ACCEL_WZ_LIMIT             3.20f
#define DECEL_WZ_LIMIT             5.00f

// 逐轮过零换向互锁参数（杜绝高速反打 2x 堵转电流冲击）
#define REVERSAL_HOLD_CYCLES       3       // 换向强制零激励/制动最少保持 3 周期 (60ms)
#define REVERSAL_SAFE_MPS          0.08f   // 实测轮速降至 0.08 m/s 以下才允许施加反向驱动

// 四轮独立速度闭环 PI + 前馈参数
#define PID_KFF                    0.82f
#define PID_KP                     0.50f
#define PID_KI                     1.50f
#define PID_INT_LIMIT              0.32f

// 三重电机故障锁死保护（160ms 滑动窗口相对速度判据，免疫微速爬行误报与编码器边界抖动）
#define STALL_WINDOW_CYCLES        8       // 8 周期 (160ms) 滑动窗口
#define STALL_MIN_TARGET_MPS       0.05f   // 仅当目标轮速 >= 0.05 m/s 时执行卡滞监测
#define STALL_SPEED_RATIO          0.25f   // 窗口实测平均速度 < 目标速度 × 25% 判定为未有效转动
#define STALL_HIGH_PWM_RATIO       0.32f   // 高占空比快速堵转监测阈值 (32%)
#define STALL_HIGH_CONFIRM_CYCLES  12      // 高占空比卡死 240ms 立即四轮同步断电锁存
#define STALL_LOW_PWM_RATIO        0.15f   // 低占空比闷流卡滞监测阈值 (15%, 保护端子与绕组)
#define STALL_LOW_CONFIRM_CYCLES   40      // 低占空比卡滞 800ms 同步断电锁存
#define POLARITY_FAULT_PWM_RATIO   0.25f   // 极性反接自检阈值 (25%)
#define POLARITY_FAULT_MIN_MPS     0.10f   // 实测反向速度超过 0.10 m/s
#define POLARITY_CONFIRM_CYCLES    8       // 连续 160ms 正反馈反转立即锁死防暴冲

// ======================== 5. 外设与 3S 锂电采样/欠压/过压保护 ========================
#define PIN_ONBOARD_RGB            48      // DevKitC-1 板载 WS2812 RGB（v1.1 板可改为 38）
#define PIN_HEADLIGHT              -1      // 外接车灯 MOSFET 引脚（-1 未接）
#define PIN_BUZZER                 2       // 3.3V 有源蜂鸣器（高电平响；未接设为 -1）
#define PIN_VBAT_ADC               1       // ADC1_CH0，100kΩ+10kΩ (11.0:1) 分压采样
#define VBAT_DIVIDER_RATIO         11.00f  // (100 + 10) / 10 = 11.00 (TVS 32.4V 钳位下引脚仅 2.95V)

// 上下限采样断线锁止: <6.5V 判未接动力/上臂断线; >14.5V 判下臂 10kΩ 开路!
#define VBAT_SENSOR_MIN_V          6.50f
#define VBAT_SENSOR_MAX_V          14.50f
#define VBAT_SENSOR_FAULT_CYCLES   10      // 连续 200ms 越界锁存故障码 6

// 母线瞬态过压回退 (P1-3): 减速回灌超过 13.6V 时改零激励滑行，<= 13.2V 恢复
#define VBAT_REGEN_OVERVOLT_V      13.60f
#define VBAT_REGEN_RECOVER_V       13.20f

// 兼顾无保护板单节压差余量的保守 3S 阈值（装车仍强烈建议配 3S 逐节 BMS）
#define VBAT_NOMINAL_V             11.10f
#define VBAT_WARN_V                10.80f  // 3.60V/片 间歇声光预警
#define VBAT_CUTOFF_V              10.50f  // 3.50V/片 强制欠压停机并永久锁存(不自动恢复!)
#define VBAT_RECOVER_V             10.95f  // 手动复位 R 允许放行的最低安全电压 (3.65V/片)
#define VBAT_CUTOFF_CYCLES         40      // 持续 0.8s 低于 10.50V 切断锁死

// ======================== 6. 图传开关（切换串口驱动板后 LEDC/GPIO 已全面释放，仍建议独立 CAM） ========================
#define ENABLE_CAMERA              0
```

### 2. `firmware/esp32_car/chassis_control.h`

```cpp
#pragma once
#include <cstdint>

enum MotorFault : uint8_t {
  MOTOR_FAULT_NONE        = 0,
  MOTOR_FAULT_STALL_FL    = 1,
  MOTOR_FAULT_STALL_FR    = 2,
  MOTOR_FAULT_STALL_RL    = 3,
  MOTOR_FAULT_STALL_RR    = 4,
  MOTOR_FAULT_LOW_VOLT    = 5,
  MOTOR_FAULT_VBAT_SENSOR = 6,  // 动力未接或电压分压上/下臂断路 (< 6.5V 或 > 14.5V)
  MOTOR_FAULT_ESTOP       = 7   // 显式急停锁定态 (需手动点击解除并回中解锁)
};

enum OrbitMacro : uint8_t {
  MACRO_NONE        = 0,
  MACRO_ORBIT_LEFT  = 1,
  MACRO_ORBIT_RIGHT = 2
};

enum ChassisAlertLevel : uint8_t {
  CHASSIS_ALERT_NONE = 0,
  CHASSIS_ALERT_LOW_VOLT_WARN,
  CHASSIS_ALERT_STALL_FAULT,
  CHASSIS_ALERT_LOW_VOLT_CUTOFF,
  CHASSIS_ALERT_SENSOR_OR_POWER_FAULT,
  CHASSIS_ALERT_ESTOP_LOCKED
};

enum WheelActuationMode : uint8_t {
  WHEEL_MODE_COAST = 0,          // IN1=0, IN2=0 高阻滑行/关断
  WHEEL_MODE_BRAKE_SLOW_DECAY,   // IN1=1, IN2=1 下管双导通内阻制动
  WHEEL_MODE_DRIVE_SLOW_DECAY    // 慢衰减闭环驱动 (1 / 1-PWM)
};

struct WheelCommand {
  WheelActuationMode mode = WHEEL_MODE_COAST;
  float dutyNorm = 0.0f;         // [-pwmSafeLimit, +pwmSafeLimit]
};

struct ChassisConfig {
  bool     benchMode              = false;
  bool     openLoopCalibMode      = false;

  int      controlDeadzone        = 8;
  uint8_t  armNeutralFrames       = 5;
  int32_t  cmdSoftTimeoutMs       = 300;
  int32_t  cmdHardTimeoutMs       = 1000;

  float    ctrlDtS                = 0.020f;
  float    wheelDiameterM         = 0.080f;
  float    wheelbaseM             = 0.125f;
  float    trackWidthM            = 0.190f;
  float    ticksPerRev            = 1320.0f;

  float    pwmSafeLimit           = 0.68f;
  float    maxVxMps               = 0.72f;
  float    maxVyMps               = 0.52f;
  float    maxWzRadps             = 2.80f;
  float    maxWheelMps            = 0.85f;
  float    ecoSpeedScale          = 0.50f;

  float    orbitTangentMps        = 0.40f;
  float    orbitRadiusM           = 0.55f;

  float    accelVxLimit           = 0.90f;
  float    decelVxLimit           = 2.00f;
  float    accelVyLimit           = 0.65f;
  float    decelVyLimit           = 1.60f;
  float    accelWzLimit           = 3.20f;
  float    decelWzLimit           = 5.00f;

  uint8_t  reversalHoldCycles     = 3;
  float    reversalSafeMps        = 0.08f;

  float    pidKff                 = 0.82f;
  float    pidKp                  = 0.50f;
  float    pidKi                  = 1.50f;
  float    pidIntLimit            = 0.32f;

  uint8_t  stallWindowCycles      = 8;     // <= kMaxStallWindow
  float    stallMinTargetMps      = 0.05f;
  float    stallSpeedRatio        = 0.25f;
  float    stallHighPwmRatio      = 0.32f;
  int      stallHighConfirmCycles = 12;
  float    stallLowPwmRatio       = 0.15f;
  int      stallLowConfirmCycles  = 40;
  float    polarityFaultPwmRatio  = 0.25f;
  float    polarityFaultMinMps    = 0.10f;
  int      polarityConfirmCycles  = 8;

  float    vbatSensorMinV         = 6.50f;
  float    vbatSensorMaxV         = 14.50f;
  int      vbatSensorFaultCycles  = 10;
  float    vbatRegenOvervoltV     = 13.60f;
  float    vbatRegenRecoverV      = 13.20f;
  float    vbatNominalV           = 11.10f;
  float    vbatWarnV              = 10.80f;
  float    vbatCutoffV            = 10.50f;
  float    vbatRecoverV           = 10.95f;
  int      vbatCutoffCycles       = 40;
};

struct ChassisInput {
  uint32_t nowMs           = 0;
  int32_t  encDelta[4]     = {0, 0, 0, 0};
  float    rawVbat         = 0.0f;
  float    cmdVx           = 0.0f;
  float    cmdVy           = 0.0f;
  float    cmdWz           = 0.0f;
  uint32_t neutralSeq      = 0;
  uint32_t lastCmdMs       = 0;
  bool     hasEverGotCmd   = false;
  bool     estopReq        = false;
  bool     manualResetReq  = false;
};

struct ChassisStepOutput {
  WheelCommand      wheel[4];
  float             wheelRpm[4]        = {0, 0, 0, 0};
  int               wheelPwmPct[4]     = {0, 0, 0, 0};
  float             filteredVbat       = 0.0f;
  bool              lowVoltWarn        = false;
  bool              softWatchdogActive = false;
  bool              hardWatchdogTripped = true;
  bool              regenOvervoltActive = false;
  bool              armed              = false;
  bool              moving             = false;
  bool              benchMode          = false;
  MotorFault        fault              = MOTOR_FAULT_NONE;
  ChassisAlertLevel alertLevel         = CHASSIS_ALERT_NONE;
  const char*       eventMessage       = nullptr;
};

class ChassisControl {
 public:
  static constexpr uint8_t kMaxStallWindow = 16;

  explicit ChassisControl(const ChassisConfig& cfg);

  void reset();

  static int applyDeadzoneRemap(int val, int deadzone);

  void mapJoystick(int throttle, int steering, int strafe,
                   bool turboMode, uint8_t macro,
                   float& outVx, float& outVy, float& outWz,
                   bool& outIsNeutral) const;

  void clampVelocity(float vxMps, float vyMps, float wzRadps,
                     float& outVx, float& outVy, float& outWz,
                     bool& outIsNeutral) const;

  ChassisStepOutput triggerImmediateEstop();
  ChassisStepOutput step(const ChassisInput& in);

  static const char* faultToString(MotorFault fault);

 private:
  void resetMotionStates();
  ChassisStepOutput buildCoastOutput(const char* eventMsg) const;

  ChassisConfig cfg_;
  float wheelCircumferenceM_ = 0.0f;
  float kinematicL_          = 0.0f;
  uint8_t windowLen_         = 8;

  float   rampVx_ = 0.0f;
  float   rampVy_ = 0.0f;
  float   rampWz_ = 0.0f;
  float   pidIntegral_[4]      = {0, 0, 0, 0};
  int     highStallCounter_[4] = {0, 0, 0, 0};
  int     lowStallCounter_[4]  = {0, 0, 0, 0};
  int     polarityCounter_[4]  = {0, 0, 0, 0};
  int8_t  activeWheelDir_[4]   = {0, 0, 0, 0};
  uint8_t reversalHoldCnt_[4]  = {0, 0, 0, 0};

  int32_t tickWindow_[4][kMaxStallWindow] = {};
  uint8_t winHead_ = 0;

  MotorFault activeFault_       = MOTOR_FAULT_NONE;
  bool       isArmed_           = false;
  uint32_t   lastSeenNeutralSeq_ = 0;
  uint8_t    freshNeutralCount_ = 0;

  float filteredVbat_        = 0.0f;
  bool  vbatInitialized_     = false;
  int   lowVoltCounter_      = 0;
  int   sensorFaultCounter_  = 0;
  bool  regenOvervoltActive_ = false;
  bool  prevHardWatchdog_    = false;
  bool  prevSoftWatchdog_    = false;
};
```

### 3. `firmware/esp32_car/chassis_control.cpp`

```cpp
#include "chassis_control.h"
#include <cmath>
#include <cstdlib>

namespace {

constexpr float kPi = 3.14159265358979323846f;

template <typename T>
inline T clampVal(T v, T lo, T hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float slewLimitAsym(float current, float target,
                           float accelLimit, float decelLimit, float dt) {
  float diff = target - current;
  bool isAccelerating = (current * target >= 0.0f) && (std::fabs(target) > std::fabs(current));
  float maxDelta = (isAccelerating ? accelLimit : decelLimit) * dt;
  if (diff > maxDelta)  return current + maxDelta;
  if (diff < -maxDelta) return current - maxDelta;
  return target;
}

}  // namespace

ChassisControl::ChassisControl(const ChassisConfig& cfg) : cfg_(cfg) {
  wheelCircumferenceM_ = kPi * cfg_.wheelDiameterM;
  kinematicL_ = (cfg_.wheelbaseM * 0.5f) + (cfg_.trackWidthM * 0.5f);
  windowLen_ = clampVal<uint8_t>(cfg_.stallWindowCycles, 1, kMaxStallWindow);
  reset();
}

void ChassisControl::reset() {
  resetMotionStates();
  winHead_ = 0;
  activeFault_ = MOTOR_FAULT_NONE;
  isArmed_ = false;
  lastSeenNeutralSeq_ = 0;
  freshNeutralCount_ = 0;
  filteredVbat_ = 0.0f;
  vbatInitialized_ = false;
  lowVoltCounter_ = 0;
  sensorFaultCounter_ = 0;
  regenOvervoltActive_ = false;
  prevHardWatchdog_ = false;
  prevSoftWatchdog_ = false;
}

void ChassisControl::resetMotionStates() {
  rampVx_ = rampVy_ = rampWz_ = 0.0f;
  for (int i = 0; i < 4; ++i) {
    pidIntegral_[i]      = 0.0f;
    highStallCounter_[i] = 0;
    lowStallCounter_[i]  = 0;
    polarityCounter_[i]  = 0;
    activeWheelDir_[i]   = 0;
    reversalHoldCnt_[i]  = 0;
    for (uint8_t k = 0; k < kMaxStallWindow; ++k) {
      tickWindow_[i][k] = 0;
    }
  }
}

int ChassisControl::applyDeadzoneRemap(int val, int deadzone) {
  val = clampVal(val, -100, 100);
  int a = std::abs(val);
  if (a <= deadzone) return 0;
  int span = 100 - deadzone;
  if (span <= 0) return 0;
  int mapped = ((a - deadzone) * 100 + (span / 2)) / span;
  mapped = clampVal(mapped, 1, 100);
  return (val > 0) ? mapped : -mapped;
}

void ChassisControl::mapJoystick(int throttle, int steering, int strafe,
                                 bool turboMode, uint8_t macro,
                                 float& outVx, float& outVy, float& outWz,
                                 bool& outIsNeutral) const {
  int thr = applyDeadzoneRemap(throttle, cfg_.controlDeadzone);
  int str = applyDeadzoneRemap(steering, cfg_.controlDeadzone);
  int stf = applyDeadzoneRemap(strafe, cfg_.controlDeadzone);

  float modeScale = turboMode ? 1.0f : cfg_.ecoSpeedScale;
  outVx = (thr / 100.0f) * cfg_.maxVxMps * modeScale;
  outVy = 0.0f;
  outWz = 0.0f;

  if (macro == MACRO_ORBIT_LEFT) {
    outVy = cfg_.orbitTangentMps * modeScale;
    outWz = -outVy / cfg_.orbitRadiusM;
  } else if (macro == MACRO_ORBIT_RIGHT) {
    outVy = -cfg_.orbitTangentMps * modeScale;
    outWz = -outVy / cfg_.orbitRadiusM;
  } else {
    outVy = -(stf / 100.0f) * cfg_.maxVyMps * modeScale;
    // 纯倒车转向过零平滑过渡 (FW-J)
    float wzSign = -1.0f;
    if (stf == 0 && thr < 0) {
      float revBlend = clampVal((float)(-thr) / 20.0f, 0.0f, 1.0f);
      wzSign = -1.0f + 2.0f * revBlend;
    }
    outWz = wzSign * (str / 100.0f) * cfg_.maxWzRadps * modeScale;
  }

  outIsNeutral = (thr == 0 && str == 0 && stf == 0 && macro == MACRO_NONE);
}

void ChassisControl::clampVelocity(float vxMps, float vyMps, float wzRadps,
                                   float& outVx, float& outVy, float& outWz,
                                   bool& outIsNeutral) const {
  outVx = clampVal(vxMps, -cfg_.maxVxMps, cfg_.maxVxMps);
  outVy = clampVal(vyMps, -cfg_.maxVyMps, cfg_.maxVyMps);
  outWz = clampVal(wzRadps, -cfg_.maxWzRadps, cfg_.maxWzRadps);
  outIsNeutral = (std::fabs(outVx) < 0.001f &&
                  std::fabs(outVy) < 0.001f &&
                  std::fabs(outWz) < 0.001f);
}

ChassisStepOutput ChassisControl::buildCoastOutput(const char* eventMsg) const {
  ChassisStepOutput out;
  for (int i = 0; i < 4; ++i) {
    out.wheel[i].mode = WHEEL_MODE_COAST;
    out.wheel[i].dutyNorm = 0.0f;
    out.wheelPwmPct[i] = 0;
  }
  out.filteredVbat = filteredVbat_;
  out.armed = isArmed_;
  out.moving = false;
  out.benchMode = cfg_.benchMode;
  out.fault = activeFault_;
  out.regenOvervoltActive = regenOvervoltActive_;
  out.eventMessage = eventMsg;

  if (activeFault_ == MOTOR_FAULT_VBAT_SENSOR) {
    out.alertLevel = CHASSIS_ALERT_SENSOR_OR_POWER_FAULT;
  } else if (activeFault_ == MOTOR_FAULT_LOW_VOLT) {
    out.alertLevel = CHASSIS_ALERT_LOW_VOLT_CUTOFF;
  } else if (activeFault_ == MOTOR_FAULT_ESTOP) {
    out.alertLevel = CHASSIS_ALERT_ESTOP_LOCKED;
  } else if (activeFault_ != MOTOR_FAULT_NONE) {
    out.alertLevel = CHASSIS_ALERT_STALL_FAULT;
  } else {
    out.alertLevel = CHASSIS_ALERT_NONE;
  }
  return out;
}

ChassisStepOutput ChassisControl::triggerImmediateEstop() {
  if (activeFault_ != MOTOR_FAULT_LOW_VOLT && activeFault_ != MOTOR_FAULT_VBAT_SENSOR) {
    activeFault_ = MOTOR_FAULT_ESTOP;
  }
  isArmed_ = false;
  freshNeutralCount_ = 0;
  resetMotionStates();
  return buildCoastOutput("[安全] 收到急停指令 -> 已立即切断输出并锁存 (MOTOR_FAULT_ESTOP)");
}

ChassisStepOutput ChassisControl::step(const ChassisInput& in) {
  ChassisStepOutput out;
  out.benchMode = cfg_.benchMode;
  const char* eventMsg = nullptr;

  // 1. 编码器增量与 160ms 滑动窗口净位移
  float actualMps[4] = {0, 0, 0, 0};
  int32_t windowNetTicks[4] = {0, 0, 0, 0};
  for (int i = 0; i < 4; ++i) {
    tickWindow_[i][winHead_] = in.encDelta[i];
    for (uint8_t k = 0; k < windowLen_; ++k) {
      windowNetTicks[i] += tickWindow_[i][k];
    }
    float revPerSec = ((float)in.encDelta[i] / cfg_.ticksPerRev) / cfg_.ctrlDtS;
    actualMps[i] = revPerSec * wheelCircumferenceM_;
    out.wheelRpm[i] = revPerSec * 60.0f;
  }
  winHead_ = (uint8_t)((winHead_ + 1) % windowLen_);

  // 2. 电池电压滤波、上下限采样断线锁止、瞬态过压回退与 3S 欠压永久锁存
  if (!vbatInitialized_) {
    filteredVbat_ = in.rawVbat;
    vbatInitialized_ = true;
  } else {
    filteredVbat_ = filteredVbat_ * 0.88f + in.rawVbat * 0.12f;
  }
  out.filteredVbat = filteredVbat_;

  if (in.rawVbat > cfg_.vbatRegenOvervoltV) {
    regenOvervoltActive_ = true;
  } else if (in.rawVbat <= cfg_.vbatRegenRecoverV) {
    regenOvervoltActive_ = false;
  }
  out.regenOvervoltActive = regenOvervoltActive_;

  bool lowVoltWarn = false;
  if (!cfg_.benchMode) {
    if (filteredVbat_ < cfg_.vbatSensorMinV || filteredVbat_ > cfg_.vbatSensorMaxV) {
      lowVoltCounter_ = 0;
      if (++sensorFaultCounter_ >= cfg_.vbatSensorFaultCycles) {
        sensorFaultCounter_ = cfg_.vbatSensorFaultCycles;
        if (activeFault_ != MOTOR_FAULT_VBAT_SENSOR) {
          activeFault_ = MOTOR_FAULT_VBAT_SENSOR;
          isArmed_ = false;
          freshNeutralCount_ = 0;
          resetMotionStates();
          eventMsg = "[保护] 动力未接或分压上/下臂断线，已锁止驱动!";
        }
      }
    } else {
      sensorFaultCounter_ = 0;
      if (filteredVbat_ < cfg_.vbatWarnV) {
        lowVoltWarn = true;
      }
      if (filteredVbat_ < cfg_.vbatCutoffV) {
        if (++lowVoltCounter_ >= cfg_.vbatCutoffCycles) {
          lowVoltCounter_ = cfg_.vbatCutoffCycles;
          if (activeFault_ != MOTOR_FAULT_LOW_VOLT) {
            activeFault_ = MOTOR_FAULT_LOW_VOLT;
            isArmed_ = false;
            freshNeutralCount_ = 0;
            resetMotionStates();
            eventMsg = "[保护] 3S 电池欠压锁死，请立即停机充电!";
          }
        }
      } else {
        lowVoltCounter_ = 0;
      }
    }
  }

  // 3. 显式急停与两级看门狗失联检查 (有符号差值防无符号下溢)
  float cmdVx = in.cmdVx;
  float cmdVy = in.cmdVy;
  float cmdWz = in.cmdWz;

  if (in.estopReq) {
    if (activeFault_ != MOTOR_FAULT_LOW_VOLT && activeFault_ != MOTOR_FAULT_VBAT_SENSOR) {
      activeFault_ = MOTOR_FAULT_ESTOP;
    }
    isArmed_ = false;
    freshNeutralCount_ = 0;
    lastSeenNeutralSeq_ = in.neutralSeq;
    resetMotionStates();
    eventMsg = "[安全] 收到急停指令 -> 已锁存急停状态 (需手动解除)";
  }

  int32_t cmdAgeMs = (int32_t)(in.nowMs - in.lastCmdMs);
  if (cmdAgeMs < 0) cmdAgeMs = 0;

  bool hardWatchdogTripped = (!in.hasEverGotCmd) || (cmdAgeMs > cfg_.cmdHardTimeoutMs);
  bool softWatchdogActive  = (!hardWatchdogTripped) && (cmdAgeMs > cfg_.cmdSoftTimeoutMs);

  if (hardWatchdogTripped) {
    if (in.hasEverGotCmd && !prevHardWatchdog_ && (isArmed_ || std::fabs(rampVx_) > 0.01f)) {
      eventMsg = "[安全] 1000ms 硬超时失联触发，切断输出并退回待命态 (DISARMED)";
      prevHardWatchdog_ = true;
    }
    isArmed_ = false;
    freshNeutralCount_ = 0;
    lastSeenNeutralSeq_ = in.neutralSeq;
    cmdVx = cmdVy = cmdWz = 0.0f;
    resetMotionStates();
    prevSoftWatchdog_ = false;
  } else {
    prevHardWatchdog_ = false;
    if (softWatchdogActive) {
      if (!prevSoftWatchdog_ && isArmed_) {
        eventMsg = "[安全] 300ms 软超时触发，柔和刹停保持 ARMED";
        prevSoftWatchdog_ = true;
      }
      cmdVx = cmdVy = cmdWz = 0.0f;
    } else {
      prevSoftWatchdog_ = false;
    }
  }

  // 4. 手动复位请求处理
  if (in.manualResetReq && activeFault_ != MOTOR_FAULT_NONE) {
    bool powerSafeToClear = true;
    if (!cfg_.benchMode) {
      if (activeFault_ == MOTOR_FAULT_LOW_VOLT || activeFault_ == MOTOR_FAULT_VBAT_SENSOR) {
        powerSafeToClear = (filteredVbat_ >= cfg_.vbatRecoverV &&
                            filteredVbat_ <= cfg_.vbatSensorMaxV);
      } else {
        powerSafeToClear = (filteredVbat_ >= cfg_.vbatCutoffV &&
                            filteredVbat_ <= cfg_.vbatSensorMaxV);
      }
    }
    if (powerSafeToClear) {
      activeFault_ = MOTOR_FAULT_NONE;
      lowVoltCounter_ = 0;
      sensorFaultCounter_ = 0;
      isArmed_ = false;
      freshNeutralCount_ = 0;
      lastSeenNeutralSeq_ = in.neutralSeq;
      resetMotionStates();
      eventMsg = "[安全] 复位成功 -> 进入待命态(需摇杆回中解锁)";
    } else {
      eventMsg = "[拒绝复位] 当前电压未处于安全恢复区间，保持锁止!";
    }
  }

  // 5. DISARMED -> ARMED 连续新鲜回中帧握手
  if (activeFault_ == MOTOR_FAULT_NONE && !hardWatchdogTripped && !isArmed_) {
    bool cmdIsZero = (std::fabs(cmdVx) < 0.001f &&
                      std::fabs(cmdVy) < 0.001f &&
                      std::fabs(cmdWz) < 0.001f);
    if (cmdIsZero && in.neutralSeq != lastSeenNeutralSeq_) {
      lastSeenNeutralSeq_ = in.neutralSeq;
      if (++freshNeutralCount_ >= cfg_.armNeutralFrames) {
        isArmed_ = true;
        freshNeutralCount_ = cfg_.armNeutralFrames;
        eventMsg = "[安全] 连续收到新鲜回中帧，底盘已解锁使能 (ARMED)";
      }
    } else if (!cmdIsZero) {
      freshNeutralCount_ = 0;
      lastSeenNeutralSeq_ = in.neutralSeq;
    }
  }

  // 6. 运动学逆解、过零换向互锁、防饱和畸变缩放、闭环 PI 与三重故障检测
  float outPwm[4] = {0, 0, 0, 0};
  bool isMoving = false;

  if (activeFault_ != MOTOR_FAULT_NONE || !isArmed_ ||
      (std::fabs(cmdVx) < 0.005f && std::fabs(cmdVy) < 0.005f && std::fabs(cmdWz) < 0.005f &&
       std::fabs(rampVx_) < 0.005f && std::fabs(rampVy_) < 0.005f && std::fabs(rampWz_) < 0.005f)) {
    for (int i = 0; i < 4; ++i) {
      out.wheel[i].mode = WHEEL_MODE_COAST;
      out.wheel[i].dutyNorm = 0.0f;
    }
    resetMotionStates();
  } else {
    rampVx_ = slewLimitAsym(rampVx_, cmdVx, cfg_.accelVxLimit, cfg_.decelVxLimit, cfg_.ctrlDtS);
    rampVy_ = slewLimitAsym(rampVy_, cmdVy, cfg_.accelVyLimit, cfg_.decelVyLimit, cfg_.ctrlDtS);
    rampWz_ = slewLimitAsym(rampWz_, cmdWz, cfg_.accelWzLimit, cfg_.decelWzLimit, cfg_.ctrlDtS);

    float wTarget[4];
    wTarget[0] = rampVx_ - rampVy_ - rampWz_ * kinematicL_; // FL
    wTarget[1] = rampVx_ + rampVy_ + rampWz_ * kinematicL_; // FR
    wTarget[2] = rampVx_ + rampVy_ - rampWz_ * kinematicL_; // RL
    wTarget[3] = rampVx_ - rampVy_ + rampWz_ * kinematicL_; // RR

    float maxAbsTarget = 0.0f;
    for (int i = 0; i < 4; ++i) {
      float a = std::fabs(wTarget[i]);
      if (a > maxAbsTarget) maxAbsTarget = a;
    }
    if (maxAbsTarget > cfg_.maxWheelMps) {
      float scale = cfg_.maxWheelMps / maxAbsTarget;
      for (int i = 0; i < 4; ++i) wTarget[i] *= scale;
    }

    MotorFault detectedFault = MOTOR_FAULT_NONE;
    bool brakingWheel[4] = {false, false, false, false};
    float uRaw[4] = {0, 0, 0, 0};

    for (int i = 0; i < 4; ++i) {
      if (std::fabs(wTarget[i]) < 0.015f) {
        pidIntegral_[i]      = 0.0f;
        highStallCounter_[i] = 0;
        lowStallCounter_[i]  = 0;
        polarityCounter_[i]  = 0;
        if (std::fabs(actualMps[i]) < cfg_.reversalSafeMps) {
          activeWheelDir_[i] = 0;
        }
        uRaw[i] = 0.0f;
        continue;
      }

      int8_t reqDir = (wTarget[i] > 0.0f) ? 1 : -1;

      if (activeWheelDir_[i] != 0 && reqDir != activeWheelDir_[i]) {
        reversalHoldCnt_[i] = cfg_.reversalHoldCycles;
        activeWheelDir_[i]  = 0;
        pidIntegral_[i]     = 0.0f;
      }

      if (reversalHoldCnt_[i] > 0 ||
          (activeWheelDir_[i] == 0 && (reqDir * actualMps[i] < -cfg_.reversalSafeMps))) {
        if (reversalHoldCnt_[i] > 0) reversalHoldCnt_[i]--;
        pidIntegral_[i]      = 0.0f;
        highStallCounter_[i] = 0;
        lowStallCounter_[i]  = 0;
        polarityCounter_[i]  = 0;
        uRaw[i]              = 0.0f;
        brakingWheel[i]      = true;
        continue;
      }

      activeWheelDir_[i] = reqDir;

      if (cfg_.openLoopCalibMode) {
        uRaw[i] = clampVal(wTarget[i] / cfg_.maxWheelMps, -cfg_.pwmSafeLimit, cfg_.pwmSafeLimit);
      } else {
        float err = wTarget[i] - actualMps[i];
        pidIntegral_[i] = clampVal(pidIntegral_[i] + err * cfg_.pidKi * cfg_.ctrlDtS,
                                   -cfg_.pidIntLimit, cfg_.pidIntLimit);
        float voltComp = (filteredVbat_ >= cfg_.vbatSensorMinV)
                             ? clampVal(cfg_.vbatNominalV / filteredVbat_, 0.85f, 1.25f)
                             : 1.0f;
        uRaw[i] = (cfg_.pidKff * wTarget[i] + cfg_.pidKp * err + pidIntegral_[i]) * voltComp;
      }
    }

    // 四轮整体防饱和畸变缩放 (FW-I)
    float maxAbsU = 0.0f;
    for (int i = 0; i < 4; ++i) {
      float a = std::fabs(uRaw[i]);
      if (a > maxAbsU) maxAbsU = a;
    }
    float pwmScale = (maxAbsU > cfg_.pwmSafeLimit) ? (cfg_.pwmSafeLimit / maxAbsU) : 1.0f;
    for (int i = 0; i < 4; ++i) {
      outPwm[i] = uRaw[i] * pwmScale;
    }

    // 三重故障检测 (相对速度判据 FW-D)
    for (int i = 0; i < 4; ++i) {
      if (brakingWheel[i] || std::fabs(wTarget[i]) < 0.015f) continue;

      float absPwm = std::fabs(outPwm[i]);
      float windowAvgMps =
          ((std::fabs((float)windowNetTicks[i]) / cfg_.ticksPerRev) /
           ((float)windowLen_ * cfg_.ctrlDtS)) *
          wheelCircumferenceM_;
      float absTargetMps = std::fabs(wTarget[i]);

      if (absPwm >= cfg_.polarityFaultPwmRatio &&
          (outPwm[i] * actualMps[i] < 0.0f) &&
          std::fabs(actualMps[i]) >= cfg_.polarityFaultMinMps) {
        if (++polarityCounter_[i] >= cfg_.polarityConfirmCycles) {
          detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
          eventMsg = "[保护] 触发极性反接正反馈反转，四轮已高阻断电并永久锁存!";
        }
      } else {
        polarityCounter_[i] = 0;
      }

      if (absTargetMps >= cfg_.stallMinTargetMps &&
          windowAvgMps < absTargetMps * cfg_.stallSpeedRatio) {
        if (absPwm >= cfg_.stallHighPwmRatio) {
          if (++highStallCounter_[i] >= cfg_.stallHighConfirmCycles) {
            detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
            eventMsg = "[保护] 触发大电流快速堵转，四轮已高阻断电并永久锁存!";
          }
        } else {
          highStallCounter_[i] = 0;
        }

        if (absPwm >= cfg_.stallLowPwmRatio) {
          if (++lowStallCounter_[i] >= cfg_.stallLowConfirmCycles) {
            detectedFault = (MotorFault)(MOTOR_FAULT_STALL_FL + i);
            eventMsg = "[保护] 触发低占空比持续卡滞过流，四轮已高阻断电并永久锁存!";
          }
        } else {
          lowStallCounter_[i] = 0;
        }
      } else {
        highStallCounter_[i] = 0;
        lowStallCounter_[i] = 0;
      }
    }

    if (detectedFault != MOTOR_FAULT_NONE) {
      activeFault_ = detectedFault;
      isArmed_ = false;
      freshNeutralCount_ = 0;
      resetMotionStates();
      for (int i = 0; i < 4; ++i) {
        outPwm[i] = 0.0f;
        out.wheel[i].mode = WHEEL_MODE_COAST;
        out.wheel[i].dutyNorm = 0.0f;
      }
    } else {
      for (int i = 0; i < 4; ++i) {
        if (brakingWheel[i]) {
          out.wheel[i].mode = regenOvervoltActive_ ? WHEEL_MODE_COAST : WHEEL_MODE_BRAKE_SLOW_DECAY;
          out.wheel[i].dutyNorm = 0.0f;
          isMoving = true;
        } else if (regenOvervoltActive_ &&
                   ((outPwm[i] * actualMps[i] < 0.0f) ||
                    (std::fabs(wTarget[i]) < std::fabs(actualMps[i])))) {
          out.wheel[i].mode = WHEEL_MODE_COAST;
          out.wheel[i].dutyNorm = 0.0f;
        } else {
          out.wheel[i].mode = WHEEL_MODE_DRIVE_SLOW_DECAY;
          out.wheel[i].dutyNorm = outPwm[i];
          if (std::fabs(outPwm[i]) > 0.02f) isMoving = true;
        }
      }
    }
  }

  for (int i = 0; i < 4; ++i) {
    out.wheelPwmPct[i] = (int)std::lround(outPwm[i] * 100.0f);
  }
  out.lowVoltWarn = lowVoltWarn;
  out.softWatchdogActive = softWatchdogActive;
  out.hardWatchdogTripped = hardWatchdogTripped;
  out.armed = isArmed_;
  out.moving = isMoving;
  out.fault = activeFault_;
  out.eventMessage = eventMsg;

  if (activeFault_ == MOTOR_FAULT_VBAT_SENSOR) {
    out.alertLevel = CHASSIS_ALERT_SENSOR_OR_POWER_FAULT;
  } else if (activeFault_ == MOTOR_FAULT_LOW_VOLT) {
    out.alertLevel = CHASSIS_ALERT_LOW_VOLT_CUTOFF;
  } else if (activeFault_ == MOTOR_FAULT_ESTOP) {
    out.alertLevel = CHASSIS_ALERT_ESTOP_LOCKED;
  } else if (activeFault_ != MOTOR_FAULT_NONE) {
    out.alertLevel = CHASSIS_ALERT_STALL_FAULT;
  } else if (lowVoltWarn) {
    out.alertLevel = CHASSIS_ALERT_LOW_VOLT_WARN;
  } else {
    out.alertLevel = CHASSIS_ALERT_NONE;
  }

  return out;
}

const char* ChassisControl::faultToString(MotorFault fault) {
  switch (fault) {
    case MOTOR_FAULT_NONE:        return "OK";
    case MOTOR_FAULT_STALL_FL:    return "STALL_FL";
    case MOTOR_FAULT_STALL_FR:    return "STALL_FR";
    case MOTOR_FAULT_STALL_RL:    return "STALL_RL";
    case MOTOR_FAULT_STALL_RR:    return "STALL_RR";
    case MOTOR_FAULT_LOW_VOLT:    return "LOW_VOLT";
    case MOTOR_FAULT_VBAT_SENSOR: return "NO_12V_OR_ADC_OPEN";
    case MOTOR_FAULT_ESTOP:       return "ESTOP_LOCKED";
    default:                      return "UNKNOWN";
  }
}
```

### 4. `firmware/esp32_car/yahboom_protocol.h`

```cpp
#pragma once
#include <cstddef>
#include <cstdint>
#include "chassis_control.h"

static constexpr int32_t YAHBOOM_PWM_MAX = 3600;

// 格式化四路 PWM 控制帧: "$pwm:M1,M2,M3,M4#" (benchMode=true 时物理锁死输出为 0)
int yahboomFormatPwmCommand(const WheelCommand wheel[4],
                            const int8_t dirSign[4],
                            float pwmSafeLimit,
                            bool benchMode,
                            char* outBuf,
                            size_t outSize);

// 格式化停止指令: "$pwm:0,0,0,0#"
int yahboomFormatStopCommand(char* outBuf, size_t outSize);

// 格式化开启 10ms 实时编码器脉冲增量回传指令: "$upload:0,1,0#"
int yahboomFormatUploadMtepCommand(char* outBuf, size_t outSize);

// 流式解析 Yahboom 驱动板串口回传的 "$MTEP:m1,m2,m3,m4#" 帧（抗粘包、半包、噪声前缀）
class YahboomMtepParser {
 public:
  void reset();
  // 每喂入一个字节，若完整解析出一帧 "$MTEP:m1,m2,m3,m4#" 则返回 true 并写入 outDelta[4]
  bool feedByte(uint8_t byte, int32_t outDelta[4]);

 private:
  static constexpr size_t kBufSize = 96;
  char   buf_[kBufSize] = {};
  size_t len_           = 0;
  bool   inFrame_       = false;
};
```

### 5. `firmware/esp32_car/yahboom_protocol.cpp`

```cpp
#include "yahboom_protocol.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

inline float clampFloat(float v, float lo, float hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int32_t clampI32(int32_t v, int32_t lo, int32_t hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

bool parseFourInts(const char* s, int32_t out[4]) {
  const char* p = s;
  for (int i = 0; i < 4; ++i) {
    while (*p == ' ' || *p == '\t') ++p;
    char* end = nullptr;
    long val = std::strtol(p, &end, 10);
    if (end == p) return false;
    out[i] = (int32_t)val;
    p = end;
    while (*p == ' ' || *p == '\t') ++p;
    if (i < 3) {
      if (*p != ',') return false;
      ++p;
    }
  }
  return (*p == '\0' || *p == '\r' || *p == '\n');
}

}  // namespace

int yahboomFormatPwmCommand(const WheelCommand wheel[4],
                            const int8_t dirSign[4],
                            float pwmSafeLimit,
                            bool benchMode,
                            char* outBuf,
                            size_t outSize) {
  if (outBuf == nullptr || outSize == 0) return 0;
  int32_t pwm[4] = {0, 0, 0, 0};

  if (!benchMode) {
    float limit = clampFloat(pwmSafeLimit, 0.0f, 1.0f);
    for (int i = 0; i < 4; ++i) {
      if (wheel[i].mode == WHEEL_MODE_DRIVE_SLOW_DECAY) {
        float d = clampFloat(wheel[i].dutyNorm, -limit, limit) * (float)dirSign[i];
        int32_t scaled = (int32_t)std::lround(d * (float)YAHBOOM_PWM_MAX);
        // 与原 10-bit pwm < 16 (~1.56%) 静区阈值对齐
        if (std::abs(scaled) < 56) {
          pwm[i] = 0;
        } else {
          pwm[i] = clampI32(scaled, -YAHBOOM_PWM_MAX, YAHBOOM_PWM_MAX);
        }
      } else {
        // WHEEL_MODE_COAST 与 WHEEL_MODE_BRAKE_SLOW_DECAY 均下发 0 停止
        pwm[i] = 0;
      }
    }
  }

  return std::snprintf(outBuf, outSize, "$pwm:%ld,%ld,%ld,%ld#",
                       (long)pwm[0], (long)pwm[1], (long)pwm[2], (long)pwm[3]);
}

int yahboomFormatStopCommand(char* outBuf, size_t outSize) {
  if (outBuf == nullptr || outSize == 0) return 0;
  return std::snprintf(outBuf, outSize, "$pwm:0,0,0,0#");
}

int yahboomFormatUploadMtepCommand(char* outBuf, size_t outSize) {
  if (outBuf == nullptr || outSize == 0) return 0;
  return std::snprintf(outBuf, outSize, "$upload:0,1,0#");
}

void YahboomMtepParser::reset() {
  len_ = 0;
  inFrame_ = false;
}

bool YahboomMtepParser::feedByte(uint8_t byte, int32_t outDelta[4]) {
  char c = (char)byte;
  if (c == '$') {
    inFrame_ = true;
    len_ = 0;
    return false;
  }
  if (!inFrame_) {
    return false;
  }
  if (c == '#') {
    buf_[len_] = '\0';
    inFrame_ = false;
    len_ = 0;
    if (std::strncmp(buf_, "MTEP:", 5) == 0) {
      return parseFourInts(buf_ + 5, outDelta);
    }
    return false;
  }
  if (len_ + 1 < kBufSize) {
    buf_[len_++] = c;
  } else {
    inFrame_ = false;
    len_ = 0;
  }
  return false;
}
```

### 6. `firmware/esp32_car/peripherals.h`

```cpp
#pragma once
#include <Arduino.h>

enum SafetyAlertLevel : uint8_t {
  ALERT_NONE = 0,
  ALERT_LOW_VOLT_WARN,
  ALERT_STALL_FAULT,
  ALERT_LOW_VOLT_CUTOFF,
  ALERT_SENSOR_OR_POWER_FAULT,
  ALERT_ESTOP_LOCKED
};

void headlightInit();
void headlightSet(bool on);
bool headlightIsOn();

void buzzerInit();
void peripheralsUpdateSafetyAlert(SafetyAlertLevel level, uint32_t tick50Hz);

void batteryInit();
float batterySampleRawVoltage();
void batterySetFilteredVoltage(float v);
float batteryReadVoltage();

int wifiGetClientRssi();
```

### 7. `firmware/esp32_car/peripherals.cpp`

```cpp
#include "peripherals.h"
#include "config.h"
#include <esp_wifi.h>
#include <esp_arduino_version.h>

static volatile bool g_lightState = false;
static uint8_t lastRgbR = 255, lastRgbG = 255, lastRgbB = 255;
static bool lastBuzzerOn = false;

static portMUX_TYPE g_vbatMux = portMUX_INITIALIZER_UNLOCKED;
static float g_filteredVbat = 0.0f;

static void writeRgbIfChanged(uint8_t r, uint8_t g, uint8_t b) {
#if PIN_ONBOARD_RGB >= 0
  if (r == lastRgbR && g == lastRgbG && b == lastRgbB) return;
  lastRgbR = r;
  lastRgbG = g;
  lastRgbB = b;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  rgbLedWrite(PIN_ONBOARD_RGB, r, g, b);
#else
  neopixelWrite(PIN_ONBOARD_RGB, r, g, b);
#endif
#else
  (void)r;
  (void)g;
  (void)b;
#endif
}

static void writeBuzzerIfChanged(bool on) {
#if PIN_BUZZER >= 0
  if (on == lastBuzzerOn) return;
  lastBuzzerOn = on;
  digitalWrite(PIN_BUZZER, on ? HIGH : LOW);
#else
  (void)on;
#endif
}

static void applyNormalHeadlight() {
  bool on = g_lightState;
  uint8_t level = on ? 180 : 0;
  writeRgbIfChanged(level, level, level);
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, on ? HIGH : LOW);
#endif
}

void headlightInit() {
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, LOW);
  pinMode(PIN_HEADLIGHT, OUTPUT);
#endif
  g_lightState = false;
  applyNormalHeadlight();
}

void headlightSet(bool on) {
  g_lightState = on;
#if PIN_HEADLIGHT >= 0
  digitalWrite(PIN_HEADLIGHT, on ? HIGH : LOW);
#endif
}

bool headlightIsOn() {
  return g_lightState;
}

void buzzerInit() {
#if PIN_BUZZER >= 0
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_BUZZER, OUTPUT);
  lastBuzzerOn = false;
#endif
}

void peripheralsUpdateSafetyAlert(SafetyAlertLevel level, uint32_t tick50Hz) {
  switch (level) {
    case ALERT_STALL_FAULT: {
      // 堵转/卡滞/极性故障: 红灯 + 蜂鸣器 5Hz 急促双闪鸣响
      bool phase = ((tick50Hz / 5) % 2) == 0;
      writeRgbIfChanged(phase ? 220 : 0, 0, 0);
      writeBuzzerIfChanged(phase);
      break;
    }
    case ALERT_LOW_VOLT_CUTOFF: {
      // 欠压锁死: 紫红灯 + 蜂鸣器 ~2Hz 持续告警
      bool phase = ((tick50Hz / 12) % 2) == 0;
      writeRgbIfChanged(phase ? 200 : 0, 0, phase ? 140 : 0);
      writeBuzzerIfChanged(phase);
      break;
    }
    case ALERT_SENSOR_OR_POWER_FAULT: {
      // 采样断线或未接 12V 动力电: 琥珀黄灯慢闪，蜂鸣器仅每 3 秒短提示 1 声避免桌面吵闹
      bool ledPhase = ((tick50Hz / 25) % 2) == 0;
      bool shortPip = (tick50Hz % 150) < 4;
      writeRgbIfChanged(ledPhase ? 180 : 0, ledPhase ? 90 : 0, 0);
      writeBuzzerIfChanged(shortPip);
      break;
    }
    case ALERT_ESTOP_LOCKED: {
      // 急停严格锁存: 绯红灯慢闪，蜂鸣器每 3 秒短提示 1 声
      bool ledPhase = ((tick50Hz / 15) % 2) == 0;
      bool shortPip = (tick50Hz % 150) < 4;
      writeRgbIfChanged(ledPhase ? 220 : 40, 0, 0);
      writeBuzzerIfChanged(shortPip);
      break;
    }
    case ALERT_LOW_VOLT_WARN: {
      // 低电量预警: 每 2 秒短鸣一次并闪橙光
      bool beep = (tick50Hz % 100) < 8;
      writeBuzzerIfChanged(beep);
      if (beep) {
        writeRgbIfChanged(200, 110, 0);
      } else {
        applyNormalHeadlight();
      }
      break;
    }
    case ALERT_NONE:
    default:
      writeBuzzerIfChanged(false);
      applyNormalHeadlight();
      break;
  }
}

void batteryInit() {
#if PIN_VBAT_ADC >= 0
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_VBAT_ADC, ADC_11db);
#endif
}

float batterySampleRawVoltage() {
#if PIN_VBAT_ADC < 0
  return 0.00f;
#else
  uint32_t mvSum = 0;
  for (int i = 0; i < 4; ++i) {
    mvSum += analogReadMilliVolts(PIN_VBAT_ADC);
  }
  return ((mvSum / 4.0f) / 1000.0f) * VBAT_DIVIDER_RATIO;
#endif
}

void batterySetFilteredVoltage(float v) {
  portENTER_CRITICAL(&g_vbatMux);
  g_filteredVbat = v;
  portEXIT_CRITICAL(&g_vbatMux);
}

float batteryReadVoltage() {
#if PIN_VBAT_ADC < 0
  return 0.00f;
#else
  portENTER_CRITICAL(&g_vbatMux);
  float v = g_filteredVbat;
  portEXIT_CRITICAL(&g_vbatMux);
  return v;
#endif
}

int wifiGetClientRssi() {
  wifi_sta_list_t staList;
  memset(&staList, 0, sizeof(staList));
  if (esp_wifi_ap_get_sta_list(&staList) == ESP_OK && staList.num > 0) {
    return (int)staList.sta[0].rssi;
  }
  return 0;
}
```

### 8. `firmware/esp32_car/motor.h`

```cpp
#pragma once
#include <Arduino.h>
#include "chassis_control.h"

struct MotorTelemetry {
  float      wheelRpm[4];         // FL, FR, RL, RR 实测转速 (RPM)
  int        wheelPwmPct[4];      // FL, FR, RL, RR 输出占空比 (-100 ~ +100)
  float      batteryVolt;
  bool       lowVoltWarn;
  bool       softWatchdogActive;  // 300ms 软超时减速保持中
  bool       watchdogTripped;     // 1000ms 硬超时触发
  bool       armed;               // 是否已完成回中握手处于使能态
  bool       moving;
  bool       benchMode;           // BENCH_USB_NO_BATTERY_MODE 是否启用
  MotorFault fault;
};

void motorInit();

// 显式急停锁止（仅通知控制任务亚毫秒内切断输出并锁存 MOTOR_FAULT_ESTOP）
void motorEmergencyDisarm();

// 新版 3-DOF + 宏指令入口（每次调用携带新鲜控制帧序号用于回中解锁握手）
void motorDriveMecanum(int throttle, int steering, int strafe, bool turboMode, uint8_t macro);

// 物理速度入口（供后续串口 / 类脑导航 / ROS2 直接调用）
void motorSetVelocity(float vxMps, float vyMps, float wzRadps);

// 响应 App 手动「复位」按钮：仅在安全前提满足时清故障退回 DISARMED 待命态（不直接启动电机）
void motorRequestFaultReset();

bool motorIsMoving();
bool motorIsArmed();
MotorFault motorGetFault();
const char* motorFaultToString(MotorFault fault);
void motorGetTelemetry(MotorTelemetry& out);
```

### 9. `firmware/esp32_car/motor.cpp`

```cpp
#include "motor.h"
#include "config.h"
#include "peripherals.h"
#include "yahboom_protocol.h"
#include <esp_task_wdt.h>

static constexpr int8_t MOTOR_DIR_SIGN[4] = {M1_DIR_SIGN, M2_DIR_SIGN, M3_DIR_SIGN, M4_DIR_SIGN};
static constexpr int8_t ENC_DIR_SIGN[4]   = {ENC1_DIR_SIGN, ENC2_DIR_SIGN, ENC3_DIR_SIGN, ENC4_DIR_SIGN};

struct SharedControl {
  float    targetVx        = 0.0f;
  float    targetVy        = 0.0f;
  float    targetWz        = 0.0f;
  uint32_t neutralFrameSeq = 0;
  uint32_t lastCmdMs       = 0;
  bool     hasEverGotCmd   = false;
  bool     estopReq        = false;
  bool     manualResetReq  = false;
  MotorTelemetry telem     = {};
};

static ChassisConfig makeChassisConfigFromMacros() {
  ChassisConfig c;
  c.benchMode              = (BENCH_USB_NO_BATTERY_MODE != 0);
  c.openLoopCalibMode      = (OPEN_LOOP_CALIB_MODE != 0);
  c.controlDeadzone        = CONTROL_DEADZONE;
  c.armNeutralFrames       = ARM_NEUTRAL_FRAMES;
  c.cmdSoftTimeoutMs       = CMD_SOFT_TIMEOUT_MS;
  c.cmdHardTimeoutMs       = CMD_HARD_TIMEOUT_MS;
  c.ctrlDtS                = CTRL_PERIOD_MS / 1000.0f;
  c.wheelDiameterM         = WHEEL_DIAMETER_M;
  c.wheelbaseM             = WHEELBASE_M;
  c.trackWidthM            = TRACK_WIDTH_M;
  c.ticksPerRev            = (float)(ENC_BASE_PPR * MOTOR_GEAR_RATIO * ENC_QUAD_MULT);
  c.pwmSafeLimit           = PWM_SAFE_LIMIT;
  c.maxVxMps               = MAX_VX_MPS;
  c.maxVyMps               = MAX_VY_MPS;
  c.maxWzRadps             = MAX_WZ_RADPS;
  c.maxWheelMps            = MAX_WHEEL_MPS;
  c.ecoSpeedScale          = ECO_SPEED_SCALE;
  c.orbitTangentMps        = ORBIT_TANGENT_MPS;
  c.orbitRadiusM           = ORBIT_RADIUS_M;
  c.accelVxLimit           = ACCEL_VX_LIMIT;
  c.decelVxLimit           = DECEL_VX_LIMIT;
  c.accelVyLimit           = ACCEL_VY_LIMIT;
  c.decelVyLimit           = DECEL_VY_LIMIT;
  c.accelWzLimit           = ACCEL_WZ_LIMIT;
  c.decelWzLimit           = DECEL_WZ_LIMIT;
  c.reversalHoldCycles     = REVERSAL_HOLD_CYCLES;
  c.reversalSafeMps        = REVERSAL_SAFE_MPS;
  c.pidKff                 = PID_KFF;
  c.pidKp                  = PID_KP;
  c.pidKi                  = PID_KI;
  c.pidIntLimit            = PID_INT_LIMIT;
  c.stallWindowCycles      = STALL_WINDOW_CYCLES;
  c.stallMinTargetMps      = STALL_MIN_TARGET_MPS;
  c.stallSpeedRatio        = STALL_SPEED_RATIO;
  c.stallHighPwmRatio      = STALL_HIGH_PWM_RATIO;
  c.stallHighConfirmCycles = STALL_HIGH_CONFIRM_CYCLES;
  c.stallLowPwmRatio       = STALL_LOW_PWM_RATIO;
  c.stallLowConfirmCycles  = STALL_LOW_CONFIRM_CYCLES;
  c.polarityFaultPwmRatio  = POLARITY_FAULT_PWM_RATIO;
  c.polarityFaultMinMps    = POLARITY_FAULT_MIN_MPS;
  c.polarityConfirmCycles  = POLARITY_CONFIRM_CYCLES;
  c.vbatSensorMinV         = VBAT_SENSOR_MIN_V;
  c.vbatSensorMaxV         = VBAT_SENSOR_MAX_V;
  c.vbatSensorFaultCycles  = VBAT_SENSOR_FAULT_CYCLES;
  c.vbatRegenOvervoltV     = VBAT_REGEN_OVERVOLT_V;
  c.vbatRegenRecoverV      = VBAT_REGEN_RECOVER_V;
  c.vbatNominalV           = VBAT_NOMINAL_V;
  c.vbatWarnV              = VBAT_WARN_V;
  c.vbatCutoffV            = VBAT_CUTOFF_V;
  c.vbatRecoverV           = VBAT_RECOVER_V;
  c.vbatCutoffCycles       = VBAT_CUTOFF_CYCLES;
  return c;
}

static HardwareSerial    g_drvSerial(1);
static YahboomMtepParser g_mtepParser;
static ChassisControl    g_chassis(makeChassisConfigFromMacros());
static SharedControl     g_ctrl;
static portMUX_TYPE      g_ctrlMux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t      g_ctrlTaskHandle = nullptr;

// ======================== Yahboom 四路驱动板 UART1 硬件 Adapter ========================
static void sendDriverRaw(const char* cmd) {
  if (cmd == nullptr) return;
  g_drvSerial.write((const uint8_t*)cmd, strlen(cmd));
}

static void sendDriverStopBurst() {
  char stopBuf[24];
  yahboomFormatStopCommand(stopBuf, sizeof(stopBuf));
  for (int i = 0; i < 3; ++i) {
    sendDriverRaw(stopBuf);
    delay(4);
  }
}

static void initDriverUart() {
  g_drvSerial.setRxBufferSize(512);
  g_drvSerial.begin(DRV_UART_BAUD, SERIAL_8N1, PIN_DRV_UART_RX, PIN_DRV_UART_TX);
  g_mtepParser.reset();

  // 启动/看门狗复位后第一毫秒立刻连发 3 帧急停，防止驱动板保持上一次 PWM
  sendDriverStopBurst();

  // 下发基础电机参数与编码器 10ms 实时增量上报 ($upload:0,1,0#)
  char cfgBuf[32];
  sendDriverRaw("$mtype:1#");
  delay(20);
  snprintf(cfgBuf, sizeof(cfgBuf), "$mphase:%d#", MOTOR_GEAR_RATIO);
  sendDriverRaw(cfgBuf);
  delay(20);
  snprintf(cfgBuf, sizeof(cfgBuf), "$mline:%d#", ENC_BASE_PPR);
  sendDriverRaw(cfgBuf);
  delay(20);
  snprintf(cfgBuf, sizeof(cfgBuf), "$wdiameter:%.3f#", WHEEL_DIAMETER_M * 1000.0f);
  sendDriverRaw(cfgBuf);
  delay(20);
  sendDriverRaw("$deadzone:0#");
  delay(20);

  char upBuf[24];
  yahboomFormatUploadMtepCommand(upBuf, sizeof(upBuf));
  sendDriverRaw(upBuf);
  delay(20);
  sendDriverStopBurst();
}

// 排空 UART1 接收缓冲，累加本 20ms 周期收到的所有 $MTEP 10ms 脉冲增量
static bool drainDriverEncoders(int32_t outDelta[4]) {
  for (int i = 0; i < 4; ++i) outDelta[i] = 0;
  bool gotFrame = false;
  int32_t frameDelta[4];

  while (g_drvSerial.available() > 0) {
    int ch = g_drvSerial.read();
    if (ch < 0) break;
    if (g_mtepParser.feedByte((uint8_t)ch, frameDelta)) {
      gotFrame = true;
      for (int i = 0; i < 4; ++i) {
        outDelta[i] += frameDelta[i] * (int32_t)ENC_DIR_SIGN[i];
      }
    }
  }
  return gotFrame;
}

static void applyWheelOutputs(const WheelCommand wheel[4]) {
  char cmdBuf[48];
  yahboomFormatPwmCommand(wheel, MOTOR_DIR_SIGN, PWM_SAFE_LIMIT,
                          (BENCH_USB_NO_BATTERY_MODE != 0), cmdBuf, sizeof(cmdBuf));
  sendDriverRaw(cmdBuf);
}

static SafetyAlertLevel mapAlertLevel(ChassisAlertLevel lvl) {
  switch (lvl) {
    case CHASSIS_ALERT_LOW_VOLT_WARN:         return ALERT_LOW_VOLT_WARN;
    case CHASSIS_ALERT_STALL_FAULT:           return ALERT_STALL_FAULT;
    case CHASSIS_ALERT_LOW_VOLT_CUTOFF:       return ALERT_LOW_VOLT_CUTOFF;
    case CHASSIS_ALERT_SENSOR_OR_POWER_FAULT: return ALERT_SENSOR_OR_POWER_FAULT;
    case CHASSIS_ALERT_ESTOP_LOCKED:          return ALERT_ESTOP_LOCKED;
    case CHASSIS_ALERT_NONE:
    default:                                  return ALERT_NONE;
  }
}

static void publishTelemetry(const ChassisStepOutput& out) {
  portENTER_CRITICAL(&g_ctrlMux);
  for (int i = 0; i < 4; ++i) {
    g_ctrl.telem.wheelRpm[i]    = out.wheelRpm[i];
    g_ctrl.telem.wheelPwmPct[i] = out.wheelPwmPct[i];
  }
  g_ctrl.telem.batteryVolt        = out.filteredVbat;
  g_ctrl.telem.lowVoltWarn        = out.lowVoltWarn;
  g_ctrl.telem.softWatchdogActive = out.softWatchdogActive;
  g_ctrl.telem.watchdogTripped    = out.hardWatchdogTripped;
  g_ctrl.telem.armed              = out.armed;
  g_ctrl.telem.moving             = out.moving;
  g_ctrl.telem.benchMode          = out.benchMode;
  g_ctrl.telem.fault              = out.fault;
  portEXIT_CRITICAL(&g_ctrlMux);
}

// ======================== Core 1: 50Hz RTOS 调度与单一串口写入任务 ========================
static void motorControlTask(void* pvParameters) {
  (void)pvParameters;

  esp_task_wdt_config_t wdtCfg = {
    .timeout_ms = CTRL_TASK_WDT_TIMEOUT_MS,
    .idle_core_mask = 0,
    .trigger_panic = true,
  };
  if (esp_task_wdt_reconfigure(&wdtCfg) == ESP_ERR_INVALID_STATE) {
    esp_task_wdt_init(&wdtCfg);
  }
  esp_task_wdt_add(nullptr);

  const TickType_t periodTicks = pdMS_TO_TICKS(CTRL_PERIOD_MS);
  TickType_t nextWake = xTaskGetTickCount() + periodTicks;
  uint32_t tick50Hz = 0;
  uint32_t lastMtepMs = millis();
  uint32_t lastUploadRetryMs = 0;

  while (true) {
    while (true) {
      TickType_t nowTick = xTaskGetTickCount();
      int32_t remTicks = (int32_t)(nextWake - nowTick);
      if (remTicks <= 0) break;

      uint32_t notified = ulTaskNotifyTake(pdTRUE, (TickType_t)remTicks);
      if (notified > 0) {
        bool needImmediateEstop = false;
        portENTER_CRITICAL(&g_ctrlMux);
        if (g_ctrl.estopReq) {
          needImmediateEstop = true;
          g_ctrl.estopReq = false;
        }
        portEXIT_CRITICAL(&g_ctrlMux);

        if (needImmediateEstop) {
          ChassisStepOutput estopOut = g_chassis.triggerImmediateEstop();
          applyWheelOutputs(estopOut.wheel);
          applyWheelOutputs(estopOut.wheel);
          publishTelemetry(estopOut);
          if (estopOut.eventMessage != nullptr) {
            Serial.println(estopOut.eventMessage);
          }
        }
      }
    }
    nextWake += periodTicks;
    if ((int32_t)(xTaskGetTickCount() - nextWake) > (int32_t)periodTicks) {
      nextWake = xTaskGetTickCount() + periodTicks;
    }

    esp_task_wdt_reset();
    tick50Hz++;
    if (tick50Hz == 250) {
      Serial.printf("[系统] 控制任务栈最小余量 HighWaterMark = %u bytes\n",
                    (unsigned int)uxTaskGetStackHighWaterMark(nullptr));
    }

    ChassisInput in;
    bool gotMtep = drainDriverEncoders(in.encDelta);
    in.rawVbat = batterySampleRawVoltage();

    portENTER_CRITICAL(&g_ctrlMux);
    in.cmdVx          = g_ctrl.targetVx;
    in.cmdVy          = g_ctrl.targetVy;
    in.cmdWz          = g_ctrl.targetWz;
    in.neutralSeq     = g_ctrl.neutralFrameSeq;
    in.lastCmdMs      = g_ctrl.lastCmdMs;
    in.hasEverGotCmd  = g_ctrl.hasEverGotCmd;
    in.estopReq       = g_ctrl.estopReq;
    in.manualResetReq = g_ctrl.manualResetReq;
    g_ctrl.estopReq       = false;
    g_ctrl.manualResetReq = false;
    portEXIT_CRITICAL(&g_ctrlMux);

    in.nowMs = millis();

    // 驱动板编码器上报保活：若驱动板后上电或复位导致 $MTEP 断流，每 500ms 自动重发 $upload:0,1,0#
    if (gotMtep) {
      lastMtepMs = in.nowMs;
    } else if ((int32_t)(in.nowMs - lastMtepMs) > DRV_MTEP_TIMEOUT_MS &&
               (int32_t)(in.nowMs - lastUploadRetryMs) > 1000) {
      lastUploadRetryMs = in.nowMs;
      char upBuf[24];
      yahboomFormatUploadMtepCommand(upBuf, sizeof(upBuf));
      sendDriverRaw(upBuf);
      Serial.println("[驱动板] 超过 500ms 未收到 $MTEP 编码器回包，已重发 $upload:0,1,0#");
    }

    ChassisStepOutput out = g_chassis.step(in);
    batterySetFilteredVoltage(out.filteredVbat);
    applyWheelOutputs(out.wheel);
    peripheralsUpdateSafetyAlert(mapAlertLevel(out.alertLevel), tick50Hz);
    publishTelemetry(out);

    if (out.eventMessage != nullptr) {
      Serial.println(out.eventMessage);
    }
  }
}

// ======================== 对外公开接口 ========================
void motorInit() {
  g_chassis.reset();
  initDriverUart();

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.lastCmdMs = millis();
  g_ctrl.hasEverGotCmd = false;
  g_ctrl.telem.benchMode = (BENCH_USB_NO_BATTERY_MODE != 0);
  portEXIT_CRITICAL(&g_ctrlMux);

  xTaskCreatePinnedToCore(motorControlTask, "MotorCtrl50Hz", CTRL_TASK_STACK_BYTES,
                          nullptr, 3, &g_ctrlTaskHandle, 1);
}

void motorEmergencyDisarm() {
  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx  = 0.0f;
  g_ctrl.targetVy  = 0.0f;
  g_ctrl.targetWz  = 0.0f;
  g_ctrl.estopReq  = true;
  g_ctrl.lastCmdMs = millis();
  portEXIT_CRITICAL(&g_ctrlMux);
  if (g_ctrlTaskHandle != nullptr) {
    xTaskNotifyGive(g_ctrlTaskHandle);
  }
}

void motorDriveMecanum(int throttle, int steering, int strafe, bool turboMode, uint8_t macro) {
  float vx = 0.0f, vy = 0.0f, wz = 0.0f;
  bool isNeutral = false;
  g_chassis.mapJoystick(throttle, steering, strafe, turboMode, macro, vx, vy, wz, isNeutral);

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx      = vx;
  g_ctrl.targetVy      = vy;
  g_ctrl.targetWz      = wz;
  g_ctrl.hasEverGotCmd = true;
  g_ctrl.lastCmdMs     = millis();
  if (isNeutral) {
    g_ctrl.neutralFrameSeq++;
  }
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorSetVelocity(float vxMps, float vyMps, float wzRadps) {
  float vx = 0.0f, vy = 0.0f, wz = 0.0f;
  bool isNeutral = false;
  g_chassis.clampVelocity(vxMps, vyMps, wzRadps, vx, vy, wz, isNeutral);

  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx      = vx;
  g_ctrl.targetVy      = vy;
  g_ctrl.targetWz      = wz;
  g_ctrl.hasEverGotCmd = true;
  g_ctrl.lastCmdMs     = millis();
  if (isNeutral) {
    g_ctrl.neutralFrameSeq++;
  }
  portEXIT_CRITICAL(&g_ctrlMux);
}

void motorRequestFaultReset() {
  portENTER_CRITICAL(&g_ctrlMux);
  g_ctrl.targetVx       = 0.0f;
  g_ctrl.targetVy       = 0.0f;
  g_ctrl.targetWz       = 0.0f;
  g_ctrl.manualResetReq = true;
  g_ctrl.hasEverGotCmd  = true;
  g_ctrl.lastCmdMs      = millis();
  portEXIT_CRITICAL(&g_ctrlMux);
}

bool motorIsMoving() {
  portENTER_CRITICAL(&g_ctrlMux);
  bool m = g_ctrl.telem.moving;
  portEXIT_CRITICAL(&g_ctrlMux);
  return m;
}

bool motorIsArmed() {
  portENTER_CRITICAL(&g_ctrlMux);
  bool a = g_ctrl.telem.armed;
  portEXIT_CRITICAL(&g_ctrlMux);
  return a;
}

MotorFault motorGetFault() {
  portENTER_CRITICAL(&g_ctrlMux);
  MotorFault f = g_ctrl.telem.fault;
  portEXIT_CRITICAL(&g_ctrlMux);
  return f;
}

const char* motorFaultToString(MotorFault fault) {
  return ChassisControl::faultToString(fault);
}

void motorGetTelemetry(MotorTelemetry& out) {
  portENTER_CRITICAL(&g_ctrlMux);
  out = g_ctrl.telem;
  portEXIT_CRITICAL(&g_ctrlMux);
}
```

### 10. `firmware/esp32_car/esp32_car.ino`

```cpp
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "config.h"
#include "motor.h"
#include "peripherals.h"
#include "camera_stream.h"

static WiFiUDP udp;
static uint32_t lastLogMs = 0;
static bool lastLightLogged = false;
static int lastModeLogged = -1;
static bool lastArmedLogged = false;
static MotorFault lastFaultLogged = MOTOR_FAULT_NONE;

static int g_cachedLight = 0;
static int g_cachedMode  = 0;

// FW-L: 首控端 IP 绑定，防止多设备接入热点时控制权被抢夺 (断联 1.5s 自动释放)
static IPAddress g_boundClientIp;
static bool      g_hasBoundClient = false;
static uint32_t  g_boundClientLastMs = 0;

enum PacketType : uint8_t {
  PKT_INVALID = 0,
  PKT_CONTROL,
  PKT_RESET,
  PKT_ESTOP
};

static PacketType parsePacket(const char* buf, int& throttle, int& steering,
                              int& light, int& speedMode, int& strafe, int& macro) {
  if (buf[0] == 'E' && (buf[1] == '\0' || buf[1] == '\n' || buf[1] == '\r')) {
    return PKT_ESTOP;
  }
  if (buf[0] == 'R' && (buf[1] == '\0' || buf[1] == '\n' || buf[1] == '\r')) {
    return PKT_RESET;
  }

  int t = 0, s = 0, l = 0, m = 0, stf = 0, mac = 0;
  int matched = sscanf(buf, "C:%d,%d,%d,%d,%d,%d", &t, &s, &l, &m, &stf, &mac);
  if (matched < 4) {
    return PKT_INVALID;
  }

  throttle  = constrain(t, -100, 100);
  steering  = constrain(s, -100, 100);
  light     = (l != 0) ? 1 : 0;
  speedMode = (m != 0) ? 1 : 0;
  strafe    = (matched >= 5) ? constrain(stf, -100, 100) : 0;
  macro     = (matched >= 6) ? constrain(mac, 0, 2) : 0;
  return PKT_CONTROL;
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(250);
  Serial.println("\n=== ESP32-S3-N16R8 4WD 麦轮全向闭环安全固件 v2.1 启动 ===");
  Serial.printf("[系统] PSRAM=%s, FreePSRAM=%u bytes, FreeHeap=%u bytes\n",
                psramFound() ? "可用" : "不可用",
                (unsigned int)ESP.getFreePsram(),
                (unsigned int)ESP.getFreeHeap());
#if BENCH_USB_NO_BATTERY_MODE
  Serial.println("[警告] 当前为 BENCH_USB_NO_BATTERY_MODE=1，电机硬件输出已被强制锁死为 0!");
#endif
#if CONNECTOR_DERATE_2A_MODE
  Serial.println("[保护] CONNECTOR_DERATE_2A_MODE=1 已启用 (适配 2A 端子安全降额)");
#endif

  headlightInit();
  buzzerInit();
  batteryInit();
  motorInit();

  WiFi.mode(WIFI_AP);
  IPAddress apIp(AP_IP_ADDR);
  IPAddress apGw(AP_GW_ADDR);
  IPAddress apSubnet(AP_SUBNET_ADDR);
  WiFi.softAPConfig(apIp, apGw, apSubnet);
  WiFi.softAP(AP_SSID, AP_PASS, AP_CHANNEL, 0, AP_MAX_CONN);
  WiFi.setSleep(false);

  Serial.printf("[WiFi] SoftAP: %s   密码: %s   IP: %s\n",
                AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());

  if (udp.begin(UDP_PORT)) {
    Serial.printf("[控制] UDP 服务已监听端口 %d\n", UDP_PORT);
  } else {
    Serial.printf("[控制] UDP 端口 %d 启动失败！\n", UDP_PORT);
  }

  cameraStreamInit();
  Serial.println("[就绪] 支持 C:<thr>,<str>,<light>,<mode>[,<strafe>,<macro>] / E(急停) / R(复位)");
}

void loop() {
  uint32_t now = millis();
  if (g_hasBoundClient && (int32_t)(now - g_boundClientLastMs) > UDP_CLIENT_BIND_TIMEOUT_MS) {
    g_hasBoundClient = false;
  }

  bool gotControl = false;
  bool gotReset   = false;
  bool gotEstop   = false;
  int latestThr = 0, latestStr = 0, latestLight = g_cachedLight, latestMode = g_cachedMode;
  int latestStrafe = 0, latestMacro = 0;
  IPAddress replyIp;
  uint16_t replyPort = 0;

  int packetSize = 0;
  while ((packetSize = udp.parsePacket()) > 0) {
    IPAddress remoteIp = udp.remoteIP();
    uint16_t remotePort = udp.remotePort();

    char buf[96];
    int readLen = udp.read(buf, min(packetSize, (int)sizeof(buf) - 1));
    if (readLen <= 0) continue;
    buf[readLen] = '\0';

    int t = 0, s = 0, l = 0, m = 0, stf = 0, mac = 0;
    PacketType pt = parsePacket(buf, t, s, l, m, stf, mac);
    if (pt == PKT_INVALID) continue;

    // 急停帧始终无条件放行；其余帧受首控端 IP 会话绑定约束
    if (pt == PKT_ESTOP) {
      gotEstop = true;
      replyIp = remoteIp;
      replyPort = remotePort;
      continue;
    }

    if (!g_hasBoundClient) {
      g_boundClientIp = remoteIp;
      g_hasBoundClient = true;
      g_boundClientLastMs = now;
    } else if (remoteIp != g_boundClientIp) {
      continue; // 忽略非首控端设备的控制与复位请求
    } else {
      g_boundClientLastMs = now;
    }

    if (pt == PKT_RESET) {
      gotReset = true;
      replyIp = remoteIp;
      replyPort = remotePort;
    } else if (pt == PKT_CONTROL) {
      latestThr    = t;
      latestStr    = s;
      latestLight  = l;
      latestMode   = m;
      latestStrafe = stf;
      latestMacro  = mac;
      replyIp      = remoteIp;
      replyPort    = remotePort;
      gotControl   = true;
    }
  }

  // 修复同批 UDP 竞态: 只要本批队列含 E(急停) 或 R(复位)，优先级最高并丢弃同批所有运动指令 C!
  if (gotEstop) {
    motorEmergencyDisarm();
    latestThr = latestStr = latestStrafe = latestMacro = 0;
  } else if (gotReset) {
    motorRequestFaultReset();
    latestThr = latestStr = latestStrafe = latestMacro = 0;
  } else if (gotControl) {
    g_cachedLight = latestLight;
    g_cachedMode  = latestMode;
    motorDriveMecanum(latestThr, latestStr, latestStrafe, latestMode == 1, (uint8_t)latestMacro);
    headlightSet(latestLight == 1);
  }

  if (gotControl || gotReset || gotEstop) {
    MotorTelemetry mt;
    motorGetTelemetry(mt);
    int rssi = wifiGetClientRssi();

    // FW-M: 第 4 字段标志位 (bit0: BENCH 模式, bit1: ARMED 状态), 向后兼容 2/3 字段解析
    uint8_t flags = (mt.benchMode ? 1 : 0) | (mt.armed ? 2 : 0);
    char resp[64];
    int respLen = snprintf(resp, sizeof(resp), "T:%.2f,%d,%d,%u\n",
                           mt.batteryVolt, rssi, (int)mt.fault, (unsigned)flags);
    if (respLen > 0 && replyPort > 0) {
      udp.beginPacket(replyIp, replyPort);
      udp.write((const uint8_t*)resp, (size_t)respLen);
      udp.endPacket();
    }

    if ((g_cachedLight == 1) != lastLightLogged ||
        g_cachedMode != lastModeLogged ||
        mt.armed != lastArmedLogged ||
        mt.fault != lastFaultLogged ||
        (now - lastLogMs >= 1000)) {
      lastLightLogged = (g_cachedLight == 1);
      lastModeLogged  = g_cachedMode;
      lastArmedLogged = mt.armed;
      lastFaultLogged = mt.fault;
      lastLogMs       = now;
      Serial.printf(
        "[遥测] %s | thr=%d stf=%d str=%d mac=%d mode=%s | RPM=[%.0f,%.0f,%.0f,%.0f] PWM%%=[%d,%d,%d,%d] | V=%.2fV RSSI=%ddBm Fault=%s\n",
        mt.armed ? "ARMED" : "DISARMED",
        latestThr, latestStrafe, latestStr, latestMacro, g_cachedMode ? "狂暴" : "经济",
        mt.wheelRpm[0], mt.wheelRpm[1], mt.wheelRpm[2], mt.wheelRpm[3],
        mt.wheelPwmPct[0], mt.wheelPwmPct[1], mt.wheelPwmPct[2], mt.wheelPwmPct[3],
        mt.batteryVolt, rssi, motorFaultToString(mt.fault)
      );
    }
  }

  delay(1);
}
```

---

## 六、 Flutter 机甲座舱 App 完整升级代码 (`app/`)

> **已确认落地**：以下 8 个文件已按 Stitch 设计稿（`.stitch/designs/fpv_hud_v2.html`）直接落地至 `app/` 并通过 `flutter analyze` 与 `flutter test` 验证。

* 保持不变的文件：`main.dart`、`theme/hud_theme.dart`、`services/mjpeg_stream_service.dart`、`widgets/chamfer_panel.dart`、`widgets/tactical_slider.dart`、`widgets/radar_standby_view.dart`。


### 1. `app/lib/services/control_math.dart`（覆盖替换：平滑死区线性重映射，仅用于 UI 显示滤波）

```dart
/// 平滑线性重映射死区（仅用于 UI 读数显示滤波；实际控制死区由固件唯一执行，避免双重死区叠加）：
/// [-deadzone, +deadzone] 内归零，超出后从 ±1..±100 连续线性展开。
int applyDeadzone(int value, {int deadzone = 8}) {
  final clamped = value.clamp(-100, 100);
  final absV = clamped.abs();
  if (absV <= deadzone) return 0;
  final span = 100 - deadzone;
  final mapped = ((absV - deadzone) * 100 + (span ~/ 2)) ~/ span;
  final safe = mapped.clamp(1, 100);
  return clamped > 0 ? safe : -safe;
}

/// 施密特迟滞防抖器：用于摇杆/推杆穿越 0 点死区时触发单次轻震动。
class CenterHapticDetector {
  CenterHapticDetector({
    this.enterThreshold = 3,
    this.rearmThreshold = 9,
  });

  final int enterThreshold;
  final int rearmThreshold;

  bool _armed = false;
  int _lastSign = 0;

  void reset() {
    _armed = false;
    _lastSign = 0;
  }

  /// 返回 true 表示本次应当触发一次震动反馈
  bool update(int value) {
    final v = value.clamp(-100, 100);
    final absV = v.abs();
    final sign = v > enterThreshold ? 1 : (v < -enterThreshold ? -1 : 0);

    if (_armed && _lastSign != 0 && sign != 0 && sign != _lastSign) {
      _armed = false;
      _lastSign = sign;
      return true;
    }

    if (absV <= enterThreshold) {
      if (_armed) {
        _armed = false;
        _lastSign = 0;
        return true;
      }
      _lastSign = 0;
      return false;
    }

    if (absV >= rearmThreshold) {
      _armed = true;
    }
    if (sign != 0) {
      _lastSign = sign;
    }
    return false;
  }
}
```

### 2. `app/lib/models/telemetry.dart`（覆盖替换：新增 `E\n` 急停编码、故障码 `6`/`7` 与第 4 字段 flags）

```dart
import 'package:flutter/foundation.dart';

enum CarConnectionState {
  noWifiSubnet,
  connecting,
  online,
}

enum DriveMode {
  eco,
  turbo,
}

enum OrbitMacro {
  none(0),
  left(1),
  right(2);

  const OrbitMacro(this.code);
  final int code;
}

enum MotorFaultCode {
  ok(0, 'OK'),
  stallFL(1, '左前轮故障锁止'),
  stallFR(2, '右前轮故障锁止'),
  stallRL(3, '左后轮故障锁止'),
  stallRR(4, '右后轮故障锁止'),
  lowVoltage(5, '3S 电池欠压锁死'),
  vbatSensorOrNoPower(6, '未接12V动力/采样断线'),
  estopLocked(7, '急停已锁定');

  const MotorFaultCode(this.code, this.label);
  final int code;
  final String label;

  static MotorFaultCode fromCode(int code) {
    for (final item in values) {
      if (item.code == code) return item;
    }
    return MotorFaultCode.ok;
  }
}

@immutable
class CarTelemetry {
  const CarTelemetry({
    this.batteryVoltage = 0.0,
    this.rssi = 0,
    this.latencyMs = 0,
    this.connectionState = CarConnectionState.noWifiSubnet,
    this.localWifiIp,
    this.fault = MotorFaultCode.ok,
    this.isBenchMode = false,
    this.isArmed = false,
  });

  final double batteryVoltage;
  final int rssi;
  final int latencyMs;
  final CarConnectionState connectionState;
  final String? localWifiIp;
  final MotorFaultCode fault;
  final bool isBenchMode;
  final bool isArmed;

  bool get isOnline => connectionState == CarConnectionState.online;
  bool get hasBatterySensor => batteryVoltage > 0.05;
  bool get hasFault => fault != MotorFaultCode.ok;
  bool get isEstopLocked => fault == MotorFaultCode.estopLocked;
  bool get isLowBatteryWarn =>
      batteryVoltage >= 6.5 && batteryVoltage < 10.8;

  String get formattedVoltage =>
      hasBatterySensor ? '${batteryVoltage.toStringAsFixed(2)}V' : '--.-V';

  CarTelemetry copyWith({
    double? batteryVoltage,
    int? rssi,
    int? latencyMs,
    CarConnectionState? connectionState,
    String? localWifiIp,
    bool clearLocalWifiIp = false,
    MotorFaultCode? fault,
    bool? isBenchMode,
    bool? isArmed,
  }) {
    return CarTelemetry(
      batteryVoltage: batteryVoltage ?? this.batteryVoltage,
      rssi: rssi ?? this.rssi,
      latencyMs: latencyMs ?? this.latencyMs,
      connectionState: connectionState ?? this.connectionState,
      localWifiIp: clearLocalWifiIp ? null : (localWifiIp ?? this.localWifiIp),
      fault: fault ?? this.fault,
      isBenchMode: isBenchMode ?? this.isBenchMode,
      isArmed: isArmed ?? this.isArmed,
    );
  }
}

@immutable
class ParsedTelemetryPacket {
  const ParsedTelemetryPacket({
    required this.batteryVoltage,
    required this.rssi,
    this.fault = MotorFaultCode.ok,
    this.isBenchMode = false,
    this.isArmed = false,
  });

  final double batteryVoltage;
  final int rssi;
  final MotorFaultCode fault;
  final bool isBenchMode;
  final bool isArmed;
}

class ProtocolCodec {
  static const String targetIp = '192.168.4.1';
  static const int udpPort = 8888;
  static const int streamPort = 81;

  static String encodeCommand({
    required int throttle,
    required int steering,
    required bool lightOn,
    required DriveMode driveMode,
    int strafe = 0,
    OrbitMacro orbitMacro = OrbitMacro.none,
  }) {
    final t = throttle.clamp(-100, 100);
    final s = steering.clamp(-100, 100);
    final l = lightOn ? 1 : 0;
    final m = driveMode == DriveMode.turbo ? 1 : 0;
    final stf = strafe.clamp(-100, 100);
    final mac = orbitMacro.code;
    return 'C:$t,$s,$l,$m,$stf,$mac\n';
  }

  static String encodeEmergencyStop() => 'E\n';

  static String encodeReset() => 'R\n';

  static ParsedTelemetryPacket? parseTelemetry(String raw) {
    final trimmed = raw.trim();
    if (!trimmed.startsWith('T:')) return null;
    final parts = trimmed.substring(2).split(',');
    if (parts.length < 2) return null;
    final voltage = double.tryParse(parts[0].trim());
    final rssi = int.tryParse(parts[1].trim());
    if (voltage == null || rssi == null) return null;
    final faultCode =
        parts.length >= 3 ? (int.tryParse(parts[2].trim()) ?? 0) : 0;
    final flags =
        parts.length >= 4 ? (int.tryParse(parts[3].trim()) ?? 0) : 0;
    return ParsedTelemetryPacket(
      batteryVoltage: voltage,
      rssi: rssi,
      fault: MotorFaultCode.fromCode(faultCode),
      isBenchMode: (flags & 1) != 0,
      isArmed: (flags & 2) != 0,
    );
  }
}
```

### 3. `app/lib/services/udp_control_service.dart`（覆盖替换：去重死区透传原始值、发送 `E\n`/`R\n` 与解析 BENCH/ARMED）

```dart
import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:flutter/foundation.dart';
import '../models/telemetry.dart';

class UdpControlService {
  static const Duration sendInterval = Duration(milliseconds: 30);
  static const Duration offlineTimeout = Duration(milliseconds: 500);
  static const Duration interfacePollInterval = Duration(seconds: 2);

  final ValueNotifier<CarTelemetry> telemetry =
      ValueNotifier<CarTelemetry>(const CarTelemetry());

  int _throttle = 0;
  int _strafe = 0;
  int _steering = 0;
  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;
  OrbitMacro _orbitMacro = OrbitMacro.none;

  RawDatagramSocket? _socket;
  InternetAddress? _boundLocalIp;
  Timer? _sendTimer;
  Timer? _ifaceTimer;
  bool _disposed = false;

  int? _inFlightSentUs;
  int _lastSentUs = 0;
  int _lastRxMs = 0;
  double _smoothedLatencyMs = 0.0;

  int get throttle => _throttle;
  int get strafe => _strafe;
  int get steering => _steering;
  bool get lightOn => _lightOn;
  DriveMode get driveMode => _driveMode;
  OrbitMacro get orbitMacro => _orbitMacro;
  InternetAddress? get boundLocalIp => _boundLocalIp;

  Future<void> start() async {
    if (_disposed) return;
    await _refreshNetworkInterface();
    _ifaceTimer?.cancel();
    _ifaceTimer = Timer.periodic(interfacePollInterval, (_) {
      _refreshNetworkInterface();
    });
    _sendTimer?.cancel();
    _sendTimer = Timer.periodic(sendInterval, (_) {
      _tick();
    });
  }

  /// 透传原始摇杆百分比 (-100..100)，避免与固件侧死区重映射叠加导致死区翻倍。
  void setControls({int? throttle, int? strafe, int? steering}) {
    if (throttle != null) {
      _throttle = throttle.clamp(-100, 100);
    }
    if (strafe != null) {
      _strafe = strafe.clamp(-100, 100);
    }
    if (steering != null) {
      _steering = steering.clamp(-100, 100);
    }
  }

  void setOrbitMacro(OrbitMacro macro) {
    _orbitMacro = macro;
  }

  void setLight(bool on) {
    _lightOn = on;
  }

  void setDriveMode(DriveMode mode) {
    _driveMode = mode;
  }

  Future<void> emergencyStop() async {
    _throttle = 0;
    _strafe = 0;
    _steering = 0;
    _orbitMacro = OrbitMacro.none;
    final payload = utf8.encode(ProtocolCodec.encodeEmergencyStop());
    for (int i = 0; i < 3; i++) {
      _sendRaw(payload);
      if (i < 2) {
        await Future<void>.delayed(const Duration(milliseconds: 10));
      }
    }
  }

  Future<void> sendFaultReset() async {
    _throttle = 0;
    _strafe = 0;
    _steering = 0;
    _orbitMacro = OrbitMacro.none;
    final payload = utf8.encode(ProtocolCodec.encodeReset());
    for (int i = 0; i < 3; i++) {
      _sendRaw(payload);
      if (i < 2) {
        await Future<void>.delayed(const Duration(milliseconds: 12));
      }
    }
  }

  Future<void> _refreshNetworkInterface() async {
    if (_disposed) return;
    InternetAddress? foundIp;
    try {
      final interfaces = await NetworkInterface.list(
        type: InternetAddressType.IPv4,
        includeLoopback: false,
      );
      for (final iface in interfaces) {
        for (final addr in iface.addresses) {
          if (addr.address.startsWith('192.168.4.')) {
            foundIp = addr;
            break;
          }
        }
        if (foundIp != null) break;
      }
    } catch (_) {}

    if (_disposed) return;

    if (foundIp == null) {
      if (_boundLocalIp != null ||
          telemetry.value.connectionState != CarConnectionState.noWifiSubnet) {
        _boundLocalIp = null;
        _closeSocket();
        telemetry.value = telemetry.value.copyWith(
          connectionState: CarConnectionState.noWifiSubnet,
          latencyMs: 0,
          rssi: 0,
          fault: MotorFaultCode.ok,
          isBenchMode: false,
          isArmed: false,
          clearLocalWifiIp: true,
        );
      }
      return;
    }

    if (_socket == null || _boundLocalIp?.address != foundIp.address) {
      _boundLocalIp = foundIp;
      await _rebindSocket(foundIp);
      if (!_disposed) {
        telemetry.value = telemetry.value.copyWith(
          localWifiIp: foundIp.address,
          connectionState: CarConnectionState.connecting,
        );
      }
    }
  }

  Future<void> _rebindSocket(InternetAddress localIp) async {
    _closeSocket();
    try {
      final sock = await RawDatagramSocket.bind(localIp, 0);
      if (_disposed) {
        sock.close();
        return;
      }
      _socket = sock;
      sock.listen(
        (event) {
          if (event == RawSocketEvent.read) {
            _drainPackets(sock);
          }
        },
        onError: (_) {},
        cancelOnError: false,
      );
    } catch (_) {}
  }

  void _drainPackets(RawDatagramSocket sock) {
    Datagram? dg;
    while ((dg = sock.receive()) != null) {
      final text = utf8.decode(dg!.data, allowMalformed: true);
      final parsed = ProtocolCodec.parseTelemetry(text);
      if (parsed == null) continue;

      final nowMs = DateTime.now().millisecondsSinceEpoch;
      final nowUs = DateTime.now().microsecondsSinceEpoch;
      _lastRxMs = nowMs;

      final refUs = _inFlightSentUs ?? _lastSentUs;
      if (refUs > 0 && nowUs >= refUs) {
        final sampleMs = ((nowUs - refUs) / 1000.0).clamp(0.5, 999.0);
        _smoothedLatencyMs = _smoothedLatencyMs <= 0.1
            ? sampleMs
            : (_smoothedLatencyMs * 0.7 + sampleMs * 0.3);
      }
      _inFlightSentUs = null;

      telemetry.value = telemetry.value.copyWith(
        batteryVoltage: parsed.batteryVoltage,
        rssi: parsed.rssi,
        latencyMs: _smoothedLatencyMs.round(),
        connectionState: CarConnectionState.online,
        fault: parsed.fault,
        isBenchMode: parsed.isBenchMode,
        isArmed: parsed.isArmed,
      );
    }
  }

  void _tick() {
    if (_disposed) return;
    _sendNow();

    if (_boundLocalIp == null) return;
    final nowMs = DateTime.now().millisecondsSinceEpoch;
    if (_lastRxMs > 0 &&
        nowMs - _lastRxMs > offlineTimeout.inMilliseconds &&
        telemetry.value.connectionState == CarConnectionState.online) {
      telemetry.value = telemetry.value.copyWith(
        connectionState: CarConnectionState.connecting,
        latencyMs: 0,
      );
    }
  }

  void _sendNow() {
    final payload = ProtocolCodec.encodeCommand(
      throttle: _throttle,
      steering: _steering,
      lightOn: _lightOn,
      driveMode: _driveMode,
      strafe: _strafe,
      orbitMacro: _orbitMacro,
    );
    final nowUs = DateTime.now().microsecondsSinceEpoch;
    _lastSentUs = nowUs;
    _inFlightSentUs ??= nowUs;
    _sendRaw(utf8.encode(payload));
  }

  void _sendRaw(List<int> bytes) {
    final sock = _socket;
    if (sock == null) return;
    try {
      sock.send(
        bytes,
        InternetAddress(ProtocolCodec.targetIp),
        ProtocolCodec.udpPort,
      );
    } catch (_) {}
  }

  void _closeSocket() {
    try {
      _socket?.close();
    } catch (_) {}
    _socket = null;
  }

  void dispose() {
    _disposed = true;
    _sendTimer?.cancel();
    _ifaceTimer?.cancel();
    _closeSocket();
    telemetry.dispose();
  }
}
```

### 4. `app/lib/widgets/tactical_joystick_2d.dart`（新增文件：2D 全向切角摇杆）

```dart
import 'dart:math' as math;
import 'dart:ui';
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../services/control_math.dart';
import '../theme/hud_theme.dart';
import 'chamfer_panel.dart';

class TacticalJoystick2DController extends ChangeNotifier {
  int _throttle = 0;
  int _strafe = 0;
  int _resetEpoch = 0;

  int get throttle => _throttle;
  int get strafe => _strafe;
  int get resetEpoch => _resetEpoch;

  void setDirect(int throttle, int strafe) {
    final t = throttle.clamp(-100, 100);
    final s = strafe.clamp(-100, 100);
    if (_throttle != t || _strafe != s) {
      _throttle = t;
      _strafe = s;
      notifyListeners();
    }
  }

  void snapToZero() {
    _throttle = 0;
    _strafe = 0;
    _resetEpoch++;
    notifyListeners();
  }
}

class TacticalJoystick2D extends StatefulWidget {
  const TacticalJoystick2D({
    super.key,
    required this.controller,
    required this.onChanged,
    this.isTurbo = false,
    this.size = 166.0,
  });

  final TacticalJoystick2DController controller;
  final void Function(int throttle, int strafe) onChanged;
  final bool isTurbo;
  final double size;

  @override
  State<TacticalJoystick2D> createState() => _TacticalJoystick2DState();
}

class _TacticalJoystick2DState extends State<TacticalJoystick2D>
    with SingleTickerProviderStateMixin {
  late final AnimationController _returnCtrl;
  Animation<Offset>? _returnAnim;
  final CenterHapticDetector _xHaptic = CenterHapticDetector();
  final CenterHapticDetector _yHaptic = CenterHapticDetector();

  int? _activePointer;
  Offset _norm = Offset.zero; // dx: -1(左)..+1(右), dy: -1(后)..+1(前)
  int _lastResetEpoch = 0;

  @override
  void initState() {
    super.initState();
    _lastResetEpoch = widget.controller.resetEpoch;
    widget.controller.addListener(_onExternalReset);
    _returnCtrl = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 120),
    )..addListener(() {
        final anim = _returnAnim;
        if (anim != null) {
          _applyNorm(anim.value, triggerHaptic: false);
        }
      });
  }

  @override
  void didUpdateWidget(covariant TacticalJoystick2D oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller != widget.controller) {
      oldWidget.controller.removeListener(_onExternalReset);
      widget.controller.addListener(_onExternalReset);
      _lastResetEpoch = widget.controller.resetEpoch;
    }
  }

  void _onExternalReset() {
    if (widget.controller.resetEpoch != _lastResetEpoch) {
      _lastResetEpoch = widget.controller.resetEpoch;
      _returnCtrl.stop();
      _activePointer = null;
      _xHaptic.reset();
      _yHaptic.reset();
      if (mounted) {
        setState(() => _norm = Offset.zero);
      }
      widget.onChanged(0, 0);
    }
  }

  @override
  void dispose() {
    widget.controller.removeListener(_onExternalReset);
    _returnCtrl.dispose();
    super.dispose();
  }

  void _applyNorm(Offset next, {required bool triggerHaptic}) {
    final strafePct = (next.dx * 100).round().clamp(-100, 100);
    final throttlePct = (next.dy * 100).round().clamp(-100, 100);

    if (triggerHaptic &&
        (_xHaptic.update(strafePct) || _yHaptic.update(throttlePct))) {
      HapticFeedback.lightImpact();
    }

    if (mounted) {
      setState(() => _norm = next);
    }
    widget.controller.setDirect(throttlePct, strafePct);
    widget.onChanged(throttlePct, strafePct);
  }

  void _updateFromLocalOffset(Offset localPos) {
    final center = Offset(widget.size / 2, widget.size / 2);
    final maxR = (widget.size / 2) - 26.0;
    final raw = localPos - center;
    final dist = raw.distance;
    final clamped =
        dist > maxR ? Offset(raw.dx / dist * maxR, raw.dy / dist * maxR) : raw;
    // 屏幕向上(dy<0)映射为正向油门(+1.0)
    _applyNorm(
      Offset(clamped.dx / maxR, -clamped.dy / maxR),
      triggerHaptic: true,
    );
  }

  void _startSpringReturn() {
    _activePointer = null;
    _xHaptic.reset();
    _yHaptic.reset();
    _returnAnim = Tween<Offset>(begin: _norm, end: Offset.zero).animate(
      CurvedAnimation(parent: _returnCtrl, curve: Curves.easeOutCubic),
    );
    _returnCtrl.forward(from: 0.0);
  }

  @override
  Widget build(BuildContext context) {
    final accent = widget.isTurbo ? HudTheme.amber : HudTheme.cyan;
    final thr = applyDeadzone((_norm.dy * 100).round());
    final stf = applyDeadzone((_norm.dx * 100).round());
    final thrText = 'THR ${thr > 0 ? '+' : ''}$thr%';
    final stfText = 'STF ${stf > 0 ? '+' : ''}$stf%';
    final maxR = (widget.size / 2) - 26.0;

    return Column(
      mainAxisSize: MainAxisSize.min,
      crossAxisAlignment: CrossAxisAlignment.start,
      children: <Widget>[
        ChamferGlassPanel(
          padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
          cut: 7,
          borderColor: accent.withValues(alpha: 0.34),
          glowColor: accent,
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: <Widget>[
              Text(
                'OMNI',
                style: TextStyle(
                  fontSize: 9,
                  fontWeight: FontWeight.w700,
                  letterSpacing: 1.4,
                  color: accent.withValues(alpha: 0.65),
                ),
              ),
              const SizedBox(width: 8),
              Text(
                '$thrText  $stfText',
                style: HudTheme.monoBase.copyWith(
                  fontSize: 11.5,
                  fontWeight: FontWeight.w700,
                  color: accent,
                ),
              ),
            ],
          ),
        ),
        const SizedBox(height: 8),
        Listener(
          behavior: HitTestBehavior.opaque,
          onPointerDown: (e) {
            if (_activePointer != null) return;
            _returnCtrl.stop();
            _activePointer = e.pointer;
            _updateFromLocalOffset(e.localPosition);
          },
          onPointerMove: (e) {
            if (_activePointer == e.pointer) {
              _updateFromLocalOffset(e.localPosition);
            }
          },
          onPointerUp: (e) {
            if (_activePointer == e.pointer) _startSpringReturn();
          },
          onPointerCancel: (e) {
            if (_activePointer == e.pointer) _startSpringReturn();
          },
          child: ClipPath(
            clipper: const ChamferClipper(cut: 18),
            child: BackdropFilter(
              filter: ImageFilter.blur(sigmaX: 12, sigmaY: 12),
              child: CustomPaint(
                foregroundPainter: ChamferBorderPainter(
                  borderColor: accent.withValues(alpha: 0.35),
                  cut: 18,
                  strokeWidth: 1.2,
                ),
                child: Container(
                  width: widget.size,
                  height: widget.size,
                  color: HudTheme.glassBg,
                  child: Stack(
                    alignment: Alignment.center,
                    children: <Widget>[
                      CustomPaint(
                        size: Size.square(widget.size),
                        painter: _OmniPadPainter(accent: accent, norm: _norm),
                      ),
                      Transform.translate(
                        offset: Offset(_norm.dx * maxR, -_norm.dy * maxR),
                        child: Container(
                          width: 44,
                          height: 44,
                          decoration: BoxDecoration(
                            shape: BoxShape.circle,
                            color: accent.withValues(alpha: 0.90),
                            border: Border.all(color: Colors.white, width: 1.4),
                            boxShadow:
                                HudTheme.glow(accent, blur: 16, alpha: 0.8),
                          ),
                          alignment: Alignment.center,
                          child: Container(
                            width: 14,
                            height: 14,
                            decoration: BoxDecoration(
                              shape: BoxShape.circle,
                              border:
                                  Border.all(color: HudTheme.bg, width: 2.0),
                            ),
                          ),
                        ),
                      ),
                    ],
                  ),
                ),
              ),
            ),
          ),
        ),
      ],
    );
  }
}

class _OmniPadPainter extends CustomPainter {
  const _OmniPadPainter({required this.accent, required this.norm});

  final Color accent;
  final Offset norm;

  @override
  void paint(Canvas canvas, Size size) {
    final center = size.center(Offset.zero);
    final outerR = (size.width / 2) - 14;

    canvas.drawCircle(
      center,
      outerR,
      Paint()
        ..color = accent.withValues(alpha: 0.24)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );
    canvas.drawCircle(
      center,
      outerR * 0.5,
      Paint()
        ..color = accent.withValues(alpha: 0.14)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );

    final axisPaint = Paint()
      ..color = accent.withValues(alpha: 0.22)
      ..strokeWidth = 1.0;
    canvas.drawLine(
      Offset(14, center.dy),
      Offset(size.width - 14, center.dy),
      axisPaint,
    );
    canvas.drawLine(
      Offset(center.dx, 14),
      Offset(center.dx, size.height - 14),
      axisPaint,
    );

    final diagPaint = Paint()
      ..color = accent.withValues(alpha: 0.10)
      ..strokeWidth = 1.0;
    final d = outerR * math.sqrt1_2;
    canvas.drawLine(center - Offset(d, d), center + Offset(d, d), diagPaint);
    canvas.drawLine(
      center + Offset(-d, d),
      center + Offset(d, -d),
      diagPaint,
    );

    if (norm.distance > 0.05) {
      final maxR = (size.width / 2) - 26.0;
      final tip = center + Offset(norm.dx * maxR, -norm.dy * maxR);
      canvas.drawLine(
        center,
        tip,
        Paint()
          ..color = accent.withValues(alpha: 0.65)
          ..strokeWidth = 2.0,
      );
    }
  }

  @override
  bool shouldRepaint(covariant _OmniPadPainter oldDelegate) {
    return oldDelegate.accent != accent || oldDelegate.norm != norm;
  }
}
```

### 5. `app/lib/widgets/mech_hud_bar.dart`（覆盖替换：故障/急停解除胶囊与 BENCH 调试角标）

```dart
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../models/telemetry.dart';
import '../theme/hud_theme.dart';
import 'chamfer_panel.dart';

class MechHudBar extends StatefulWidget {
  const MechHudBar({
    super.key,
    required this.telemetry,
    required this.lightOn,
    required this.driveMode,
    required this.onToggleLight,
    required this.onToggleDriveMode,
    required this.onEmergencyStop,
    required this.onFaultReset,
  });

  final CarTelemetry telemetry;
  final bool lightOn;
  final DriveMode driveMode;
  final VoidCallback onToggleLight;
  final VoidCallback onToggleDriveMode;
  final VoidCallback onEmergencyStop;
  final VoidCallback onFaultReset;

  @override
  State<MechHudBar> createState() => _MechHudBarState();
}

class _MechHudBarState extends State<MechHudBar> {
  bool _estopFlash = false;

  void _handleEstopTap() {
    HapticFeedback.heavyImpact();
    setState(() => _estopFlash = true);
    widget.onEmergencyStop();
    Future<void>.delayed(const Duration(milliseconds: 280), () {
      if (mounted) setState(() => _estopFlash = false);
    });
  }

  @override
  Widget build(BuildContext context) {
    final t = widget.telemetry;
    final isTurbo = widget.driveMode == DriveMode.turbo;

    final Color connColor;
    final String rssiText;
    switch (t.connectionState) {
      case CarConnectionState.online:
        connColor = HudTheme.cyan;
        rssiText = t.rssi != 0 ? '${t.rssi} dBm' : '已连接';
      case CarConnectionState.connecting:
        connColor = HudTheme.amber;
        rssiText = '握手中';
      case CarConnectionState.noWifiSubnet:
        connColor = HudTheme.crimson;
        rssiText = '未连热点';
    }

    final latencyText = t.isOnline ? '${t.latencyMs} ms' : '-- ms';
    final voltColor = (t.fault == MotorFaultCode.lowVoltage ||
            t.fault == MotorFaultCode.vbatSensorOrNoPower ||
            t.isLowBatteryWarn)
        ? HudTheme.crimson
        : HudTheme.amber;
    final faultActionText = t.isEstopLocked
        ? '${t.fault.label} · 点击解除'
        : '${t.fault.label} · 点击复位';

    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: <Widget>[
        Flexible(
          child: FittedBox(
            fit: BoxFit.scaleDown,
            alignment: Alignment.centerLeft,
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                ChamferGlassPanel(
                  padding:
                      const EdgeInsets.symmetric(horizontal: 11, vertical: 7),
                  child: Row(
                    mainAxisSize: MainAxisSize.min,
                    children: <Widget>[
                      Container(
                        width: 8,
                        height: 8,
                        decoration: BoxDecoration(
                          color: connColor,
                          shape: BoxShape.circle,
                          boxShadow:
                              HudTheme.glow(connColor, blur: 8, alpha: 0.9),
                        ),
                      ),
                      const SizedBox(width: 7),
                      Icon(Icons.wifi, size: 16, color: connColor),
                      const SizedBox(width: 5),
                      Text(
                        rssiText,
                        style: HudTheme.monoBase.copyWith(
                          fontSize: 11.5,
                          fontWeight: FontWeight.w600,
                          color: connColor,
                        ),
                      ),
                      _divider(),
                      Icon(
                        Icons.speed,
                        size: 15,
                        color: HudTheme.cyan.withValues(alpha: 0.8),
                      ),
                      const SizedBox(width: 4),
                      Text(
                        latencyText,
                        style: HudTheme.monoBase.copyWith(
                          fontSize: 11.5,
                          fontWeight: FontWeight.w600,
                          color: Colors.white,
                        ),
                      ),
                      _divider(),
                      Icon(
                        Icons.battery_charging_full,
                        size: 15,
                        color: voltColor,
                      ),
                      const SizedBox(width: 3),
                      Text(
                        t.formattedVoltage,
                        style: HudTheme.monoBase.copyWith(
                          fontSize: 11.5,
                          fontWeight: FontWeight.w600,
                          color: voltColor,
                        ),
                      ),
                    ],
                  ),
                ),
                if (t.hasFault) ...<Widget>[
                  const SizedBox(width: 8),
                  GestureDetector(
                    onTap: () {
                      HapticFeedback.mediumImpact();
                      widget.onFaultReset();
                    },
                    child: ChamferGlassPanel(
                      padding: const EdgeInsets.symmetric(
                        horizontal: 10,
                        vertical: 7,
                      ),
                      backgroundColor:
                          HudTheme.crimson.withValues(alpha: 0.28),
                      borderColor: HudTheme.crimson,
                      glowColor: HudTheme.crimson,
                      glowAlpha: 0.45,
                      child: Row(
                        mainAxisSize: MainAxisSize.min,
                        children: <Widget>[
                          const Icon(
                            Icons.warning_amber_rounded,
                            size: 15,
                            color: Colors.white,
                          ),
                          const SizedBox(width: 5),
                          Text(
                            faultActionText,
                            style: const TextStyle(
                              fontSize: 11.5,
                              fontWeight: FontWeight.w800,
                              color: Colors.white,
                              letterSpacing: 0.5,
                            ),
                          ),
                        ],
                      ),
                    ),
                  ),
                ],
                if (t.isBenchMode) ...<Widget>[
                  const SizedBox(width: 8),
                  ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 9,
                      vertical: 7,
                    ),
                    backgroundColor: HudTheme.amber.withValues(alpha: 0.16),
                    borderColor: HudTheme.amber.withValues(alpha: 0.8),
                    glowColor: HudTheme.amber,
                    glowAlpha: 0.25,
                    child: Text(
                      'BENCH',
                      style: HudTheme.monoBase.copyWith(
                        fontSize: 11,
                        fontWeight: FontWeight.w800,
                        letterSpacing: 1.1,
                        color: HudTheme.amber,
                      ),
                    ),
                  ),
                ],
              ],
            ),
          ),
        ),
        const SizedBox(width: 8),
        Flexible(
          child: FittedBox(
            fit: BoxFit.scaleDown,
            alignment: Alignment.centerRight,
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                GestureDetector(
                  onTap: () {
                    HapticFeedback.selectionClick();
                    widget.onToggleLight();
                  },
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 10,
                      vertical: 7,
                    ),
                    backgroundColor: widget.lightOn
                        ? HudTheme.cyan.withValues(alpha: 0.22)
                        : HudTheme.glassBg,
                    borderColor: widget.lightOn
                        ? HudTheme.cyan
                        : HudTheme.cyan.withValues(alpha: 0.28),
                    glowAlpha: widget.lightOn ? 0.35 : 0.08,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Icon(
                          widget.lightOn
                              ? Icons.flashlight_on
                              : Icons.flashlight_off,
                          size: 15,
                          color: widget.lightOn
                              ? HudTheme.cyan
                              : HudTheme.cyan.withValues(alpha: 0.78),
                        ),
                        const SizedBox(width: 5),
                        Text(
                          widget.lightOn ? '车灯 ON' : '车灯 OFF',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.6,
                            color: widget.lightOn
                                ? Colors.white
                                : HudTheme.cyan.withValues(alpha: 0.82),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                const SizedBox(width: 8),
                GestureDetector(
                  onTap: () {
                    HapticFeedback.mediumImpact();
                    widget.onToggleDriveMode();
                  },
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 10,
                      vertical: 7,
                    ),
                    backgroundColor: isTurbo
                        ? HudTheme.amber.withValues(alpha: 0.16)
                        : HudTheme.glassBg,
                    borderColor: isTurbo
                        ? HudTheme.amber.withValues(alpha: 0.85)
                        : HudTheme.cyan.withValues(alpha: 0.35),
                    glowColor: isTurbo ? HudTheme.amber : HudTheme.cyan,
                    glowAlpha: isTurbo ? 0.28 : 0.10,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Container(
                          width: 6,
                          height: 6,
                          decoration: BoxDecoration(
                            color: isTurbo ? HudTheme.amber : HudTheme.cyan,
                            shape: BoxShape.circle,
                          ),
                        ),
                        const SizedBox(width: 6),
                        Text(
                          '50% 经济',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.4,
                            color: isTurbo
                                ? Colors.white.withValues(alpha: 0.42)
                                : HudTheme.cyan,
                          ),
                        ),
                        Padding(
                          padding: const EdgeInsets.symmetric(horizontal: 4),
                          child: Text(
                            '/',
                            style: TextStyle(
                              fontSize: 11.5,
                              color: HudTheme.cyan.withValues(alpha: 0.4),
                            ),
                          ),
                        ),
                        Text(
                          '100% 狂暴',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.4,
                            color: isTurbo
                                ? HudTheme.amber
                                : Colors.white.withValues(alpha: 0.42),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                const SizedBox(width: 8),
                GestureDetector(
                  onTapDown: (_) => _handleEstopTap(),
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 11,
                      vertical: 7,
                    ),
                    backgroundColor: _estopFlash
                        ? HudTheme.crimson
                        : HudTheme.crimson.withValues(alpha: 0.16),
                    borderColor: HudTheme.crimson.withValues(alpha: 0.9),
                    glowColor: HudTheme.crimson,
                    glowAlpha: _estopFlash ? 0.72 : 0.28,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Icon(
                          Icons.gpp_maybe,
                          size: 15,
                          color: _estopFlash ? HudTheme.bg : HudTheme.crimson,
                        ),
                        const SizedBox(width: 5),
                        Text(
                          '急停 STOP',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w800,
                            letterSpacing: 1.0,
                            color: _estopFlash ? HudTheme.bg : HudTheme.crimson,
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }

  Widget _divider() {
    return Container(
      width: 1,
      height: 15,
      margin: const EdgeInsets.symmetric(horizontal: 8),
      color: HudTheme.cyan.withValues(alpha: 0.25),
    );
  }
}
```

### 6. `app/lib/screens/fpv_cockpit_screen.dart`（覆盖替换：2D 摇杆、环绕键 `_activePointer` 防误触与复位接通）

```dart
import 'dart:math' as math;
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../models/telemetry.dart';
import '../services/mjpeg_stream_service.dart';
import '../services/udp_control_service.dart';
import '../theme/hud_theme.dart';
import '../widgets/chamfer_panel.dart';
import '../widgets/mech_hud_bar.dart';
import '../widgets/radar_standby_view.dart';
import '../widgets/tactical_joystick_2d.dart';
import '../widgets/tactical_slider.dart';

class FpvCockpitScreen extends StatefulWidget {
  const FpvCockpitScreen({
    super.key,
    UdpControlService? udpService,
    MjpegStreamService? streamService,
  })  : _injectedUdpService = udpService,
        _injectedStreamService = streamService;

  final UdpControlService? _injectedUdpService;
  final MjpegStreamService? _injectedStreamService;

  @override
  State<FpvCockpitScreen> createState() => _FpvCockpitScreenState();
}

class _FpvCockpitScreenState extends State<FpvCockpitScreen>
    with WidgetsBindingObserver {
  late final UdpControlService _udp;
  late final MjpegStreamService _stream;
  late final bool _ownsServices;

  final TacticalJoystick2DController _omniCtrl = TacticalJoystick2DController();
  final TacticalSliderController _steeringCtrl = TacticalSliderController();

  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;
  OrbitMacro _activeOrbit = OrbitMacro.none;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _ownsServices = widget._injectedUdpService == null ||
        widget._injectedStreamService == null;
    _udp = widget._injectedUdpService ?? UdpControlService();
    _stream = widget._injectedStreamService ?? MjpegStreamService();

    _udp.telemetry.addListener(_syncLocalIpToStream);
    _udp.start();
    _stream.start();
  }

  void _syncLocalIpToStream() {
    _stream.updateLocalIp(_udp.telemetry.value.localWifiIp);
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.inactive ||
        state == AppLifecycleState.paused ||
        state == AppLifecycleState.detached) {
      _forceStop();
    } else if (state == AppLifecycleState.resumed) {
      SystemChrome.setEnabledSystemUIMode(SystemUiMode.immersiveSticky);
    }
  }

  void _forceStop() {
    _omniCtrl.snapToZero();
    _steeringCtrl.snapToZero();
    if (_activeOrbit != OrbitMacro.none) {
      setState(() => _activeOrbit = OrbitMacro.none);
    }
    _udp.emergencyStop();
  }

  void _handleFaultReset() {
    _omniCtrl.snapToZero();
    _steeringCtrl.snapToZero();
    if (_activeOrbit != OrbitMacro.none) {
      setState(() => _activeOrbit = OrbitMacro.none);
    }
    _udp.sendFaultReset();
  }

  void _setOrbit(OrbitMacro macro) {
    if (_activeOrbit == macro) return;
    if (macro != OrbitMacro.none) {
      HapticFeedback.selectionClick();
    }
    setState(() => _activeOrbit = macro);
    _udp.setOrbitMacro(macro);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _udp.telemetry.removeListener(_syncLocalIpToStream);
    _omniCtrl.dispose();
    _steeringCtrl.dispose();
    if (_ownsServices) {
      _udp.dispose();
      _stream.dispose();
    }
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final safe = MediaQuery.paddingOf(context);
    final leftPad = math.max(20.0, safe.left + 8.0);
    final rightPad = math.max(20.0, safe.right + 8.0);
    final topPad = math.max(14.0, safe.top + 6.0);
    final bottomPad = math.max(20.0, safe.bottom + 8.0);
    final isTurbo = _driveMode == DriveMode.turbo;
    final accent = isTurbo ? HudTheme.amber : HudTheme.cyan;

    return Scaffold(
      backgroundColor: HudTheme.bg,
      body: ValueListenableBuilder<CarTelemetry>(
        valueListenable: _udp.telemetry,
        builder: (context, telemetry, _) {
          return Stack(
            fit: StackFit.expand,
            children: <Widget>[
              RadarStandbyView(
                frameNotifier: _stream.currentFrame,
                connectionState: telemetry.connectionState,
              ),
              Padding(
                padding:
                    EdgeInsets.fromLTRB(leftPad, topPad, rightPad, bottomPad),
                child: Column(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: <Widget>[
                    MechHudBar(
                      telemetry: telemetry,
                      lightOn: _lightOn,
                      driveMode: _driveMode,
                      onToggleLight: () {
                        setState(() => _lightOn = !_lightOn);
                        _udp.setLight(_lightOn);
                      },
                      onToggleDriveMode: () {
                        setState(() {
                          _driveMode =
                              isTurbo ? DriveMode.eco : DriveMode.turbo;
                        });
                        _udp.setDriveMode(_driveMode);
                      },
                      onEmergencyStop: _forceStop,
                      onFaultReset: _handleFaultReset,
                    ),
                    Row(
                      crossAxisAlignment: CrossAxisAlignment.end,
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: <Widget>[
                        TacticalJoystick2D(
                          controller: _omniCtrl,
                          isTurbo: isTurbo,
                          onChanged: (thr, stf) =>
                              _udp.setControls(throttle: thr, strafe: stf),
                        ),
                        Column(
                          mainAxisSize: MainAxisSize.min,
                          crossAxisAlignment: CrossAxisAlignment.end,
                          children: <Widget>[
                            Row(
                              mainAxisSize: MainAxisSize.min,
                              children: <Widget>[
                                _OrbitHoldButton(
                                  label: '↺ 左环绕',
                                  active: _activeOrbit == OrbitMacro.left,
                                  accent: accent,
                                  onPressStart: () =>
                                      _setOrbit(OrbitMacro.left),
                                  onPressEnd: () {
                                    if (_activeOrbit == OrbitMacro.left) {
                                      _setOrbit(OrbitMacro.none);
                                    }
                                  },
                                ),
                                const SizedBox(width: 10),
                                _OrbitHoldButton(
                                  label: '右环绕 ↻',
                                  active: _activeOrbit == OrbitMacro.right,
                                  accent: accent,
                                  onPressStart: () =>
                                      _setOrbit(OrbitMacro.right),
                                  onPressEnd: () {
                                    if (_activeOrbit == OrbitMacro.right) {
                                      _setOrbit(OrbitMacro.none);
                                    }
                                  },
                                ),
                              ],
                            ),
                            const SizedBox(height: 10),
                            TacticalSlider(
                              axis: Axis.horizontal,
                              label: 'STEERING',
                              shortPrefix: 'STR',
                              controller: _steeringCtrl,
                              isTurbo: isTurbo,
                              hapticOnCenter: true,
                              onChanged: (v) => _udp.setControls(steering: v),
                            ),
                          ],
                        ),
                      ],
                    ),
                  ],
                ),
              ),
            ],
          );
        },
      ),
    );
  }
}

class _OrbitHoldButton extends StatefulWidget {
  const _OrbitHoldButton({
    required this.label,
    required this.active,
    required this.accent,
    required this.onPressStart,
    required this.onPressEnd,
  });

  final String label;
  final bool active;
  final Color accent;
  final VoidCallback onPressStart;
  final VoidCallback onPressEnd;

  @override
  State<_OrbitHoldButton> createState() => _OrbitHoldButtonState();
}

class _OrbitHoldButtonState extends State<_OrbitHoldButton> {
  int? _activePointer;

  @override
  Widget build(BuildContext context) {
    return Listener(
      behavior: HitTestBehavior.opaque,
      onPointerDown: (e) {
        if (_activePointer != null) return;
        _activePointer = e.pointer;
        widget.onPressStart();
      },
      onPointerUp: (e) {
        if (_activePointer == e.pointer) {
          _activePointer = null;
          widget.onPressEnd();
        }
      },
      onPointerCancel: (e) {
        if (_activePointer == e.pointer) {
          _activePointer = null;
          widget.onPressEnd();
        }
      },
      child: ChamferGlassPanel(
        padding: const EdgeInsets.symmetric(horizontal: 13, vertical: 8),
        cut: 8,
        backgroundColor: widget.active
            ? widget.accent.withValues(alpha: 0.28)
            : HudTheme.glassBg,
        borderColor: widget.active
            ? widget.accent
            : widget.accent.withValues(alpha: 0.34),
        glowColor: widget.accent,
        glowAlpha: widget.active ? 0.42 : 0.08,
        child: Text(
          widget.label,
          style: TextStyle(
            fontSize: 11.5,
            fontWeight: FontWeight.w800,
            letterSpacing: 0.8,
            color: widget.active ? Colors.white : widget.accent,
          ),
        ),
      ),
    );
  }
}
```

### 7. `app/test/core_services_test.dart`（覆盖替换：协议/单死区/迟滞/MJPEG 单元测试）

```dart
import 'dart:typed_data';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/services/control_math.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';
import 'package:esp32_fpv_hud/services/udp_control_service.dart';

void main() {
  group('ProtocolCodec', () {
    test('encodes 6-field mecanum command, emergency stop, and reset packet', () {
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 120,
          steering: -150,
          lightOn: true,
          driveMode: DriveMode.turbo,
          strafe: -80,
          orbitMacro: OrbitMacro.left,
        ),
        'C:100,-100,1,1,-80,1\n',
      );
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 0,
          steering: 25,
          lightOn: false,
          driveMode: DriveMode.eco,
        ),
        'C:0,25,0,0,0,0\n',
      );
      expect(ProtocolCodec.encodeEmergencyStop(), 'E\n');
      expect(ProtocolCodec.encodeReset(), 'R\n');
    });

    test('parses 2/3/4-field telemetry including fault 6, fault 7, and flags', () {
      final legacy = ProtocolCodec.parseTelemetry('T:11.84,-46\n');
      expect(legacy, isNotNull);
      expect(legacy!.batteryVoltage, closeTo(11.84, 0.001));
      expect(legacy.rssi, -46);
      expect(legacy.fault, MotorFaultCode.ok);
      expect(legacy.isBenchMode, isFalse);
      expect(legacy.isArmed, isFalse);

      final sensorOpen = ProtocolCodec.parseTelemetry('T:0.00,-48,6\n');
      expect(sensorOpen, isNotNull);
      expect(sensorOpen!.fault, MotorFaultCode.vbatSensorOrNoPower);

      final estopBench = ProtocolCodec.parseTelemetry('T:11.50,-52,7,3\n');
      expect(estopBench, isNotNull);
      expect(estopBench!.fault, MotorFaultCode.estopLocked);
      expect(estopBench.isBenchMode, isTrue);
      expect(estopBench.isArmed, isTrue);

      expect(ProtocolCodec.parseTelemetry('X:1,2'), isNull);
      expect(ProtocolCodec.parseTelemetry('T:abc,-40'), isNull);
    });
  });

  group('UdpControlService single-deadzone passthrough', () {
    test('passes raw control values without double deadzone clipping', () {
      final udp = UdpControlService();
      addTearDown(udp.dispose);
      udp.setControls(throttle: 15, strafe: -12, steering: 5);
      expect(udp.throttle, 15);
      expect(udp.strafe, -12);
      expect(udp.steering, 5);
    });
  });

  group('ControlMath & CenterHapticDetector', () {
    test('applyDeadzone zeroes within +-8 and smoothly remaps 9..100 to 1..100', () {
      expect(applyDeadzone(0), 0);
      expect(applyDeadzone(8), 0);
      expect(applyDeadzone(-8), 0);
      expect(applyDeadzone(9), 1);
      expect(applyDeadzone(-9), -1);
      expect(applyDeadzone(54), 50);
      expect(applyDeadzone(100), 100);
      expect(applyDeadzone(-100), -100);
    });

    test('haptic detector uses hysteresis and prevents jitter multi-fire', () {
      final det = CenterHapticDetector();
      expect(det.update(0), isFalse);
      expect(det.update(5), isFalse);
      expect(det.update(0), isFalse);
      expect(det.update(15), isFalse);
      expect(det.update(2), isTrue);
      expect(det.update(-1), isFalse);
      expect(det.update(-5), isFalse);
      expect(det.update(-12), isFalse);
      expect(det.update(12), isTrue);
    });
  });

  group('MjpegFrameParser', () {
    test('extracts complete JPEG frames across chunk boundaries', () {
      final parser = MjpegFrameParser();
      final frame1 = <int>[0xFF, 0xD8, 0x01, 0x02, 0xFF, 0xD9];
      final frame2 = <int>[0xFF, 0xD8, 0xAA, 0xBB, 0xCC, 0xFF, 0xD9];

      expect(parser.addBytes(<int>[0x00, 0x11, ...frame1.sublist(0, 3)]), isEmpty);
      final out1 = parser.addBytes(<int>[...frame1.sublist(3), ...frame2]);
      expect(out1.length, 2);
      expect(out1[0], Uint8List.fromList(frame1));
      expect(out1[1], Uint8List.fromList(frame2));
    });
  });
}
```

### 8. `app/test/fpv_hud_widget_test.dart`（覆盖替换：完整座舱 Widget 测试与清理）

```dart
import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/screens/fpv_cockpit_screen.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';
import 'package:esp32_fpv_hud/services/udp_control_service.dart';

class _FakeUdpService extends UdpControlService {
  int stopCount = 0;
  int resetCount = 0;

  @override
  Future<void> start() async {}

  @override
  Future<void> emergencyStop() async {
    stopCount++;
  }

  @override
  Future<void> sendFaultReset() async {
    resetCount++;
  }
}

class _FakeStreamService extends MjpegStreamService {
  @override
  void start() {}
}

void main() {
  testWidgets('FPV HUD renders 2D omni joystick, orbit buttons, BENCH badge, and fault/estop reset',
      (WidgetTester tester) async {
    tester.view.physicalSize = const Size(844, 390);
    tester.view.devicePixelRatio = 1.0;
    addTearDown(tester.view.resetPhysicalSize);
    addTearDown(tester.view.resetDevicePixelRatio);

    final udp = _FakeUdpService();
    final stream = _FakeStreamService();
    addTearDown(() {
      udp.dispose();
      stream.dispose();
    });

    await tester.pumpWidget(
      MaterialApp(
        home: FpvCockpitScreen(
          udpService: udp,
          streamService: stream,
        ),
      ),
    );
    await tester.pump();

    expect(find.text('等待图传信号'), findsOneWidget);
    expect(find.text('THR 0%  STF 0%'), findsOneWidget);
    expect(find.text('STR 0%'), findsOneWidget);
    expect(find.text('↺ 左环绕'), findsOneWidget);
    expect(find.text('右环绕 ↻'), findsOneWidget);
    expect(find.text('BENCH'), findsNothing);

    udp.telemetry.value = udp.telemetry.value.copyWith(
      connectionState: CarConnectionState.online,
      batteryVoltage: 11.8,
      fault: MotorFaultCode.stallFL,
      isBenchMode: true,
    );
    await tester.pump();

    expect(find.text('BENCH'), findsOneWidget);
    expect(find.text('左前轮故障锁止 · 点击复位'), findsOneWidget);
    await tester.tap(find.text('左前轮故障锁止 · 点击复位'));
    await tester.pump();
    expect(udp.resetCount, 1);

    udp.telemetry.value = udp.telemetry.value.copyWith(
      fault: MotorFaultCode.estopLocked,
    );
    await tester.pump();
    expect(find.text('急停已锁定 · 点击解除'), findsOneWidget);
    await tester.tap(find.text('急停已锁定 · 点击解除'));
    await tester.pump();
    expect(udp.resetCount, 2);

    await tester.tap(find.text('急停 STOP'));
    await tester.pump(const Duration(milliseconds: 350));
    expect(udp.stopCount, 1);
  });
}
```

---

## 七、 六阶段受控上电与量化证据放行 SOP

> **安全禁令**：彻底废除原 v1 方案中“戴手套用手捏住旋转车轮测堵转”的步骤！旋转轮轴与麦轮斜辊存在卷夹伤害风险，且未验证硬件限流前人为硬堵极易炸管。所有测试严格按以下 **Stage 0 → Stage 5** 逐级解锁，上一级无实测记录禁止进入下一级。

### Stage 0：断电实物准入与逐针核线（不接电池、不接 USB、不插电机）

- [ ] **留存实物档案**：拍摄 Yahboom 四路驱动板正反面高清微距照片，确认并记录：
  - 驱动芯片型号（4× `AT8236`）、采样电阻 `R_ISEN` 丝印阻值，核算硬件限流值；
  - **板上 2 颗绿色直插电解电容耐压丝印**（确认是否为 `16V`/`25V`/`35V`）及板载降压芯片型号（因商品标注 `5-12V` 而 3S 满电 `12.6V`，必须在输入端外并 `2×1000μF/35V` + `SMBJ20A` TVS 吸收尖峰）；
  - 核对电机动力走线：优先使用 `PH2.0-6P` 旁的独立 2P 动力焊盘/插座（若仍走 `PH2.0-6P` 则保持 `CONNECTOR_DERATE_2A_MODE = 1`）。
  - DC-DC 降压芯片型号（确认输入耐压 $\ge 36\text{V}$）。
- [ ] **核对极性与通断**：
  - 万用表二极管/电阻档核对 `SMBJ20A` 单向 TVS（色环阴极接 `VM+`）、`2×1000μF/35V` 电解电容正负极；测 `VM+` 对 `PGND`、`5V` 对 `GND` 无直接短路。
  - 确认电池经 BMS 保护板负极 **`P-`**（**严禁接 `B-`**）走 `16AWG` 主线直接接驱动板蓝端子 `-` 汇流点，再单根引出 `GND` 至 DC-DC 与 ESP32，且平衡口负极为 `B-` 不得接入逻辑地。
  - **两板接线红线**：ESP32 与 Yahboom 驱动板之间**仅连接 `TX(GPIO17)↔RX`、`RX(GPIO18)↔TX`、`GND↔GND` 三线**，严禁把驱动板 UART 口的 `5V` 线接往 ESP32（与外部 DC-DC 5V 冲突）！
- [ ] **逐针核对四组 6P 电机/编码器线序**：
  - 对照电机尾板丝印与 Yahboom 板丝印 `M+ / M- / GND / 3V3 / HxA / HxB` 逐针核通，确认动力线与编码器线无错位。

### Stage 1：限流稳压电源仅验供电轨、串口电平与安全锁止逻辑（不插 4 路电机、不接 3S 锂电）

- [ ] **单独调准 5V 轨、11:1 分压与 UART 空闲电平**：先拔开进入 ESP32-S3 的 `5V` 跳线和 `GPIO 17/18` 串口线。用可调限流台式电源（设定 **`12.0V / 限流 0.8A`**，全路径走 XT60 防呆接头）接入总开关输入端，实测 DC-DC 输出稳定在 **`5.00V～5.15V`**，实测 `100kΩ/10kΩ`（11:1）分压中点电压约为 **`1.09V`**（`< 3.3V`）；同时万用表实测 Yahboom 驱动板串口 `TX` 引脚对 `GND` 空闲电压为 **`3.3V`**（确认非 `5V` 后再接 `GPIO 18`）。
- [ ] **验证编码器 `$MTEP` 通信与断线保护**：
  - 断开外部 5V 跳线，仅用 USB 连接 ESP32-S3 的 **`UART / COM` 口**烧录 v2.2 固件并打开 `python3 tools/serial_monitor.py`（观察约 5 秒后打印的栈余量 `HighWaterMark`）。
  - 插上 1 路电机编码器到 Yahboom 板（不插动力或限流 `0.8A`），接通 `12.0V` 与 `TX/RX/GND`，手转车轮确认串口 `RPM` 随转动变化（证明 `$upload:0,1,0#` 与 `$MTEP` 回包打通）。
  - **拔掉 ESP32 `TX` 线验证驱动板失联保护**：低速转动时拔除 `GPIO 17 (TX)` 线，观察驱动板是否停止输出并记录行为。
  - **采样断线锁止验收**：此时未接 12V，串口与手机 App 必须立即报 `Fault=NO_12V_OR_ADC_OPEN`（App 顶部弹出红色「**未接12V动力/采样断线 · 点击复位**」），点击复位必须被固件拒绝（`[拒绝复位]`），推摇杆 `PWM%` 全程死锁为 `[0,0,0,0]`。
  - **拔掉电脑 USB**，插回外部 `5V` 供电跳线，用台式电源给母线输入 `11.8V / 0.8A`：手机连热点打开 App，验证：① 按住摇杆不回中连接时保持 `DISARMED` 不输出；② 松手回中约 `0.2s` 后切换为 `ARMED`；③ 点击 `急停 STOP` 立刻**锁存 `ESTOP_LOCKED`（故障码 `7`）**，松手不自启，必须手动点击顶部红色胶囊解除并回中 5 帧后才恢复；④ 断开手机 Wi-Fi 约 300ms 软超时归零刹停、超过 1000ms 硬超时退回 `DISARMED`；⑤ 分别断开分压**上臂 100kΩ 端**（`<6.5V`）与**下臂 10kΩ 端**（`>14.5V`），确认滤波+确认约 300ms 内均锁存故障码 `6`；⑥ 台式电源缓慢下调至 `10.4V` 持续 `1s` 触发 `LOW_VOLT` 锁死，回调至 `11.5V` **验证绝不自动恢复**，点击 App 复位并回中后才恢复待命使能。

### Stage 2：信号注入测堵转锁止 + 单轮架空低能量校准（限流电源 `12.0V / 2.5A`，严禁接 3S 锂电）

> **注意**：使用普通台式稳压电源做电机减速测试时，由于多数台式电源只能吐出电流不能吸收回灌电流，驱动板 `VM` 端必须已并联好 `2×1000μF/35V` 电容与 `SMBJ20A` TVS，且从低速（经济模式 `<30%` 推杆）逐步起测。

- [ ] **无接触信号注入测堵转保护（替代捏轮！）**：
  - 仅接左前轮 `FL` 电机动力线，**暂时拔掉 `FL` 编码器 `A/B` 信号线**（模拟转速为 0 的堵转信号），底盘架空。
  - 观察串口 `PWM%`：当 `PWM%` 越过 `15%` 阈值（如轻推油门 30%～40%）后，确认在 **约 800ms 内**自动触发 `STALL_FL (低占空比持续卡滞过流)` 断电锁存；复位后再推高油门使 `PWM%` 越过 `32%` 阈值，确认在 **约 240ms 内**立即触发 `STALL_FL (大电流快速堵转)` 锁存且松手不自启！
- [ ] **单轮开环转向与编码器极性校准**：
  - 断电插回 `FL` 编码器线。先不推摇杆，用手**向前**拨动架空的 `FL` 轮，观察串口 `RPM[0]` 必须为**正数**（若为负，将 `ENC1_DIR_SIGN` 改为 `-1`）。
  - 临时设 `OPEN_LOOP_CALIB_MODE = 1`（或经济模式极轻推向前 `15%`），确认 `FL` 轮实际**向前**旋转（若向后转或立刻报 `极性反接(正反馈反转)`，将 `M1_DIR_SIGN` 改为 `-1`）。
  - 切回闭环 `OPEN_LOOP_CALIB_MODE = 0`，记录单轮空载电流、加减速与正反转切换（观察 60ms 慢衰减换向互锁平顺无冲击）时的 `VM` 最高电压峰值与 `5V` 最低电压。
  - 硬件斩波限流值 $I_{\text{trip}}$ 核验：优先按实测 $R_{\text{ISEN}}$ 与 $V_{\text{REF}}$ 按 $I_{\text{trip}} = \frac{V_{\text{REF}}}{10 R_{\text{ISEN}}}$ 核算（确认 $\le 3.3\text{A}$）；若需实测平台，在**断电状态**用机械夹具固定锁死单轮输出轴，台式电源限流设 `4.0A`，使用短时满占空比测试固件配合示波器电流探头测斩波电流平台值。

### Stage 3：四轮架空全向与环绕运动学联调（限流电源 `12.0V / 5.0A`）

- [ ] 断电接入全部 4 路电机与编码器，四轮悬空，逐轮重复 Stage 2 完成 `ENC1~4_DIR_SIGN` 与 `M1~4_DIR_SIGN` 极性校准（注：架空仅能验证电机转向与编码器极性，麦轮滚子装反需在 Stage 4 落地横移验证）。
- [ ] **全向运动学方向核验**：
  - **前推 `THR +`**：四轮全部向前转，稳态 `RPM` 一致。
  - **右推 `STF +`**：`FL` 前转、`FR` 后转、`RL` 后转、`RR` 前转。
  - **右打转向 `STR +`**：`FL / RL` 前转，`FR / RR` 后转。
  - **按住 `↺ 左环绕`**：后排两轮（`RL/RR`）实测 `RPM` 明显高于前排两轮（`FL/FR`，比例约 `1.8 : 1`）。

### Stage 4 & Stage 5：接入带保护 3S 锂电、由轻载到 4kg 重载落地放行

- [ ] **电池上车与合闸浪涌核检**：用平衡口测电表测量 3S 电池三节单芯电压（如 `3.85V / 3.85V / 3.86V`），确认最大单节压差 **`< 0.05V`**，确认 `3S 30A` BMS 保护板（负极走 **`P-`**）与主保险丝（首轮 `15A`）连接紧固，插好 `BB 响`（设 **`3.55V`**）。**空载连续合闸 10 次**，验证 BMS 不发生浪涌误跳（若误跳需加 `XT90-S` 或 NTC 预充电阻）。
- [ ] **空车（~2kg）50% 经济档平地测试**：验证前后、**纯横移实际方向（核查麦轮滚子未装反）**、斜 45° 平移、0.55m 目标环绕与松杆停车的轨迹平顺性。
- [ ] **满载（4kg）持续横移与动态换向温升验收**：
  - 在目标地面连续执行 3 分钟麦轮左右横移 + 多次前进/后退换向 + 急停 `STOP`。
  - 停机立刻用红外热像仪或点温枪测量 4 颗 `AT8236` 芯片表面、**母线 `1000μF/35V` 电解电容**、电机动力插头（尤其 `PH2.0`）、总开关与 DC-DC 电感温度，填写下方放行记录表。

### 整车安全放行量化记录表（全项达标签字后正式交付日常使用）

| 验收项目 | 实测记录值 | 放行合格红线 | 是否达标 |
| :--- | :--- | :--- | :---: |
| 3S 电池三节初始单芯电压 / 最大压差 | `___V / ___V / ___V`（压差 `___mV`） | 单节压差 `< 50mV`，已配 3S 30A BMS（接 `P-`） | [ ] |
| 四路编码器 `A/B` 排针实测高电平 | `FL:__V FR:__V RL:__V RR:__V` | 不得 `> 3.4V`（无 5V 上拉；接入 ESP32 上拉后 `3.0~3.4V`） | [ ] |
| 单路硬件限流斩波值 $I_{\text{trip}}$（核算/实测） | `R_ISEN = ___Ω`，实测 `___ A` | 独立端子 `≤ 3.3A`；PH2.0 端子 `≤ 2.2A` | [ ] |
| 满载急减速 / 换向时 `VM` 母线最高峰值 | `___ V` | `< 28.0V`（对 35V 电容/36V 降压留裕量） | [ ] |
| 四轮齐起瞬态 `5V` 逻辑轨最低电压 | `___ V` | `≥ 4.75V`（ESP32-S3 零复位） | [ ] |
| 4kg 连续横移 3 分钟 `AT8236` 最高壳温 | `___ °C`（环温 `___ °C`） | 壳温 `< 85°C` | [ ] |
| 4kg 连续横移 3 分钟母线电容 & 插头温升 | 电容 `___°C` / 插头 `+___°C` | 电容 `< 65°C`；插头温升 `< +25°C` | [ ] |
| 故障/急停/失联/上下臂断线锁止不自启验证 | 上下臂断线 / 欠压 / 堵转 / 急停 / 失联 | 100% 锁止且复位回中前绝不自启 | [ ] |

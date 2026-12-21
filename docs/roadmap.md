# 项目演进路线图

## 已完成里程碑：Phase 1 — 4WD 520 麦轮闭环执行底座（v2.2 现网运行态）
详见主基线方案：[upgrade_plan/4wd_fpv_v2.md](../upgrade_plan/4wd_fpv_v2.md)
- [x] `ESP32-S3-N16R8` + Yahboom 四路 `AT8236` 串口编码器闭环驱动，完成 5 轮实车路试标定（逐轮死区与 PI/前馈定型）
- [x] 三态安全状态机（`DISARMED` / `ARMED` / `FAULT_LATCHED`）、两级看门狗（`300ms / 1000ms`）、`3S` 电池 `11:1` 采样保护与主机单元测试
- [x] 2MB PSRAM + 9MB FFat 两级黑匣子日志系统、USB 导出与 Python 诊断报表链路
- [x] 双板物理隔离独立 `ESP32-S3-CAM`（`OV5640`，静态 IP `192.168.4.20:81/stream`）低延迟图传与在线调参
- [x] Flutter iOS FPV HUD v2（2D 全向摇杆、旋转滑杆、Orbit 目标环绕、故障与 `BENCH` 状态透传）

---

## 终极演进蓝图：三层大脑架构（云端大脑 + 中脑 + ESP32 小脑）
完整架构核实、四维电气 SOA 核算、通信/拓扑契约与分阶段 BOM 详见：[upgrade_plan/three_tier_brain_plan.md](../upgrade_plan/three_tier_brain_plan.md)

### Phase 2：完善小脑（当前推进）
- [ ] 加装**亚博智能九轴 AHRS 角度姿态传感器**（接 `UART2 GPIO 10/11`，尼龙柱/无磁柱刚性硬连接至二层中心，默认 6 轴模式 + 片内 DLPF 滤波）
- [ ] 在 `ChassisControl` 扩展 **Heading Hold 航向锁定**、**无头模式（Field-Centric）** 与 **编码器+IMU 融合里程计 `(x, y, θ)`**（统一 ROS REP-103 坐标系）
- [ ] 扩展 UDP `8888` 兼容字段（`drive_flags`、`Z\n` 清零、位姿遥测）及 `BBL2` 黑匣子字段，预留 `GPIO 19/20` 原生 USB CDC（`*XX` 校验和）接口

### Phase 3：中脑感知与自动避障
- [ ] 四路电机动力线改走驱动板独立 `2P` 大电流端子并实测温升达标，解除 `CONNECTOR_DERATE_2A_MODE` 降额
- [ ] 二层加装 **`RDK X5 (8GB)`**（接入独立 Rail B `5.1V/6A` 降压轨与 `5A` 支路保险丝），经断 `VBUS` 的 USB CDC 直连小脑
- [ ] 三层加装 360° ToF 激光雷达（`MS200` / `T-mini Plus`）与 MIPI-CSI / 深度相机，打通局部代价地图、自动避障、拓扑建图与 `10.80V` 自动安全关机联动

### Phase 4：云端大脑自然语言交互与拓扑任务规划
- [ ] 为 `RDK X5` 配齐带硬件 AEC 的 USB 麦克风阵列 + 功放喇叭（喇叭距 IMU `≥ 100mm`），切为路由器 STA 联网
- [ ] 部署云端多模态实时语音网关与 Function Calling 原子技能工具集，实现基于拓扑地图的多步自然语言任务规划与断网安全退化

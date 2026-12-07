# Windows 任务管理器 GPU 占用率方案备忘（暂不实施）

**状态：** 已记录设计方案，暂缓实施（优先保持当前零额外同步开销的稳定状态）。  
**适用范围：** Xiaomi Pad 7 (`uke`, Adreno 732) 与 Xiaomi Pad 6S Pro (`sheng`, Adreno 740) 共用的 `Adreno740-KMD` + Mesa Turnip 栈。

---

## 1. 背景与原因

- Windows 任务管理器的 `\GPU Engine(*)\Utilization Percentage` 由内核 `dxgkrnl` / `VidSch` 统计，**只计算通过 WDDM DMA 提交通道（`DxgkDdiSubmitCommand` / `DxgkDdiSubmitCommandVirtual` → `DXGK_INTERRUPT_DMA_COMPLETED`）的在途时间**。
- WDDM 2.7 的 `DXGKQAITYPE_NODEPERFDATA` 与 `DXGKQAITYPE_ADAPTERPERFDATA`（[ddi.c](../drivers/adreno740/kmd/src/ddi.c) 已实现）仅包含频率、电压、内存/PCIe 带宽、功耗与温度字段，**没有占用率字段**，KMD 无法直接向系统上报硬件 `busy%`。
- 当前 UMD（Turnip Vulkan、Zink OpenGL、DXVK D3D11、vkd3d-proton D3D12 及 DWM 合成）均通过私有 `D3DKMTEscape`（`MsmEscape`）向 Adreno 硬件环形缓冲区提交渲染任务；硬件侧 `devfreq`（`hw.c`）已有真实 `busy%` 采样（如 `busy=2%..58%`），但 `VidSch` 不可见，因此任务管理器 `3D` / `Copy` 曲线常驻 `0%`。
- 在当前 UMA 架构下，所有上层图形 API 底层都汇流到 `vulkan_freedreno.dll`（Turnip），因此只需改造 **KMD + Mesa Turnip** 即可覆盖全栈。

---

## 2. 备选实施路径

### 方案 A：保留原 `D3DKMTEscape`，额外补发轻量 `D3DKMTSubmitCommand`

- **实现方式**：
  1. Mesa Turnip（`vulkan_freedreno.dll`，需同时包含 ARM64 与 WOW64 x86 版本）在 Node 2（`3D` 虚拟寻址节点，[ddi.c](../../Adreno740-KMD/src/ddi.c#L792-L802) 已支持 `NoPatchingRequired=1`、`DmaBufferSize=0`）创建 WDDM 虚拟上下文。
  2. 每次 `MSM_SUBMIT` 返回硬件 `hwFence` 后，顺带调用一次轻量 `D3DKMTSubmitCommand`（把 `hwFence` 写入 `PrivateDriverData`）。
  3. KMD 在该 `hwFence` 真正通过硬件退休中断完成时，触发对应的 `DXGK_INTERRUPT_DMA_COMPLETED`。
- **性能损耗估算**：
  - GPU 硬件本身 **~0% 损耗**。
  - 单次 `vkQueueSubmit` 增加 **~15–40 µs** CPU 内核提交与 `VidSch`/DPC 开销。
  - 常规负载（1–10 次提交/帧）：约 **1%–3%** 帧率影响；高碎包场景（50–100+ 次微提交/帧）：约 **3%–8%** CPU 侧影响。

### 方案 B：将 `MSM_SUBMIT` 合并进单次 `D3DKMTSubmitCommand`

- **实现方式**：
  1. 用单次 `D3DKMTSubmitCommand` 的 `PrivateDriverData` 直接携带原 `MSM_SUBMIT` 载荷，替代原有的 `D3DKMTEscape` 提交通路。
  2. KMD 在 `DxgkDdiSubmitCommandVirtual` 中直接入环并记录 `(NodeOrdinal, SubmissionFenceId) <-> HwFence`，硬件退休后上报 `DXGK_INTERRUPT_DMA_COMPLETED`。
- **性能损耗估算**：
  - GPU 硬件本身 **~0% 损耗**。
  - 省去一次独立 `Escape` 内核切换，仅比现行路径多 **~10–25 µs**/次提交（与商用 WDDM 驱动开销同量级），常规负载影响 **< 1%–2%**。

---

## 3. 工程前置条件与风险（方案 A/B 共用）

1. **禁止在 `EngThread` 串行阻塞等待**：
   当前 [eng.c](../../Adreno740-KMD/src/eng.c#L337-L344) 为单线程阻塞等待 `HwWaitFenceEx`。若直接用于真实 WDDM 提交追踪，必须在 **GIC_SPI 300 硬件中断 / DPC** 中异步扫描已退休的 `HwFence` 队列并批量通知 `DXGK_INTERRUPT_DMA_COMPLETED`，避免阻塞后续提交或触发 **Windows 2 秒 TDR 重置**。
2. **双架构 UMD 同步发布与回归成本**：
   Turnip 需同时重新编译并随包分发 `vulkan_freedreno.dll`（ARM64）与 `vulkan_freedreno_x86.dll`（WOW64 x86），并重新验证 Vulkan / Zink / DXVK / vkd3d-proton 全套用例稳定性。

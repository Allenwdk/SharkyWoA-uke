# 小米平板 7 图形与视频驱动

本次发布包含 Adreno 732 `2.19.1.0` 和 Iris v3 `2.6.1.3`，适用于 Windows 11 ARM64 上的 SM7675。内屏原生模式为 3200×2136，支持 60 Hz 和 120 Hz。驱动保留上游的设置接口，随包提供命令行验证工具。

## 源码与构建

[部署清单](uke-graphics-sources.json) 固定了五个仓库的完整提交号。下表列出各自纳入的 SharkyWoA `main` 版本。CI 通过四个 Git 子模块读取图形源码，Iris 从同级工作目录单独构建。

| 仓库 | 上游提交 | uke 适配 |
| --- | --- | --- |
| Adreno740-KMD | `b72a300` | WDDM 2.7、A732 固件与电源管理、双管线缩放、显示中断、显存回收与 S4 |
| Adreno740-UMD-Mesa | `219d03f` | Turnip、Zink、原生 Freedreno、FD732 识别和 VidMm 分配 |
| Adreno740-D3D11-DXVK | `7a4fb8a` | DXVK、共享纹理、按 Iris 返回的能力过滤 D3D11VA 配置 |
| Adreno740-D3D12-VKD3D | `c91987f` | vkd3d-proton 从实际适配器读取设备信息 |
| QcomIris | `4e40ea7` | Iris v3、SM7675 电源时序和 SMMU、双架构 Media Foundation 转换器 |

图形编译流程和测试同步至 SharkyWoA-sheng `a98d186` 的图形部分。保留上游 AV1 配置测试，同时根据 SM7675 固件返回的编解码掩码筛选实际可用的配置。

在集成仓根目录运行以下命令。默认目录结构为本仓与清单中的五个仓库、`SM8550Kit` 和 `SharkyWoA-sheng` 同级。构建前用清单检查这五个检出的版本。

```bash
manifest=docs/uke-graphics-sources.json
python3 scripts/verify_uke_provenance.py sources .. --manifest "$manifest"
git submodule update --init --recursive
```

按照 [图形 CI](../.github/workflows/adreno740-ci.yml) 的 Mesa、D3D11、D3D12 六个用户态构建任务生成 ARM64X 和 x86 两套文件。Mesa 基线为 `3b45ed48e81f5237e66199add1d4aaa25150e270`。两个架构均先应用 Turnip 覆盖层和 `apply_uke.py`，再构建 Zink 和原生 Freedreno。把六组产物中的 12 个 DLL 和 2 个 ICD JSON 放到 `dist/adreno-upstream/umd`。带有 `740` 的文件名沿用上游 ABI，运行时设备标识应为 `0x43030B00`。

只编译内核时可运行 `bash drivers/adreno740/scripts/build_kmd_local.sh dist/rebuild/kmd`，默认使用 KMD 子模块。设置 `KMD_ROOT` 可指向独立检出目录。该入口与打包器共用源文件列表、版本资源和警告检查。

Linux 打包使用 Python 3.11+、Clang、LLD、llvm-rc、LLVM-MinGW、SDK/WDK 10.0.26100.0、osslsigncode 和本机测试证书。Iris 样本生成还需带 libx264、libx265 和 libvpx 的 FFmpeg。将 LLVM-MinGW 的 `bin` 加入 PATH，准备好 `dist/host-tools`。下列命令使用独立的输出目录。打包器会重建输出内容。

```bash
python3 scripts/build_uke_gpu_pack.py --out dist/rebuild/packs/gpu
python3 scripts/build_uke_vpu_pack.py --fw dist/qcomiris-pack/fw_video/vpu30_2v.mbn --out dist/rebuild/packs/vpu
python3 scripts/verify_uke_provenance.py rebuilt dist/rebuild/packs --manifest "$manifest"
```

重建检查覆盖 16 个 PE 文件、两份 INF 和两份 ICD 描述。它会排除签名与编译时间等会变化的元数据。部署检查还会校验含签名的原始字节和两个 CAT。使用 `deployed` 模式时，指定两份驱动包的共同目录，清单中 22 个文件的名称各须出现一次。历史部署仍可使用脚本的默认清单。

## 签名、安装与回退

1. 在目标平板上确认有效的测试签名环境。记录当前驱动的发布名称，用 `pnputil /export-driver` 分别导出显卡和 Iris 包。另存当前设置和固件摘要。
2. GPU 固件来自对应设备的原厂镜像，放在 `%SystemRoot%\System32\drivers\adreno732`。Iris 使用 `%SystemRoot%\System32\drivers\WinUkeFw\fw_video\vpu30_2v.mbn`。原厂固件单独核对，保留在本机。
3. 每个待签目录只放 INF、去掉临时签名的 SYS 和 INF 引用的用户态文件。在平板上用 ARM64 SignTool 对 SYS 作 SHA-256 测试签名，用 `New-FileCatalog -CatalogVersion 2.0` 在目录外生成 CAT，再签署 CAT。核验 SYS、CAT 和目录成员后立即清除临时 PFX、SignTool 和临时导入的私钥。单独保存签后的文件。
4. 在管理员终端用 `pnputil /add-driver` 配合对应 INF 和 `/install` 安装，处理返回的重启请求。使用 System32 和 SysWOW64 下各自的 `regsvr32.exe` 注册同目录的 `WinQcomIrisMft.dll` 和 `WinQcomIrisMft_x86.dll`。检查设备状态、实际版本、Driver Store 与系统目录中装入的文件、两种注册表视图以及以下回归项目。
5. 出现异常时先保存事件、转储、`%PUBLIC%\adreno732.log`、`adreno732_prev.log` 和 `winuke_iris.log`。确认需要回退后，在设备管理器中为对应设备选择已导出的旧 INF，恢复成套用户态文件和匹配的 MFT 注册。重启后重新核验版本与功能。单独把低版本包添加到 Driver Store 不能保证 Windows 选用它。

## 显示与 OpenGL 设置

内屏宽幅缩放默认启用。符合条件的画面由 VIG0、VIG1 和 QSEED4 协同缩放。服务设置位于 `HKLM\SYSTEM\CurrentControlSet\Services\Adreno732\Parameters`。

| REG_DWORD | 默认值 | 含义 |
| --- | --- | --- |
| `WideQseedEnabled` | 1 | 设为 0 后，下次驱动启动时关闭双管线缩放 |
| `PanelStretchFill` | 0 | 0 保持比例，1 拉伸至全屏 |

实时缩放使用 [转义接口](../drivers/adreno740/kmd/src/adreno740_escape.h) 的 `TOPAZGPU_NR_PANEL_SCALING`（`0x1008`）。将 `topazgpu_panel_scaling` 清零，`op=0` 查询，`op=1` 写入 `stretch_fill`。仅需持久化时设置 `flags=1`。检查调用状态与返回错误码，保留位必须为零。

OpenGL 在进程首次调用时选择后端。选择顺序为环境变量 `A740_OGL_ENGINE`、`Software\WinSheng\OpenGL\Apps` 下以可执行文件名命名的值、`Software\WinSheng\OpenGL` 下的 `Engine`。两个架构均在 64 位注册表视图先查 HKCU，再查 HKLM。取值为 `zink`（默认）、`freedreno` 或其别名 `native`。修改后重启应用即可。

## 实机回归

* 在交互桌面运行 `WinUkeStage3Verify.exe`，核实 Vulkan 设备、GL 读回及 DXGI。分别以 `zink`、`freedreno` 为参数运行 `ogl-aarch64.exe` 和 `ogl-i686.exe`，检查交换前后的 RGBA 数据。
* 在两种架构下运行 `shared-*.exe` 和 `d3d12-*.exe`。前者在生产者释放设备后继续验证共享纹理和视频配置，后者核验命令队列、栅栏与逐字节读回。
* 在空闲桌面运行 `exit-aarch64.exe` 和 `exit-i686.exe`。无参数时读取系统显存对象数和占用。传入 `release` 检查正常释放，传入 `exit` 在八张纹理读回后带着资源退出当前测试进程。再无参数运行，检查对象数和占用是否回到基线。系统计数会受其他图形程序影响。
* 在 Iris 工具目录中以管理员权限运行 `iris_verify.exe` 与 `iris_readback.exe`。解码掩码应为 `0x7`，H.264、HEVC、VP9 的每帧 24,576 字节 NV12 数据应与软件解码一致。H.264 与 HEVC 应能编码。此固件拒绝 AV1 会话，MFT 与 D3D11VA 均不应宣告 AV1。
* `panel.exe` 无参数时列出模式。`panel.exe 1600 1068 120 0` 测试等比放大，`panel.exe 1920 1080 120 1` 测试全屏拉伸。检查中线、运动连续性、DWM 帧率与驱动的双管线提交日志。退出时核对原模式和缩放设置已恢复。
* S4 前记录启动事件、桌面会话和 DWM、Explorer 进程号。唤醒后验证 Kernel-Boot 27 类型为 2，Kernel-Power 42、107、507 齐全，同一会话中显示 SMMU、GMU、Iris D0 和硬件垂直同步已恢复。重新解锁、打开文件夹并重复图形和编解码测试。区分可恢复的中断超时、未恢复的软件回退和系统复位。

# Pad 7 全驱动上游同步计划 · 2026-12-12

目标是将各基线分支中仍有效的驱动改动全部送到对应上游，并把上游已有的修复带回本地。最终按文件、接口和构建结果验收。以下引用固定到盘点时的提交，均为本地试合并，未推送。

## 一、先确定交付范围

| 组件 | 本地提交 | 目标仓库与基线 | 本地独有 / 上游独有提交 | 直接试合并冲突文件 |
|---|---|---|---:|---:|
| BSP | `f79495c` | [MuxYang/uke-woa-repository](https://github.com/MuxYang/uke-woa-repository/tree/main) · main `f995398` | 61 / 33 | 36 |
| UEFI、ACPI | `7915ce34` | [MuxYang/Mu-Silicium-uke](https://github.com/MuxYang/Mu-Silicium-uke/tree/uke) · uke `739df8f9` | 15 / 17 | 2 |
| Adreno 732 KMD | `11b4570` | [MuxYang/uke-woa-adreno732](https://github.com/MuxYang/uke-woa-adreno732/tree/main) · main `7245002` | 12 / 10 | 8 |
| QcomIris | `a795eca` | [SharkyWoA/QcomIris](https://github.com/SharkyWoA/QcomIris) · main `4e40ea7` | 12 / 0 | 0 |
| Mesa | `0f77b3f` | [SharkyWoA/Adreno740-UMD-Mesa](https://github.com/SharkyWoA/Adreno740-UMD-Mesa) · main `c80918e` | 2 / 4 | 0 |
| D3D11 | `8869353` | [SharkyWoA/Adreno740-D3D11-DXVK](https://github.com/SharkyWoA/Adreno740-D3D11-DXVK) · main `8b69bde` | 3 / 5 | 0 |
| D3D12 | `c91987f` | [SharkyWoA/Adreno740-D3D12-VKD3D](https://github.com/SharkyWoA/Adreno740-D3D12-VKD3D) · main `c91987f` | 0 / 0 | 0 |

集成仓库 Allenwdk/SharkyWoA-uke 在本次文档前为 `aadf8a3`，比自身 origin/main 多 8 个提交。打包、安装器和离线工具留在集成仓库。各上游合入后更新 `components.toml`、四个图形子模块的来源和提交、Iris 构建来源。当前 BSP 和 UEFI 固定值仍是 `27287ed` 和 `9d18f38`。验证空目录可检出所有引用，避免发布包继续取旧代码。

以各项目约定的基线分支为准。旧工作树的 `b01ae03` 是熄屏退避实验，`0f48ebd` 和 `573b7d0` 所在分支是旧 Wi-Fi 恢复路径。它们不属于本轮实测基线，单列复核，不把旧固件状态机叠加回去。USB 和 DP 的旧分支按最终功能核对。本地参考树、存档、固件、用户配置及签名材料均不进入 PR。

## 二、BSP 分六批，逐批从上游最新 main 建分支

上游已通过 #20–24 收录早期拆分的改动。`e38c1f0` 还删除了重复的笔代码。以这个提交为**内容对照点**，避免重复提交。它不是双方的 Git 共同祖先。DAG 中的共同祖先为 `f25c088` 和 `9455b0c`。

对照点至本地的 drivers/ 有 79 个变动文件，覆盖 14 个驱动和 common。对照点至上游有 39 个。两端最终有 91 个不同文件，其中本地独改 52 个、上游独改 12 个、双方改动 27 个。另有验收文档、驱动清单和源码快照。GPL 触屏组件和 BSP 内 uke-gpu 目录均无差异。

| 顺序 | PR 内容 | 合并要点与验证 |
|---|---|---|
| B1 | common、soc-arb、QUP I²C/SPI/UART、GPIO | 合并时钟、RPMh、SMMU 的 D0 重放和仲裁注销状态，保留上游 UkeArbClientConnectEx 诊断。按 GPIO 触发配置、清旧锁存、放行的顺序启用。只固定 TLMM 和 I²C3 中断，Pogo 超时禁止轮询重发。核对四个 I²C 控制器、SPI 输入和 UART。 |
| B2 | QTEE、键盘、笔助手 | D0 退出时释放安全对象。UkeKbdTryBootloaderFirmwareUpload 返回真实状态，上传中断后复位并重传，认证后再放行 HID。保留 GPIO 100 姿态、Hall、Slate 一秒重试、被动级复位和空闲重认证。只带入 UkePenProRadio.cpp 的熄屏行为。覆盖插拔、翻折、背光、认证失败及长时间空闲后的真实输入。 |
| B3 | ADSP、SSC、common 的 adsp_ioctl.h | 使监听取消、FastRPC 客户端 ID 和映射重建配套落地。保留上游仲裁引用释放、非致命传感器 PD 事件处理、目录探测及对应测试。核验关机耗时、传感器实时数据和电池通信。 |
| B4 | 音频 | 在 uke_audio_hw.c 合并 D3 撤销就绪、D0 首流重新验证 SID、页表和时钟，以及上游扬声器启动、麦克风默认值和工作线程退出。与 B3、固件 F1 联测，覆盖锁屏首流、提示音、录音和 TLB 失败。 |
| B5 | WPSS、蓝牙 | 保留本地固件所有权、WiFiCx 取消和断开时序、QMI 跟踪、PAS 等待队列及蓝牙 D0 退出。对照上游线程退出和启动互斥，确保 UkeWifiOnD0Exit 只释放已停止的资源。与 G1 一起验收，覆盖关联中休眠、唤醒扫描、网关和原配对 BLE 鼠标。 |
| B6 | UFS | 单独审阅 UkeUfsStartIo 的 MINIPORT_DUMP_POINTERS 差异，保留 Storport 管理的字段，核对转储及休眠路径。两处 ReadOnlyMode 默认均保持 1。仅做源码、主机测试和离线构建，启动关键驱动上机另行授权。 |

按对照点模拟移植还剩 15 个冲突文件。其中 4 个涉及实现或测试，分别为 `uke_audio_hw.c`、`uke_kbd.c`、`uke_kbd_host_test.c` 和 `uke_wpss_wificx.cpp`。其余是 7 个 INF、音频和 WPSS 的 build.py、ADSP README 和 SOURCE-SNAPSHOT.json。所有双方修改的文件都要复核，包括自动合并成功的 13 个驱动文件。保留上游 manifest 的 Slate 验证记录。每批按实际内容重新生成快照。

## 三、跨仓库配套

- **F1 · ACPI。** 在 UkePeripherals.asl 将 I²C9 交给音频独占并同步修改依赖。新版表已有 SNS0，在 ACPI.inc 去掉再次加载的 UkeSensorHubRev57.aml，验证只有一个 SNS0。保留上游 CAMR 根路径、GPU0 中断、VID0、SLAT 和 SPMI 资源。
- **F2 · 恢复与构建。** 分开审阅 `89bf489b` 中的 winresume、ErrataPatchesLib、KernelErrataPatcherLib 改动和 Wave2 两份补丁及构建脚本。提交后从 HEAD 归档构建，核对冷启动、S4 和快速启动。可选 WFI 与 SPMI 唤醒宏另列为默认关闭的实验 PR，不混入稳定配置。
- **F3 · USB。** UkeUsb.asl 的 GCTL 本地为 `0x1005`，上游为 `0x1060`。跟踪 [在审的 #9](https://github.com/MuxYang/Mu-Silicium-uke/pull/9)，它改写同一文件的 xHCI 枚举方式。在最终结构上复核复位时序、双口和角色切换，避免覆盖其余 USB 改动。刷写 UEFI 单独授权。
- **G1 · Adreno 732。** 对照上游 #3 合入点 `eb33777`，本地 `b990e8b` 与它仅差 README 和 RC。以 `7245002` 为实际起点，移入此后五个本地提交的净变化。模拟冲突缩至 INF、RC、显示翻转测试。保留上游电源 IOCTL 串行化、有限等待和销毁顺序。在 TgSetPowerState 合并 D3/D0、MDSS、固件缓存、DP/FState 门控和独立抢占 ASID。核对 WPSS 与 GPU 对 `\KernelObjects\UkePasImage` 的共同使用，配套验证 3D、显示锁存和睡眠。
- **G2 · 图形主线。** SharkyWoA/Adreno740-KMD 的 `4b4bd3d` 含内存预算、后台唤醒优化和 Blt/fence 更新。直接对本地试合并冲突在 src/log.c 和 tests/test_mainline_perf_host.c。向 732 移植共享改动时保留板级资源和电源策略。共用修复按适用范围单独回送 740，上游已有的改动不重复提交。
- **V1 · Iris。** 对 SharkyWoA 分通用生命周期修复和 SM7675 适配两步审阅。保留原平台的编解码能力，单独验证 vpu30_2v、仲裁接入、MFT、D3/S4 和错误退出。
- **U1、U2 · 用户态。** Mesa 合并后净差为 apply_turnip_27.py，D3D11 为 a740_dxgi.c。核对 KMD 内存统计接口、上游零拷贝呈现、MPO 禁用平面、VSync 和视频解码。D3D12 无源码差异，参与组合回归。

## 四、实机和源码的对应关系

实机 DriverStore 取数按 INF 去重，包含 27 个 BSP 包及显示、视频两个包。下表版本顺序为上游、本地、实机。省略的版本前缀均为 1.0.0。哈希匹配指在工作区找到了同一文件，不能单凭这一点认定某提交可重现整个包。

| 驱动 | 上游 | 本地 | 实机 | 核对结果 |
|---|---|---|---|---|
| adreno732 | 2.18.4.3 | 2.18.4.7 | 2.18.4.7 | INF、SYS、DLL 相同 |
| qcomiris | 2.6.1.0 | 2.6.1.1 | 2.6.1.2 | SYS、DLL 相同，INF 待查 |
| uke_adsp | 24 | 23 | 23 | INF、SYS 相同 |
| uke_audio | 71 | 68 | 68 | INF、SYS 相同 |
| uke_backlight | 5 | 5 | 6 | 待查 |
| uke_battery | 26 | 26 | 27 | 待查 |
| uke_bt | 22 | 24 | 24 | INF、SYS 相同 |
| uke_camera | 2.0.0.15 | 2.0.0.15 | 2.0.0.16 | 待查 |
| uke_gpio | 4 | 7 | 7 | INF、SYS 相同 |
| uke_hall | 3 | 2 | 3 | 待查 |
| uke_ir | 5 | 4 | 5 | 待查 |
| uke_kbd | 32 | 29 | 29 | INF、SYS 相同 |
| uke_pen | 15 | 15 | 18 | 待查 |
| uke_pen_hidfix | 9 | 8 | 9 | 待查 |
| uke_pmic_rtc | 1 | 1 | 2 | 待查 |
| uke_ppm_pep | 6 | 6 | 7 | 待查 |
| uke_qtee | 5 | 6 | 6 | INF、SYS 相同 |
| uke_qup_i2c | 14 | 18 | 18 | INF、SYS 相同 |
| uke_qup_spi | 11 | 10 | 16 | SYS 的 `.text` 相同，整包待查 |
| uke_qup_uart | 1 | 0 | 2 | SYS 的 `.text` 相同，整包待查 |
| uke_sensors | 28 | 27 | 27 | INF、DLL 相同 |
| uke_soc_arb | 2 | 2 | 8 | SYS 的 `.text` 相同，整包待查 |
| uke_spmi | 2 | 2 | 3 | 待查 |
| uke_spmi_buttons | 2 | 2 | 3 | 待查 |
| uke_touch_hid | 22 | 22 | 23 | 待查 |
| uke_tsens | 1 | 1 | 2 | 待查 |
| uke_ufs | 11 | 11 | 12 | SYS 的 `.text` 相同，整包待查 |
| uke_usb_phy | 14 | 14 | 14 | INF 相同，SYS 待查 |
| uke_wpss | 2.0.37.0 | 2.0.37.9 | 2.0.37.9 | INF、SYS 相同 |

17 个 BSP 包和 Iris 的实机版本高于本地源码。先核对发布记录、构建参数和 INF，再用固定工具链重建，对比 PE 代码、只读数据、入口、导入表和 INF 行为。区分签名、时间戳、调试路径、版本重打包和真实实现差异。仅有版本差别时记录依据，发现有效源码缺口时补入对应批次并复测。禁止通过抬版本号宣称一致。合并包按实际发布日期和三方已有版本选择可升级版本。仅提交通用默认值，不复制设备注册表和个人 UFS 写窗口。

## 五、每批验收及最终核账

1. 更新目标引用，保存上游起点、本地验收点、候选提交三个 SHA。逐文件登记本地独改、上游独改、双方修改及合并理由。以目标仓库为父提交，按依赖移入净改动。禁止整目录覆盖或整支重放。若上游在审阅期间更新，重做交集和组合测试。
2. BSP 对受影响驱动跑主机测试和 ARM64 WDK /W4 /WX、InfVerif、Inf2Cat。公共头改动覆盖全部调用方。更新 SOURCE-SNAPSHOT.json，运行 verify_repo.py --license-ready、gen_hw_db.py --check、cut_release.py 和 git diff --check。按各仓库许可证隔离代码。检查提交中无签名工具、固件、密钥、私有地址、序列号和设备转储。
3. 在同一组合上验证冷启动、连续两轮菜单快速启动、至少三轮普通 S4 和超过一小时的空闲后输入。记录 BootType、异常重启、Wi-Fi 新扫描与网关、BLE 建链、触屏帧、认证和真实键盘/触控板报告。要求 I²C3 超时和轮询传输、输入轮询触发均为零。另测音频首流、传感器、手写笔、3D、视频及对应批次硬件。测试记录属于实际装机的版本，不能沿用此前版本的通过结果。
4. 合入后再抓取各目标分支。先逐项比对本轮验收基线，确保独有修改全部保留，允许的差异须能追溯到上游提交、冲突解决、版本或生成文件。再将最终上游结果合回各本地基线并核对整棵源码树，目标是零未解释差异。用这些 SHA 重建集成包，核验组件来源、版本与哈希。
5. 当前本地证据为 GPIO .7 和 I²C .18 组合通过冷启动、普通 S4 和超过一小时后输入。键盘与触控板报告分别增加 4 和 233，键盘、触屏及 I²C3 轮询计数为零。快速启动此前已通过，最终组合仍需重测。仅据本轮数据无法断言所有空闲失效均不会复发。

### 复现 BSP 文件分类

在 uke-woa-repository 中执行。脚本会列出每个驱动文件及其所属类别。快照、清单和验收文档另审。

```python
from subprocess import check_output

def changes(base, tip):
    return set(check_output(
        ["git", "diff", "--no-renames", "--name-only", "-z", base, tip,
         "--", "drivers/", "gpl/"]
    ).decode().split("\0")) - {""}

reference, local, upstream = "e38c1f0", "f79495c", "f995398"
ours = changes(reference, local)
theirs = changes(reference, upstream)
delta = changes(upstream, local)
for label, paths in [
    ("本地独改", ours - theirs),
    ("上游独改", theirs - ours),
    ("双方修改", ours & theirs & delta),
    ("已相同", (ours & theirs) - delta),
]:
    print(label, len(paths))
    print("\n".join(sorted(paths)))
```

冲突预演使用 `git merge-tree --write-tree --name-only f995398 f79495c`。对照预演添加 `--merge-base=e38c1f0`。返回码 1 表示仍有冲突。两次预演都不改动索引、分支或工作区。

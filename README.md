# SharkyWoA-uke

小米平板 7（`uke`、SM7675）上的 Windows 11 26H2 ARM64 移植。沿用 SharkyWoA 的 WIM 分卷、WinPE 和 FAT32 staging 打包流程。驱动源码使用 [MuxYang/uke-woa-repository](https://github.com/MuxYang/uke-woa-repository)，版本固定在 [components.toml](components.toml)。

## 构建驱动包

驱动构建使用 Windows x64、MSVC 和 WDK。启动关键驱动保留上游的构建和校验流程。蓝牙 INF 需要本机原厂固件目录里的 `msbtfw12.mbn`、`msbtfw12.tlv` 及 `msnv12.bin`。

```powershell
python scripts/build_uke_drivers.py --inventory
python scripts/build_uke_drivers.py --fetch-wdk dist/wdk --bt-firmware C:/path/to/bt-firmware --out dist/uke-drivers
```

需要测试签名时，给构建命令加 `--thumbprint <测试证书指纹> --certificate <DER 格式 CER>`。证书应在 Windows 当前用户的签名证书存储中。签名步骤会在本地重新生成并签署驱动目录的 CAT。

清单涵盖上游全部 25 份 INF，包括 Pen Pro HID 修复包。手写笔工具随驱动包输出。上游的 `uke-gpu` 是研究源码，`uke-touch-thp` 是离线工具，两者由 `--inventory` 记录。平板实际使用的 [Adreno 732 图形栈与 Iris 硬件视频驱动](docs/uke-graphics.md) 单独构建、签名和验证。

Linux 可通过 [build_uke_ufs_probe.py](scripts/build_uke_ufs_probe.py) 使用 LLVM 和官方 Windows SDK/WDK 构建单独的 UFS 诊断包。该脚本校验 ARM64 架构和 `storport.sys` 导入，使用本地证书签名，并调用 SharkyWoA 的 CAT 生成器。此诊断包通过 `--pe-only --bundle` 接入 WinPE。

## 打包 26H2

Linux、macOS 或 Windows 主机需要 Python 3.11+、7-Zip 和 wimlib。生成 staging 镜像还需要 dosfstools 和 mtools。打包器会核对 ARM64、26300 和 WIM 版本信息，默认选择 Pro，支持显式指定镜像索引。

```bash
./installer/install.sh --iso /path/to/windows-11-26h2-arm64.iso --out dist/winuke-media
./installer/install.sh --iso /path/to/windows-11-26h2-arm64.iso --pe-only --out dist/winuke-pe
```

可用 `--media` 指定已解包的 ISO。要加入完整驱动包，提供 `--bundle` 和 `--test-bcd`。用 Windows 主机上的 [prepare_winpe_bcd.ps1](installer/prepare_winpe_bcd.ps1) 从同一介质的 `efi/microsoft/boot/bcd` 生成配置副本。试签驱动按微软的开发测试签名流程加载。固件目录可以通过 `--firmware` 随介质打包，目录结构以系统的 `Windows/` 为基准。

`--stage-img` 可另外生成 4096 字节扇区的 FAT32 staging 镜像。两种打包入口都只创建本机文件。WinPE 默认启动存储诊断，在只读 UFS 驱动下列出磁盘和卷。板级 UEFI、ACPI 以及 Windows 分区部署仍需接入和实机验收。

## 许可

本仓沿用 SharkyWoA 的 [AGPL-3.0-or-later](LICENSE)。驱动依赖按其上游许可保留版权与源文件。

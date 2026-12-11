# Xiaomi Pad 7 (`uke`, SM7675) UEFI 编译与打包注意事项

本文档记录本地构建、打包与刷写 Xiaomi Pad 7（`uke` / SM7675）`Mu-Silicium-uke` UEFI 镜像的关键步骤和避坑点，供后续会话直接复用。

> 2026-12-10 部署目录整理后，本文的 `upstream-9d18f38-stock-logs` 路径是旧版构建位置。原脚本、配置和日志见 [部署归档](../../archive/diagnostics/deployment-20261210/README.md)。S4 发布版使用 [当前 S4 构建脚本](../dist/deployment/uefi-s4-winresume-fix/build-uefi-s4-winresume-fix.sh)。

---

## 1. 本地目录定位

- **实际编译工作区（含本地专有二进制与当前补丁）**：
  `/home/allenwdk/SharkyWoa-Uke/muxyang-uefi-stock-logs`
  - 已包含本地提取的 `Binaries/uke/`、`Resources/DTBs/uke.dtb`、`BootShim/BootShim.bin`、子模块补丁、`UkeSlotGuardDxe`，以及 `GPU0`（`QCOM0732`）/ `VID0`（`QCOM0733`）ACPI 定义。
- **纯净上游参考仓**：
  `/home/allenwdk/SharkyWoa-Uke/muxyang-uefi-upstream`
- **编译封装脚本、工具链与输出归档**：
  `/home/allenwdk/SharkyWoa-Uke/SharkyWoA-uke/dist/deployment/upstream-9d18f38-stock-logs/`
  - 宿主工具（含 `iasl`）：`/home/allenwdk/SharkyWoa-Uke/SharkyWoA-uke/dist/host-tools/usr/bin/`
  - EDK2 BaseTools / 构建缓存：`../uefi-build`

---

## 2. 最关键的坑：改 `.asl` 后必须手动先跑 `iasl`

`Platforms/Xiaomi/ukePkg/Include/ACPI.inc` 通过 `SECTION RAW = ukePkg/Acpi/*.aml` **直接打包预编译好的 `.aml` 文件**（例如 `UkePeripherals.aml`、`UkeUsb.aml`、`PPTT.aml` 等）。

**`.build-clock-trace.sh` 和 `build-uefi.sh` 都不会自动调用 `iasl`！**
如果只修改 `.asl` 而未重新生成 `.aml`，UEFI 编译仍然会返回成功，但镜像里打进去的还是旧版 ACPI 表，进系统后设备不会生效。

修改 `Platforms/Xiaomi/ukePkg/Acpi/UkePeripherals.asl` 等文件后，**务必先执行**：

```bash
cd /home/allenwdk/SharkyWoa-Uke/muxyang-uefi-stock-logs/Platforms/Xiaomi/ukePkg/Acpi
/home/allenwdk/SharkyWoa-Uke/SharkyWoA-uke/dist/host-tools/usr/bin/iasl UkePeripherals.asl
```

- 确认末尾输出 `Compilation successful. 0 Errors`（文件中原有几条 `Warning 3046` / `3150` 属于历史既有警告，只要没有新增报错或针对新加节点的错误即可）。
- 若修改了 CPU/缓存拓扑，还需运行 `python3 gen_pptt.py` 生成新的 `PPTT.aml`。

---

## 3. 编译 UEFI FD（`SILICIUM_UEFI.fd`）

不要裸跑 `build`，请直接使用配置好 `EDK_TOOLS_PATH`、`CONF_PATH`、`PACKAGES_PATH` 和 `CLANG_BIN` 的封装脚本：

- **常规调试 / 紧凑串口日志（推荐）**：
  ```bash
  bash /home/allenwdk/SharkyWoa-Uke/SharkyWoA-uke/dist/deployment/upstream-9d18f38-stock-logs/.build-clock-trace.sh
  ```
  - 关键参数：`CLANGPDB`、`CLANG_BIN=/usr/bin/`、`FD_BASE=0xd6500000`、`FD_SIZE=0x300000`（3 MiB）、`FD_BLOCKS=768`、`ENABLE_SECUREBOOT=0`、`MEMORY_PROTECTION=TRUE`、`PcdDebugPrintErrorLevel=0x80000407`
- **全量详细串口日志（排障用）**：
  ```bash
  bash /home/allenwdk/SharkyWoa-Uke/SharkyWoA-uke/dist/deployment/upstream-9d18f38-stock-logs/build-uefi.sh
  ```
  - 与上面唯一区别是 `PcdDebugPrintErrorLevel=0x8007EE4F`。

说明：
- 完整日志保存在 `dist/deployment/upstream-9d18f38-stock-logs/uefi-build.log`。
- 成功尾部会打印 `- Done -`。
- 输出 FD 位于：
  `/home/allenwdk/SharkyWoa-Uke/muxyang-uefi-stock-logs/Build/ukePkg/DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd`（固定 `3,145,728 B`）。

---

## 4. 打包 Android Boot Image v4（`UEFI-*.img`）

根据 `Resources/Configs/uke.toml` 与 `build_uefi.py` 的流程（`requires_kernel_header = true`、`kernel_compression = "gzip"`、`append_dtb = true`、`header_version = 4`）：

```bash
cd /home/allenwdk/SharkyWoa-Uke/muxyang-uefi-stock-logs

OUT_DIR=/home/allenwdk/SharkyWoa-Uke/SharkyWoA-uke/dist/deployment/upstream-9d18f38-stock-logs/<feature-name>
mkdir -p "$OUT_DIR"

cp Build/ukePkg/DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd "$OUT_DIR/uefi.fd"
cat BootShim/BootShim.bin "$OUT_DIR/uefi.fd" | gzip -c > "$OUT_DIR/uefi-bootshim.fd.gz"
cat "$OUT_DIR/uefi-bootshim.fd.gz" Resources/DTBs/uke.dtb > "$OUT_DIR/kernel"

python3 Resources/Scripts/mkbootimg.py \
  --kernel "$OUT_DIR/kernel" \
  --ramdisk Resources/ramdisk \
  --header_version 4 \
  -o "$OUT_DIR/UEFI-uke-<tag>.img"

sha256sum "$OUT_DIR/UEFI-uke-<tag>.img" > "$OUT_DIR/UEFI-uke-<tag>.img.sha256"
```

注意：
- 不要漏掉拼接 `BootShim/BootShim.bin` 或 `Resources/DTBs/uke.dtb`，否则 ABL 无法正确引导。
- `mkbootimg.py` 生成的 v4 boot image 体积通常约 `1.6~1.7 MiB`（例如 `1,708,032 B`）。

---

## 5. 刷机前检查清单与 Safe Flash 约定

刷机前务必核对 FV 与镜像内容，避免刷入空表或缺失关键 DXE：

1. **检查 FV 中包含目标 ACPI HID 与关键 DXE**：
   - 检查 `Build/ukePkg/DEBUG_CLANGPDB/FV/FVMAIN.Fv.txt` 中存在 `UkeSlotGuardDxe`（GUID `5B2E91C4-7A3D-4E81-B416-2F9C6D831E54`）等必须模块。
   - 检查二进制 `Build/ukePkg/DEBUG_CLANGPDB/FV/FVMAIN.Fv`（或直接从生成的 `.aml` / `FVMAIN.Fv` 解出检查）包含新增硬件 ID 字符串（如 `QCOM0732`、`QCOM0733`）。
2. **校验 `.img` 头部与大小**：
   - 前 8 字节应为 `ANDROID!`，文件大小合理且与预留分区匹配。
3. **只刷 `boot_a` 并保留 `boot_b` 作为退路**：
   ```bash
   fastboot flash boot_a "$OUT_DIR/UEFI-uke-<tag>.img"
   fastboot set_active a
   fastboot reboot
   ```

---

## 6. 给 `MuxYang/Mu-Silicium-uke` 提 PR 时的仓库卫生边界

向纯源码上游 `MuxYang/Mu-Silicium-uke` 提交 PR 时：
- **严禁提交**：`Binaries/uke/`、`Resources/DTBs/uke.dtb`、预编译生成的 `.aml`、`.img`、以及 `Build/` 目录。
- 在 PR 分支里运行 `iasl UkePeripherals.asl` 验证 `0 Errors` 后，**记得 `rm -f UkePeripherals.aml`** 再 `git add` / `commit`。

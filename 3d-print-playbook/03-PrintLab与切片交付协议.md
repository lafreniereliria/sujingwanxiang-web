# 03 · 模型交付与切片打印协议

这份文档规定了 **设计方提交什么文件** 以及 **打印方如何切片与回执**，确保双方的交接像 CI/CD 一样清晰、可追溯、不返工。

---

## 一、设计方交付包标准清单

每次提交一个准备打印的新版本（如 `v001`、`v002`），请在项目目录下按以下结构提交：

| 文件 / 目录 | 是否必交 | 格式要求与说明 |
| --- | :---: | --- |
| `brief.md` | 必交 | 复制自 [`templates/project-brief.template.md`](./templates/project-brief.template.md)，写清用途、希望耗材颜色、配合件与验收标准 |
| `exports/vNNN/model.step` | 强烈推荐 | **精密结构件首选**！STEP 保留真实圆弧与曲面，Bambu Studio 原生支持直接读取且无 STL 网格锯齿 |
| `exports/vNNN/model.stl` 或 `parts/*.stl` | 必交（二选一） | 多色/多件项目必须按分件拆开放在 `parts/` 下；严格毫米单位、水密流形、默认打印面朝下 `Z_min = 0` |
| `exports/vNNN/fit_check_jig.stl` | 有装配时必交 | 15～30 分钟即可打完的局部试装验证板（集中包含玻璃槽、螺丝孔、螺母槽、磁铁孔、按键槽），先打治具验公差再打整机 |
| `params.json` + `src/` | 推荐 | 参数化建模源码与参数表，方便公差微调时一键出下一版 `vNNN+1` |
| `preview/vNNN/*.png` | 必交 | 至少包含正/侧/顶/后视图（有内部电子件时补充半透明透视图），让打印方在切片前一眼看懂结构与摆放方向 |

### 版本命名铁律
- 版本号固定三位递增：`v001` → `v002` → `v003`；
- **严禁覆盖已经打印过的版本文件**！即使只改了 `0.1 mm` 孔径，也请新建下一个版本号并在 `brief.md` 写明变更点。

---

## 二、打印方（工作室 X2D）标准处理流程

目前工作室采用 **Keep Cloud（保留拓竹云端联网与 Bambu Handy 手机监控）+ 官方 Bambu Studio 切片发单** 的稳定工作流：

### Step 1：入库与预检
1. 拉取朋友提交的 PR / 交付包，核对 `brief.md` 里的颜色、耗材、数量与配合件要求；
2. 检查模型尺寸是否在 `256 × 256 × 261 mm` 内、无破面/悬空孤岛。

### Step 2：先打治具，再打整机（防废料红线）
- 如果项目带 `fit_check_jig.stl`（精密电子外壳或五金装配），**永远先用普通 PLA（如 1 号槽绿色测试料）打一块试装治具**；
- 实物插装/卡尺测量通过后，再切正式颜色耗材打印整机。

### Step 3：Bambu Studio 切片标准预设（X2D）
| 参数项 | 默认推荐预设 | 备注 |
| --- | --- | --- |
| **打印机预设** | `Bambu Lab X2D 0.4 nozzle` | 确认双喷嘴 `0.4 / 0.4 mm` |
| **打印板** | `Textured PEI Plate` | 纹理 PEI 板 |
| **工艺预设** | `0.20mm Standard @BBL X2D` | 外观精密件切 `0.16mm High Quality @BBL X2D` |
| **耗材预设** | `Bambu PLA Basic @BBL X2D 0.4 nozzle` | 按实装耗材切换 `PLA Matte` / `PETG HF` |
| **支撑策略** | 默认关闭；必要时启用树状支撑 | 关键平底悬空可用 X2D 双喷嘴配 **PETG / 专用支撑料做 PLA 零间隙支撑接触面** |

#### 双喷嘴异料支撑最佳实践（什么是支撑料 & Bambu Studio 3 步口诀）
- **支撑料选型**：
  - **官方专用支撑料**（`Bambu Support for PLA/PETG` / `GFS05`、水溶性 `PVA`）：仅用于打印与模型接触的 2～3 层支撑接触面，极易剥离，**不能用来打印结构本体**；
  - **异料互为支撑（高性价比）**：**PLA 与 PETG 天生互不相融**——打 PLA 本体时用右辅外挂的 **PETG** 当支撑接触面；反之打 PETG 本体时可用 PLA 当支撑接触面。
- **为什么必须挂右辅外挂，不要和本体挤进同一台 AMS**：分到左主/右辅独立双喷嘴后，本体与支撑绝不共用喷嘴，**彻底零串料变脆风险、零冲刷废料、换头秒切**。
- **Bambu Studio 切片 3 步口诀**（左侧「支撑」面板）：
  1. **支撑基础（支撑柱主体）**：保持 **「默认」**（与本体同料，省支撑料且减少换头）；
  2. **支撑/模型接触面**：单独指定为 **右辅喷嘴的 `PETG` 或 `Support for PLA/PETG`**；
  3. **顶部 Z 间距** 设为 **`0 mm`**、**顶部接触面层数** 设为 **`2～3 层`**、**顶部接触面间距** 设为 **`0 mm`**（若切片提示两种材料温度不同，确认 X2D 双喷嘴独立控温且热床保持 PLA 的 `55°C` 即可）。

#### CLI 自动化生成可编辑 `.3mf`（使用 PrintLab 时）
如果打印方本地配合 PrintLab 管理版本与预设，可通过以下命令直接从受控版本生成带 X2D 官方预设的可编辑 `.3mf` 工程文件：

```bash
printlab export-project <ProjectID> \
  --revision v001 \
  --machine "Bambu Lab X2D 0.4 nozzle" \
  --process "0.20mm Standard @BBL X2D" \
  --filament "Bambu PLA Basic @BBL X2D 0.4 nozzle" \
  --bed-type "Textured PEI Plate"
```

> **macOS 打开避坑提示**：若通过 Bambu Studio CLI 预先切片（`--slice 1`）并直接打开预览，需剥离包内可编辑网格（仅保留 G-code 与配置，避免 Studio 默认跳回「准备」页），并在 macOS 上使用 `open -n -a /Applications/BambuStudio.app --args <file.gcode.3mf>` 独立窗口打开核对后手动点「打印单盘 → 发送」。

### Step 4：实物验收与公差回写
打印完成后，打印方按 [`templates/print-feedback.template.md`](./templates/print-feedback.template.md) 反馈 5 个维度：
1. **首层与热床附着**（有无翘边/拉丝）
2. **外观与层纹观感**（附实拍照片）
3. **支撑拆除体验**（拆后表面是否干净）
4. **实物试装与卡尺实测**（逐项标记：正好 / 偏紧 +X mm / 偏松 -X mm）
5. **是否同步回写 [`02-X2D实打公差基线与踩坑台账.md`](./02-X2D实打公差基线与踩坑台账.md)**

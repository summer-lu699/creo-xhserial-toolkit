# Creo XHSERIAL Toolkit

**Creo Parametric 工程图自由序号（球标）自动递增插件** — 基于 Pro/TOOLKIT C 语言开发，插入 `xh.sym` 时自动递增可变文本 `A`，无需 BOM 表、无需热键脚本。

A portable Pro/TOOLKIT auxiliary application for Creo Parametric drawing free-standing serial balloons: inserts `xh.sym` with auto-incrementing variable text `A`, an on-demand modeless options panel, and session-only subfolder search path augmentation.

---

## 功能特性 | Features

- **自动递增序号**：左键连续放置，可变文本 `A` 从指定数字起每次 +1；中键或右键结束当前放号。
- **无模态选项面板**：点击「序号选项…」按需打开，不随 Creo 启动自动弹出；打开时默认 **高度 2 / 角度 0 / 下个序号 1**，放号过程中输入框实时同步下一个序号，面板保持在 Creo 活动窗口之上。
- **参数可调**：下个序号（任意起始数字 1~999999）、角度、高度、比例、当前符号；高度与比例双向联动，支持 Creo 原生文件浏览器任选 `.sym` 或自动搜索符号目录。
- **关闭即停**：关闭面板立即停止正在进行的插入（该次点击不会生成符号），并清空状态栏提示。
- **重点尺寸 ★ 标记**：面板内按钮与独立命令均可连续点击尺寸切换 `★` 重点标记（已有则取消）；通过 `ProDimensionPrefixGet/Set` 只改尺寸前缀、不动模型驱动数值，改完自动重生成所在视图。
- **叠加子目录**：一键递归收集当前工作目录下的子文件夹、去重后追加到 `search_path`，仅作用于本次会话，不改写 `config.pro`。
- **3 个功能区命令**：「序号选项…」「叠加子目录」「重点尺寸 ★ 标记」；启动时不弹窗、不改全局配置、不依赖绝对路径（编译/安装脚本基于自身目录）。
- **中英文消息**：`text\chinese_cn` / `text\usascii`，消息文件缺失或旧版时 DLL 自动修复；`xhserial.log` 记录初始化、符号检索与返回码。

## 关键词 | Keywords

`creo` `creo-parametric` `pro-toolkit` `protoolkit` `creo-toolkit` `ptc-creo` `cad` `engineering-drawing` `drawing-balloon` `balloon` `serial-number` `auto-increment` `key-dimension` `annotation` `symbol` `xh.sym` `search-path` `ribbon` `c` `中文插件` `Creo 工程图` `自由序号` `球标` `重点尺寸` `自动递增` `序号工具` `可变文本` `Creo 二次开发`

## 环境要求 | Requirements

- **Creo Parametric 9 / 10 / 11 / 12**（Windows x64，含 Pro/TOOLKIT 运行库）
- 自行编译需要：**Visual Studio 2022 C++ Build Tools (x64)** + **Creo Pro/TOOLKIT SDK**（`ProToolkit.h`、`protk_dll_NU.lib`）+ 含 TOOLKIT 开发许可（选项 14）的 PTC 许可，用于 `protk_unlock` 解锁
- 交付/运行目录建议为**纯英文、无空格**路径，例如 `D:\XhSerialToolkit`

> 本仓库只发布源码、构建/安装脚本、符号与文本资源；**不包含已解锁的 `xhserial.dll`**（避免许可与二进制分发风险）。可自行运行 `build.bat` 编译并解锁，或在 Releases 中下载预编译包（如提供）。

## 安装与使用 | Install & Usage

1. 将整包复制到纯英文无空格目录，例如 `D:\XhSerialToolkit`。
2. 双击 `build.bat`：自动探测 Creo SDK 与 VS C++ x64，编译 `xhserial.dll` 并用 PTC `protk_unlock` 解锁（换机后需重新运行一次）。
3. 运行 `install.bat`：按当前目录生成无引号的 `xhserial.dat`。
4. 让 Creo 启动时**自动加载**（任选其一）：
   - 推荐：在 `config.pro` 中增加一行 `protkdat D:\XhSerialToolkit\xhserial.dat`，完全退出 Creo 后重开；
   - 或在 Creo 中「工具 → 辅助应用程序 → 注册 → 选 `xhserial.dat` → 启动」（仅本次会话生效）。
5. 启动后不弹面板；点击「序号选项…」打开选项面板：
   - 面板初始值：**高度 2、角度 0、下个序号 1**；可手动改起始号、角度、高度、比例或选择 `.sym` 符号。
   - 点「插入序号」后左键连续放置，中键 / 右键结束；面板保持前台且「下个序号」自动递增。
   - 点「关闭」立即停止插入并收起面板；下次打开恢复初始值。
   - 点「重点尺寸 ★ 标记」后连续点击尺寸即可切换 `★` 前缀标记（已有 ★ 则取消，中键 / 右键结束）；也可点击功能区/菜单中的同名命令直接调用。
   - 点「叠加子目录」临时把当前工作目录的子文件夹加入 `search_path`（重启 Creo 失效，不写 `config.pro`）。
6. 功能区未自定义前，三个命令位于右上角 `TOOLKIT → 工具`；可通过「自定义功能区 → 保存辅助应用程序用户界面」一次性生成 `text\toolkitribbonui.rbn`，重启后显示为独立选项卡。新增命令不会自动进入已有 `.rbn`，需在自定义功能区内删除旧按钮并重新添加、保存一次。

## 文件结构 | Files

```text
xhserial.c                      Pro/TOOLKIT 源码
build.bat                       编译 + PTC 解锁
install.bat                     生成 xhserial.dat（注册文件）
symbols/xh.sym                  自由序号符号（可变文本 A）
text/chinese_cn/xhserial.txt    中文命令标签
text/usascii/xhserial.txt       英文命令标签
text/toolkitribbonui.rbn        可选的 Creo 功能区定义
text/xhserial.txt               ASCII 兜底消息文件
README.md                       本说明
```

运行时会在 DLL 所在目录生成 `xhserial.ini`（配置）与 `xhserial.log`（排查日志），两者及编译中间产物均已加入 `.gitignore`。

## 配置 | xhserial.ini（6 行，兼容旧版 4 行）

```text
1              ; 下个序号（每次插入后自动写回）
AUTO           ; AUTO = 自动查找；或指定 .sym 完整路径 / 符号目录
A              ; 可变文本名（须与 xh.sym 中定义一致）
0.000000       ; 角度（度）
2.000000       ; 高度（图纸/模型单位，0 = 沿用符号默认高度）
1.000000       ; 比例（相对默认高度）
```

## 排查 | Troubleshooting

- `text\chinese_cn\xhserial.txt` / `text\usascii\xhserial.txt` 损坏或旧版时，DLL 启动会自愈重写；完全退出 Creo 重开一次以刷新消息数据库。
- 按钮文字显示为内部名 `XhSerialBtn`：检查 `xhserial.dat` 中 `text_dir` 是否指向本包 `text` 目录。
- 启动报「未被解锁」：重新运行 `build.bat`（每次重新编译都会重新写入锁定标记；解锁后不要再修改 DLL）。
- 详细过程见同目录 `xhserial.log`（`dllDir`、`text_dir`、`INIT`、符号各级检索返回码）。

## 许可 | License

未附带 LICENSE 文件（默认保留所有权利）；如需开源或商用分发，请先自行添加合适的许可证并确认 PTC TOOLKIT 分发条款。本工具基于 PTC Creo Pro/TOOLKIT 开发，与 PTC 无关、未经 PTC 认证。

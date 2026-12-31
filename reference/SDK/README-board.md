# SF32LB52-LCHSPI-ULP 开发环境

- SDK：`D:\siifli\SiFli-SDK\v2.5.1`
- 编译目标：`sf32lb52-lchspi-ulp_hcpu`
- 工具链：SDK 管理的 ARM GCC，位于 `%USERPROFILE%\.sifli`
- 示例源码：`SiFli-SDK\v2.5.1\example\get-started\hello_world\rtt\src\main.c`

## VS Code

打开 `sf32lb52-lchspi-ulp.code-workspace`，按 `Ctrl+Shift+B` 编译。
新建终端会自动激活 SDK，并进入 Hello World 的 `project` 目录。

### 使用 SiFli CodeKit 状态栏按钮

工作区已配置 CodeKit 的 SDK 和工具目录。CodeKit 的板型选择独立保存在 VS Code 工作区状态中，需要首次手动选择：

1. 在上述工作区中点击底部的 `SiFli Board`；也可在命令面板查找 SiFli 的选择开发板命令。
2. 输入 `ulp`，选择 `sf32lb52-lchspi-ulp`（不要选择带 `_base` 的条目）。
3. 若提示选择并行数，使用 `8`。
4. 确认底部显示 `SiFli Board: sf32lb52-lchspi-ulp (J8)`，再点击插件的编译按钮。

若 SDK 尚未选定，点击底部 SDK 项，选择 `D:\siifli\SiFli-SDK\v2.5.1`。
命令行中的 `_hcpu` 后缀指定主核，对应此处的同一块开发板。

## PowerShell

一条命令编译：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File D:\siifli\Build-HelloWorld.ps1
```

打开已激活环境的交互终端：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -NoExit -File D:\siifli\Enter-SiFli.ps1
```

在该终端中执行：

```powershell
scons --board=sf32lb52-lchspi-ulp_hcpu -j8
sdk.py menuconfig --board=sf32lb52-lchspi-ulp_hcpu
```

编译输出位于示例 `project\build_sf32lb52-lchspi-ulp_hcpu`。
这些入口仅为当前终端激活环境，不更改系统 PATH 或永久执行策略。

## 烧录

本次只配置和验证编译环境。烧录前需要确认开发板对应的 COM 端口，避免选到其他设备。
成功烧录并复位后，Hello World 示例会在控制台打印 `Hello world!`。

官方说明：https://docs.sifli.com/projects/sdk/latest/sf32lb52x/quickstart/install/script/windows.html

# Refined Connections（远程桌面）

仿照 GNOME Connections，用 GTK4 + libadwaita 从零编写的远程桌面客户端，v1 优先支持 RDP。

> 状态：v1 功能已实现（连接管理、RDP 会话、文本/文件剪贴板、映射盘、声音、多显示器、
> 本机输入法注入），引擎与协议握手已在真实 Windows 11 上验证；界面交互与键鼠/粘贴手感
> 等尚待人工验收，验收记录见 [docs/acceptance.md](docs/acceptance.md)。

## v1 目标功能

- 连接管理（增删改、密码存入系统 keyring、服务器证书首次确认与变更警告）
- RDP 会话：NLA 登录、窗口/全屏、自适应缩放、动态分辨率（奇偶宽度不抖动）
- 剪贴板：双向文本 + 文件互传；rdpdr 映射盘
- 声音：远程声音默认转发到本机；本机麦克风按连接开启
- 多显示器：默认单屏，可选映射全部本机显示器
- 多标签页并行会话
- 远程中文输入：默认使用远程输入法；可选本机输入法注入
- 完整中文界面（默认中文，gettext 可切英文）

## 构建依赖（Ubuntu 26.04）

```
sudo apt install meson ninja-build gettext libgtk-4-dev libadwaita-1-dev \
                 freerdp3-dev libsecret-1-dev
```

## 构建与运行（不安装）

```
meson setup build
meson compile -C build
meson test -C build
```

从构建目录直接运行（开发期不安装到系统）：

```
GSETTINGS_SCHEMA_DIR="$PWD/build/data" RC_LOCALEDIR="$PWD/build/po" \
  ./build/src/refined-connections
```

## 使用说明

- 默认使用**远程输入法**：按键原样转发给远程 Windows，由远程系统自带的中文输入法打字。
- 需要在本机用 ibus-rime 打中文时：在连接设置里勾选“使用本机输入法（注入文本）”，
  或在会话工具栏点击键盘按钮切换。此时请把远程 Windows 切到英文键盘；本机候选窗提交的
  文本会按 Unicode 逐字注入。个别程序不识别 Unicode 注入时，可复制文本后在本机按
  Ctrl+C（剪贴板会同步到远程），再到远程按 Ctrl+V。
- 映射目录：连接设置里填写本机目录，远程资源管理器可见 `\\tsclient\share`。
- 缩放（每连接配置）：连接设置的“显示 → 缩放”可选“自动（跟随窗口与本机显示缩放）”
  （默认，按窗口物理像素 + 显示器分数缩放渲染，最清晰），或 100%～300% 的显示缩放
  （类似系统 DPI 缩放）：百分比越大，远端界面显示越大、实际传输分辨率越低（例如在
  200% 显示器上选 200% 相当于 1/4 像素量、省 75% 带宽），画面由本机放大、略软，适合
  Tailscale 中继等带宽受限场景。
- 会话中标题栏右上角菜单变为当前连接的“连接设置”；关闭最后一个连接标签会退出全屏
  并回到连接列表首页。
- 多显示器：勾选“使用所有显示器”后，全屏会话会把每台本机显示器映射为远程显示器，
  并在其余显示器上各开一个全屏副窗口；主窗口工具栏可用于退出全屏或断开。
- 键盘抓取：会话聚焦时会抑制系统快捷键；点按一次 Ctrl+Alt 可临时交还快捷键给本机，
  失焦时自动释放。
- 剪贴板：文本与文件双向同步；远程复制文件会下载到运行时目录并放入本机剪贴板。

## 测试

- 单元测试：`meson test -C build`（布局规范化与奇偶宽度去重、键码表、UI 模板）。
- 无头真机探针：`build/tools/rdp-probe`，不安装。通过环境变量提供连接参数：
  `RC_RDP_HOST`、`RC_RDP_PORT`、`RC_RDP_USER`、`RC_RDP_PASS`、`RC_RDP_DOMAIN`、
  `RC_RDP_SECONDS`、`RC_RDP_CERT`（`once`/`store`/`reject`）、
  `RC_RDP_RESIZE_TEST=1`。探针只打印状态、证书信息和帧统计，不打印密码。
- 需忽略桌面代理环境变量：引擎固定设置 `FreeRDP_ProxyType=PROXY_TYPE_IGNORE`，
  不会因为 `http(s)_proxy` 改走代理。
- 验收记录见 [docs/acceptance.md](docs/acceptance.md)。

## 许可证

GPL-3.0-or-later，见 [LICENSE](LICENSE)。

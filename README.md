# Refined Connections（远程桌面）

仿照 GNOME Connections，用 GTK4 + libadwaita 从零编写的远程桌面客户端，v1 优先支持 RDP。

> 开发中：已完成 RDP 引擎核（真实 Windows 上验证了 NLA 登录、证书 TOFU、画面渲染、
> 动态分辨率与奇偶宽度去重）和连接会话界面骨架；剪贴板、声音、映射盘、多屏、输入法
> 等见下方目标列表。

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

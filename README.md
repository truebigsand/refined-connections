# Refined Connections（远程桌面）

仿照 GNOME Connections，用 GTK4 + libadwaita 从零编写的远程桌面客户端，v1 优先支持 RDP。

> 开发中：目前只有应用骨架，功能尚未实现。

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

## 许可证

GPL-3.0-or-later，见 [LICENSE](LICENSE)。

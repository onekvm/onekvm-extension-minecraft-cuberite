# OneKVM Minecraft（Cuberite）扩展

[English](README.md) | 简体中文

在 OneKVM 设备上运行 [Cuberite](https://cuberite.org/) Minecraft 服务器。
Cuberite 支持 Minecraft 1.8–1.12.2。世界数据保存在扩展数据目录。这是设备
端游戏服务器，不会替代被控主机的 HDMI 采集。

NanoKVM 只有 256 MiB 内存，整机扩展预算 64 MiB。本扩展准入 20 MiB，工作
进程上限 64 MiB / 60% CPU。请把视距保持在 4，玩家不超过两人。

> **打包：** 本仓库只有源码。正式 IPK 由 `onekvm-distro` 构建。Cuberite
> 不进入默认镜像。

## 功能

- 草方块插件图标（`web/minecraft.svg`）
- 插件页实时显示服务器日志
- 在插件页启用或关闭服务器
- 可配置监听端口、人数上限、视距和正版验证
- 仅一个主世界和 Core 插件，关闭出生点预生成
- 世界和 `settings.ini` 持久化在 `$ONEKVM_EXTENSION_DATA`

安装软件包会授予持续写入用户数据的权限，以保存世界。NanoKVM 使用自动存储策略时，
只要软件包仍已安装，用户数据卷就保持可写。用户数据卷为只读时，服务器无法启动。
停止或重启服务器会等待保存完成。保存失败或停止超时会由扩展宿主报告。

## 构建

本机测试不需要 Cuberite 源码树：

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

OpenEmbedded 配方会编译 Cuberite，并安装为 `server/Cuberite`。SG2002
构建从 `onekvm-extension.bbclass` 继承 `-mno-fence-tso`。

## 安装与启用

软件包名称是 `onekvm-extension-minecraft-cuberite`。安装 IPK 后：

```sh
onekvm-extension enable minecraft-cuberite
onekvm-extension disable minecraft-cuberite
```

用 1.12.2（或 1.8–1.12.2）客户端连接设备地址上的配置端口（默认 25565）。

## 许可证

GNU General Public License v3.0，见 [LICENSE](LICENSE)。Cuberite 为
Apache-2.0，见 [LICENSES/Cuberite-Apache-2.0.txt](LICENSES/Cuberite-Apache-2.0.txt)。

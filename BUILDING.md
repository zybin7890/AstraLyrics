# 构建 AstraLyrics

## Windows 11 x64

发行构建采用 CMake、Ninja、WinLibs GCC 16.2 和 Qt 6.9.2 MinGW x64。自有代码采用 C23 和 C++26。请使用匹配架构的 GCC 和 Qt，将 CMake、Ninja、GCC 放进 PATH。Spotify 使用 Windows 系统媒体会话、可选的 Web API 和可选的 Soloist 本机控制程序。测试使用独立的模拟进程，无需安装 Soloist。离线单元测试不需要账号或 Client ID。

在 PowerShell 7 中设置 `QT_ROOT` 为 Qt 前缀目录，其中包含 bin、lib、plugins 和 translations。安装包需要 Inno Setup 6，压缩便携包需要 7-Zip。把 ISCC.exe 加入 PATH 或显式传入 `-Iscc`。

```powershell
$env:Path = "$env:QT_ROOT\bin;$env:Path"
$env:QT_PLUGIN_PATH = "$env:QT_ROOT\plugins"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$env:QT_ROOT" "-DCMAKE_EXE_LINKER_FLAGS_RELEASE=-s" "-DCMAKE_MODULE_LINKER_FLAGS_RELEASE=-s"
cmake --build build --parallel 4
ctest --test-dir build --no-tests=error --output-on-failure
./packaging/windows.ps1 -Build build -Qt $env:QT_ROOT -Destination dist
```

打包脚本在指定目录生成独立的程序子目录、便携 ZIP 和安装包。再次运行时请选择新的输出目录。只准备可运行目录时传入 `-StageOnly`。仅生成便携版可传入 `-PortableOnly`，无需 Inno Setup。两个选项都传入时保留已含 `portable.flag` 的便携目录，跳过压缩。

## Debian 13 amd64

```sh
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-base-dev-tools qt6-qpa-plugins dpkg-dev desktop-file-utils libsecret-1-dev pkg-config dbus-daemon python3-dbus python3-gi xvfb xauth
bash packaging/debian.sh
```

脚本会编译、运行测试并检查软件包。成品在 dist 目录内。指定 `BUILD_DIR` 可以复用之前的 Ninja 构建目录。系统 GCC 14 使用 `-std=c++2c`。

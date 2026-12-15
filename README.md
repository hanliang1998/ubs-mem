# ubs-mem

<p>
  简体中文 | <a href="./README_EN.md">English</a>
</p>

## 介绍

UBS Memory（Unified Bus Service Core Memory）在超节点上基于UB硬件能力提供Memory高阶服务能力，实现超节点上的内存借用、共享、缓存等能力。

## 环境要求

**操作系统**：推荐 openEuler 24.03 LTS SP3或更高版本。

**架构**：项目代码不限制编译架构，支持使用目标操作系统提供的 x86_64 或 aarch64 工具链构建。aarch64 环境下，单元测试脚本会自动为 mockcpp 应用指令跳转和缓存刷新补丁。

## 软件要求

**构建工具：**

- `rpm-build`：用于生成 RPM 安装包
- `git`：用于获取源码和生成 RPM 源码归档
- `cmake` (≥ 3.13)：跨平台构建系统
- `ninja-build`：高速构建工具，替代 make

**编译环境：**

- `gcc`(≥ 10.3.1)：C 语言编译器
- `gcc-c++`(≥ 10.3.1)：C++ 语言编译器

**依赖库：**

- `numactl-devel`：NUMA (Non-Uniform Memory Access) 支持库。
- `systemd-devel`：systemd 服务管理支持库。
- `libboundscheck`：安全函数库，提供 `/usr/include/securec.h`，包含 `memcpy_s` 等安全 C 函数接口。
- `ubs-comm-devel`：UBS 通信库开发包，提供 `/usr/include/hcom/hcom_service.h` 和 HCOM 链接库。

在 openEuler 24.03 LTS SP3 或更高版本中，可以执行以下命令安装构建依赖：

```shell
dnf install -y rpm-build git make cmake gcc gcc-c++ ninja-build \
    numactl-devel systemd-devel libboundscheck ubs-comm-devel
```

`ubs-comm-devel` 会依赖安装运行时包 `ubs-comm-lib`。项目使用 `hcom_service.h`，库文件默认安装在 `/usr/lib64`。
如果当前软件源不提供上述软件包，请参考 [UBS Comm](https://gitcode.com/openeuler/ubs-comm) 项目获取源码并构建安装。

## 获取源码

```shell
git clone https://gitcode.com/openeuler/ubs-mem.git

cd ubs-mem
```

## 容器开发

可选择以下任一方式准备容器开发环境。

### 方式一：使用预构建镜像

项目提供基于 openEuler 24.03 LTS SP3 构建的多架构开发镜像，支持 x86_64 和 aarch64。镜像已预置项目编译及单元测试所需依赖，可直接用于构建和测试：

```shell
docker pull swr.cn-north-4.myhuaweicloud.com/ubscore/ubs-mem:oe2403-sp3-multiarch
```

在仓库根目录挂载源码并启动容器：

```shell
docker run --rm -it \
    -v "$(pwd):/workspaces/ubs-mem" \
    -w /workspaces/ubs-mem \
    swr.cn-north-4.myhuaweicloud.com/ubscore/ubs-mem:oe2403-sp3-multiarch bash
```

### 方式二：基于 Dockerfile 本地构建

仓库提供 `.devcontainer/Dockerfile`，用于构建包含项目编译、单元测试和 pre-commit 检查依赖的开发镜像。

安装并启动 Docker 后，在仓库根目录构建开发镜像。构建上下文必须为仓库根目录，以便 Dockerfile 读取 `.devcontainer/requirements.txt`：

```shell
docker build -f .devcontainer/Dockerfile -t ubs-mem-dev .
```

将源码挂载到镜像预设的工作目录并启动容器：

```shell
docker run --rm -it \
    -v "$(pwd):/workspaces/ubs-mem" \
    ubs-mem-dev bash
```

完成上述任一方式后，可在容器中执行以下命令构建项目或运行单元测试：

```shell
# 构建项目
sh build.sh -t release

# 运行全部 UT；首次执行时会自动初始化测试子模块
cd test
sh run_dt.sh
```

也可以使用 VS Code 的 Dev Containers 扩展打开仓库并选择 **Reopen in Container**。
该方式会读取 `.devcontainer/devcontainer.json`，自动构建镜像、初始化 Git 子模块、执行 CMake 配置检查并安装 pre-commit hook。
首次创建容器和初始化子模块时需要访问软件源及 `.gitmodules` 中配置的仓库。

## VS Code 转到定义（Ctrl+单击）

ubs-mem 头文件分散在多个目录，VS Code 默认找不到定义，Ctrl+单击不会跳转。

1. 用「打开文件夹」打开 **ubs-mem 仓库根目录**（包含 `src/`、`CMakeLists.txt` 的那一层）。
2. 安装扩展 [C/C++](https://marketplace.visualstudio.com/items?itemName=ms-vscode.cpptools)（`ms-vscode.cpptools`）。不要同时启用 Clangd，两个语言服务会抢「转到定义」。
3. 状态栏选择配置 `linux-aarch64` 或 `linux-x64`，然后 `Ctrl+Shift+P` → `Developer: Reload Window`。
4. 如果 Ctrl+单击变成了多光标，把 `editor.multiCursorModifier` 设为 `alt`（仓库 `.vscode/settings.json` 已设置）。
5. 更准确的跳转（可选）需要生成编译数据库：

```shell
chmod +x scripts/setup-vscode-intellisense.sh
./scripts/setup-vscode-intellisense.sh
```

然后 `Ctrl+Shift+P` → `C/C++: Reset IntelliSense Database`。仓库已提交 `.vscode` 配置，即使 cmake 因缺依赖失败，工程内部符号也可以跳转。

## 构建项目

代码仓中提供了统一的编译构建脚本 `build.sh`。使用 `-t` 指定 debug、release 等直接编译类型：

```shell
# RPM
sh build.sh -p
# 普通编译
sh build.sh -t release
```

构建默认使用当前可用 CPU 核心数的 50%（至少 1 个任务），可通过 `--jobs`（或 `-j`）指定并发数，也可以使用 `BUILD_JOBS` 环境变量；命令行参数优先级更高：

```shell
sh build.sh -t release --jobs 8
BUILD_JOBS=8 sh build.sh -t release
```

直接编译产物位于 `build/<build-type>/output/`。生成 RPM 包时执行：

```shell
sh build.sh -p
```

- `-p` 会通过 `ubs-mem.spec` 执行独立的 RelWithDebInfo 构建，因此与 `-t` 同时使用时会忽略 `-t`。
- RPM 包输出至 `build/rpm`。

## 项目结构

```text
.
├── .devcontainer/  // 容器开发环境配置
├── 3rdparty/       // 第三方接口和依赖
├── cmake/          // CMake 构建、依赖及打包配置
├── docs/           // 安装部署、API、配置、安全说明及专项设计文档
├── example/        // 共享内存使用样例
├── script/         // RPM/DEB 打包脚本、服务配置及 systemd 单元文件
├── src/            // 守护进程和 SDK 的实现源码及头文件
├── test/           // 单元测试、模糊测试及测试脚本
├── CMakeLists.txt  // 顶层 CMake 构建入口
├── build.sh        // 统一的构建脚本入口
└── ubs-mem.spec    // RPM 打包规范
```

## 开发者测试

运行单元测试前需要安装 `git`、`patch`、`libasan`、`openssl` 和 `openssl-devel`：

```shell
dnf install -y git patch libasan openssl openssl-devel
```

首次执行 `sh run_dt.sh` 时，脚本会联网拉取 `googletest` 和 `mockcpp` Git 子模块；请确保能够访问 `.gitmodules` 中配置的仓库地址。

```shell
cd test

# 编译并运行全部 UT，默认不生成覆盖率报告
sh run_dt.sh

# 发生首个失败时立即停止
sh run_dt.sh --fast

# 仅编译 UT
sh run_dt.sh --skip-run-tests

# 指定编译并发数；默认使用当前可用 CPU 的 60%
sh run_dt.sh --jobs 8
```

覆盖率统计默认关闭。如系统已安装 `lcov` 和 `genhtml`，可执行 `sh run_dt.sh --coverage`。详细报告位于 `test/build/gcovr_report/index.html`。

## 使用说明

- **安装部署**

    安装部署相关内容请参见 [安装部署](docs/zh/ubsm_installation_deployment.md)。

- **API接口**

    API相关内容请参见 [接口说明](docs/zh/ubsm_api_description.md)。

    文档中的共享内存和内存借用样例依赖 UB 硬件、UBS Engine 及已部署的 ubsmd 服务，不是脱离物理环境的独立样例。

- **共享内存样例**

    `UBSM_FLAG_CACHE` 模式下创建、映射、读写和释放 128MB 共享内存的完整样例请参见[example/README.md](example/README.md)。

## License

ubs-mem 采用 Mulan V2 License。

## 贡献指南

请阅读[贡献指南](CONTRIBUTING.md)以了解如何贡献项目。

## 说明

此开源项目非华为产品，仅提供有限支持。

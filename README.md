# HXengineEditorForAndroid

![Android 编辑器](docs/editor.png)

Android 触屏版 HXEngine 编辑器，包含：

- **APK 甲（launcher）**：启动器，内置 APK 乙，申请安装权限并调起系统安装器。
- **APK 乙（editor）**：Vulkan 引擎编辑器，接近桌面版的层级 / 视口 / 检查器 / 控制台布局。
- **内置组件下载器**：JDK 21、Gradle、CMake、Android SDK Platform 34，全部面向 ARM64/aarch64。APK 签名使用内置 `apksig`，不需要外部 JDK/apksigner。
- **arm64 APK 打包器**：把当前项目打包成可独立安装的 Android arm64 APK。

> 目录：`E:\AB\HXEngine\Editor\HXengineEditorForAndroid`
> 引擎源码：`E:\AB\HXEngine\Editor\HXengineEditorForAndroid\engine`
> GitHub：**https://github.com/HXStudioShiroko/HXengineEditorForAndroid**
> Windows Editor → Android 功能对齐表：[FEATURE_PARITY.md](FEATURE_PARITY.md)

## 直接下载

- Release：**https://github.com/HXStudioShiroko/HXengineEditorForAndroid/releases/tag/v1.0.0**
- 先装 `HXengineEditorForAndroid-Launcher.apk`
- 再通过启动器安装 `HXengineEditorForAndroid-Editor.apk`

## 可用性状态

**可以编辑场景并导出可安装的 arm64 APK。**

已在 MuMu Android 15 实测：

- 打开默认 Hello Cube 场景
- 点击层级选中对象
- 修改位置/旋转/缩放并应用
- `构建 APK` 生成 `/storage/emulated/0/HXEngine/demo-arm64.apk`
- APK 在进程内用 `apksig` 签名（v1 + v2）
- 安装导出 APK 成功并启动场景

导出 APK 只包含：

```text
lib/arm64-v8a/libassimp.so
lib/arm64-v8a/libhxruntime.so
```

没有 x86_64。

> APK 签名不再依赖设备上的 JDK；之前的 Linux glibc JDK 不能直接运行在 Android bionic 上，已改为内置 `apksig`。

---

## 1. 界面

横屏布局，尽量对齐桌面编辑器：

```
┌────────────┬──────────────────────────────────────┬────────────┐
│   层级      │ 工具条：保存 构建 组件 导入 使用说明   │   检查器    │
│            ├──────────────────────────────────────┤            │
│ 场景对象列表 │                                      │ 选中对象    │
│            │          Vulkan 视口                  │ 位置 X/Y/Z  │
│ +方块 +地形 │                                      │ 缩放 X/Y/Z  │
│            │                                      │ 应用变换    │
│            ├──────────────────────────────────────┤            │
│            │ 控制台：操作 / 构建 / 工具日志          │ 地形/摄像机 │
└────────────┴──────────────────────────────────────┴────────────┘
```

- 左侧：层级；点击对象选中。
- 中间：Vulkan 视口；上方工具条；下方实时控制台。
- 右侧：检查器；名称、位置/旋转/缩放、碰撞箱、物理、场景设置、项目资产、属性动画、过场动画、GLSL Shader。
- 属性动画：新建动画、添加位置/旋转/缩放关键帧、点击应用到对象。
- 过场动画：新建过场、按时间添加镜头关键帧、选择视频、设为场景开场。
- GLSL：导入预编译 `.spv` 应用到当前场景；Android 不运行 glslc。
- 深色主题、面板标题、强调色接近桌面版 HXEditor。

### 触屏操作

| 操作 | 功能 |
|---|---|
| 点击视口 | 射线拾取对象 |
| 点击层级行 | 选中对象 |
| 长按视口对象 | 开始拖动；按当前模式移动/高度/旋转 |
| 抬笔/压笔 + 长按地形 | 雕刻地形高度 |
| 单指拖动空白处 | 旋转编辑视角 |
| 双指捏合 | 前后缩放视角 |
| 左侧 + 方块 | 在视角中心添加方块 |
| 左侧 + 地形 | 弹窗输入尺寸后生成高度图地形 |
| 顶部 保存 | 保存场景并同步回启动器项目目录 |
| 顶部 构建 APK | 生成 arm64 APK |
| 顶部 组件 | 下载/解压自举组件 |
| 顶部 导入 | 打开内置 GUI 文件管理器 |
| 顶部 使用说明 | 应用内帮助 |

---

## 2. 安装流程

1. 安装 **APK 甲**：`launcher/build/outputs/apk/debug/launcher-debug.apk`
2. 打开启动器，点击 **安装 / 启动内置编辑器**。
3. 首次会跳转 **安装未知应用** 权限；允许后返回。
4. 点击按钮，系统安装器会打开内置的 **APK 乙**。
5. 安装完成后启动器会自动/手动启动编辑器。

启动器把编辑器 APK 作为 `assets/editor.apk` 嵌入；内置 `ApkProvider` 通过 `content://` URI 交给系统安装器，不需要把文件写到公共目录。

### 项目目录

- 启动器项目：`/data/data/com.hxengine.launcher/files/projects/`
- 编辑器工作副本：`/data/data/com.hxengine.editor/files/projects/demo/`
- 编辑器启动时通过启动器的 `ProjectProvider` 同步项目；保存时写回启动器项目目录。
- Android 沙箱不允许 APK 乙直接打开 `/data/data/<甲>/`，因此使用 ContentProvider 桥接，这是系统限制下的等效实现。

---

## 3. 文件导入：内置 GUI 文件管理器

点击顶部 **导入**：

- 打开深色 GUI 文件管理器，而不是系统文档选择器。
- 默认从 `/storage/emulated/0` 内部存储开始。
- 可切换：
  - **项目**：当前项目目录
  - **应用私有**：`/data/data/com.hxengine.editor/files/`
  - **外部私有**：`/storage/emulated/0/Android/data/com.hxengine.editor/files/`
  - **内部存储**：`/storage/emulated/0`（需要“所有文件访问权限”，首次点击会自动打开授权页）
- 目录可进入、上级可返回；文件显示大小。
- 点击文件后复制到：

```text
<项目>/Assets/Imported/<文件名>
```

- 支持任意文件类型（图片、GIF、OBJ/PMX、音频、shader 等）；
- **PMX**：内置 Java 静态 PMX→OBJ 转换器，复制材质贴图并应用到选中对象；
- **FBX/glTF/GLB/DAE**：Android arm64 内置 Assimp，导入时烘焙 `.hxskel`，并尝试提取最大漫反射贴图。
  复制后在项目资源目录中可用。
- 重名文件自动追加 `.1`、`.2`。
- 控制台记录完整导入路径。

> 当前 Android 版直接复用项目资产目录；导入后的资源可被场景/打包器引用。
> 后续可以把导入结果自动注册到资产清单。

---

## 4. 构建 arm64 APK

顶部 **构建 APK**：

1. 读取内置 `assets/runtime-template.apk`（arm64 运行时模板）。
2. 用当前项目替换模板 `assets/`。
3. 移除 `lib/x86_64`，只保留 `lib/arm64-v8a`。
4. 用内置 `apksig` 在 ARM64 Android 进程内签名（v1 + v2），不依赖外部 JDK/apksigner。
5. 输出：

```text
/storage/emulated/0/HXEngine/<project>-arm64.apk
```

如果未授予 `MANAGE_EXTERNAL_STORAGE`，回退到：

```text
/Android/data/com.hxengine.editor/files/HXEngine/
```

> 构建只产出 **Android arm64** APK，不产出 x86_64。

### 自举组件

顶部 **组件** 会下载到：

```text
/data/data/com.hxengine.editor/files/toolchain/
├─ jdk/                 # Temurin JDK 21 aarch64
├─ gradle/              # Gradle 8.7（Java，ARM64 可运行）
├─ cmake/               # CMake Linux aarch64
├─ sdk-platform/        # Android SDK Platform 34 资源
└─ apksigner/           # uber-apk-signer.jar（平台无关 Java）
```

**不下载任何 x86_64 工具链。** 编辑器 APK、运行时模板、导出 APK 均只包含 `lib/arm64-v8a`。

官方 Android NDK/Build-Tools 的 Linux 主机二进制是 x86_64，无法在 arm64 Android 执行，因此不纳入自举组件。内置 APK 打包器使用：

- arm64 运行时模板
- JDK 21 aarch64
- `uber-apk-signer.jar`（Java）
- Java ZIP 重打包

这不影响导出 APK 的目标 ABI：最终 APK 只有 arm64。

---

## 5. 编译 Android 工程

环境：

- JDK 21
- Android SDK 34
- NDK r27c（仅 PC 构建主机使用，编译目标是 arm64-v8a）
- Gradle 8.7
- CMake 3.22.1（SDK 内）

```powershell
$env:JAVA_HOME = "C:\Program Files\Eclipse Adoptium\jdk-21.0.11.10-hotspot"
$env:ANDROID_HOME = "C:\android-sdk"
$env:ANDROID_NDK_ROOT = "E:\android-ndk-r27c"

cd "E:\AB\HXEngine\Editor\HXengineEditorForAndroid"
C:\gradle-8.7\gradle-8.7\bin\gradle.bat --no-daemon `
  "-Dorg.gradle.java.home=$env:JAVA_HOME" `
  :launcher:assembleDebug
```

产物：

```text
editor/build/outputs/apk/debug/editor-debug.apk
launcher/build/outputs/apk/debug/launcher-debug.apk
```

`launcher` 的 `copyEditorApk` 任务会先构建 `editor`，再把编辑器 APK 复制到 `launcher/src/main/assets/editor.apk`。



安装：

```powershell
adb install -r launcher/build/outputs/apk/debug/launcher-debug.apk
```

---

## 6. 目录结构

```text
HXengineEditorForAndroid/
├─ settings.gradle
├─ build.gradle
├─ editor/
│  ├─ build.gradle
│  ├─ src/main/AndroidManifest.xml
│  ├─ src/main/java/com/hxengine/editor/
│  │  ├─ MainActivity.java          # 桌面式布局 + 触屏
│  │  ├─ EditorSurface.java         # SurfaceView / JNI
│  │  ├─ FileBrowserActivity.java   # GUI 文件管理器
│  │  ├─ ProjectStore.java          # 项目/启动器同步
│  │  ├─ LauncherProjects.java      # ContentProvider 桥
│  │  ├─ ToolchainManager.java      # 组件下载/解压
│  │  └─ ApkBuilder.java            # arm64 APK 打包/签名
│  └─ src/main/assets/
│     ├─ default_project/           # 默认 HelloCube 项目
│     └─ runtime-template.apk       # arm64 运行时模板
├─ launcher/
│  └─ src/main/java/com/hxengine/launcher/
│     ├─ MainActivity.java          # 安装/启动编辑器
│     ├─ ApkProvider.java           # content:// APK
│     ├─ ProjectProvider.java       # /data/data/<甲>/projects
│     └─ InstallReceiver.java
└─ editor/src/main/cpp?             # 原生桥接实际在引擎 Source/HXRuntime/Android
```

原生桥接位于：

```text
E:\AB\HXEngine\Editor\HXengineEditorForAndroid\engine\Source\HXRuntime\Android\AndroidEditor.cpp
```

CMake 目标 `hxeditor` 由 `HX_ANDROID_EDITOR=ON` 启用。

---

## 7. 当前实现边界

已实现：

- 启动器安装内置编辑器
- 桌面式层级/视口/检查器/控制台
- 点击拾取、长按拖动、单指旋转、双指缩放
- 添加方块/地形（地形尺寸弹窗）
- 位置/缩放编辑
- GUI 文件管理器导入
- 场景保存
- 项目与启动器 `/data/data/<甲>/` 同步
- arm64 APK 打包/签名
- 组件下载/解压

尚未完全对齐桌面版：

- 桌面版全部 ImGui 面板（资源拖拽、完整动画/着色器编辑器、打包向导）尚未逐项移植
- Android 版检查器目前提供位置/缩放，旋转/颜色/材质等可继续扩展
- PMX/FBX 导入的 Assimp 依赖在 Android 编辑器原生库中未启用（桌面 Editor 已支持）
- 官方 NDK/Build-Tools 无法在 arm64 Android 执行，见第 4 节

---

## 8. 故障排查

| 现象 | 处理 |
|---|---|
| 启动器提示未安装 | 允许“安装未知应用”，再点安装 |
| 安装器不弹出 | 检查 `REQUEST_INSTALL_PACKAGES` 权限，重新安装启动器 |
| 视口黑屏 | 确认设备 Vulkan 1.2；检查控制台和 logcat `HXEngine` |
| 项目为空 | 清除编辑器数据，让默认项目重新复制 |
| 构建输出到应用目录 | 授予“所有文件访问权限”，否则使用回退路径 |
| 组件下载慢 | 构建 APK 不再依赖 JDK/apksigner；JDK 只用于可选的自举 Gradle 流程 |

日志：

```text
adb logcat -s HXEngine
```

---

## 版权

```text
© 2026.11.02 HX Studio 保留所有权利 · 中国·北京 · 成立：2026.07.10
```

# GNXRayTracer

用 C++17 从零实现的 CPU 路径追踪渲染器。

![scene20：体渲染（烟雾与金属龙）](docs/images/scene20-volume.jpg)

GNXRayTracer 是一个学习性质的离线渲染器：从相机、几何求交、辐射度量学出发，逐步实现路径追踪积分器、微表面材质、法线贴图、Cook-Torrance 材质、三角网格模型与体渲染。算法与代码组织大量参考 *Physically Based Rendering: From Theory to Implementation*（第三版，PBRT-v3）；场景使用 XML 描述，示例场景按课程章节编号命名（`Resources/scenes/scene05_1.xml` ~ `scene21.xml`）。

## 功能一览

| 模块 | 内容 |
| --- | --- |
| 积分器 | `PathIntegrator`（迭代式路径追踪：直接光采样 + 幂启发式 MIS + 俄罗斯轮盘赌）、`VolPathIntegrator`（体渲染）；`integrators/` 中另有未接入场景加载器的 `DirectLightingIntegrator`、`WhittedIntegrator` |
| 光源 | 点光源、聚光灯、方向光、自发光几何体（面积光）、环境光 `InfiniteAreaLight`（XML 节点 `<InfiniteAreaLight>`，支持 HDR 环境贴图） |
| 材质 | Lambert、Oren-Nayar、完美镜面、导体镜面、粗糙导体（GGX 微表面）、电介质反射/透射、Cook-Torrance（metallic/roughness 工作流）；`materials/` 中另有 `PlasticMaterial`、`DisneyMaterial`（暂未接入场景加载器） |
| 贴图 | 反照率贴图（sRGB 解码）、粗糙度/金属度贴图（线性数据）、法线贴图与 `<BumpScale>`；MIPMap 三线性 / EWA 各向异性过滤 |
| 几何与模型 | 三角形（支持逐顶点 UV）、球体；`<Mesh>` 支持 `.obj`（tinyobjloader）与 `.3d` 格式 |
| 加速结构 | BVH（SAH 划分） |
| 介质 | 均匀介质 `HomogeneousMedium`、网格密度 `GridDensityMedium`（delta tracking 采样散射事件、ratio tracking 估计透射率）、Henyey-Greenstein 相函数 |
| 采样 | Halton 低差异序列；体渲染使用随机数发生器的 `PixelSampler` |
| 光谱 | 默认 `RGBSpectrum`（定义宏 `PBR_SAMPLED_SPECTRUM` 可切换为 `SampledSpectrum`） |
| 输出 | ACES Filmic 色调映射 + gamma 校正，minifb 窗口显示；多线程渲染，像素种子固定为 `(y << 16) ^ x`，结果与线程数无关 |

## 效果图

以下图片均由本渲染器渲染（与仓库内可执行文件同一色调映射链路），除 `scene20` 为 720×500 / 2048 spp 外，其余均为 800×600 / 2000 spp；`scene20` 使用 `VolPath` 积分器，其余使用 `Path` 积分器。

| | |
| --- | --- |
| ![scene10](docs/images/scene10-specular.jpg)<br>**scene10**：导体镜面（`ConductorSpecular`），金属球反射房间与灯光 | ![scene11_2](docs/images/scene11-glass.jpg)<br>**scene11_2**：电介质球体的折射与透射（左球带透射颜色，`Eta=1.4`） |
| ![scene14](docs/images/scene14-area-light.jpg)<br>**scene14**：天花板自发光面积光，柔和的半影与玻璃球折射 | ![scene16](docs/images/scene16-texture.jpg)<br>**scene16**：反照率贴图（`brick.png` 砖墙、`painted_cement_albedo.png` 球体）与玻璃球 |
| ![scene17](docs/images/scene17-normal-map.jpg)<br>**scene17**：反照率 + 法线贴图（瓷砖墙、水泥球、木纹球） | ![scene18](docs/images/scene18-cook-torrance.jpg)<br>**scene18**：Cook-Torrance 材质（瓷砖、金属球、木纹球） |
| ![scene19](docs/images/scene19-mesh.jpg)<br>**scene19**：`<Mesh>` 加载 `mesh/spot.obj`，木材 Cook-Torrance 材质 | ![scene20](docs/images/scene20-volume.jpg)<br>**scene20**：体渲染 `VolPath`，`density_render.70.volume` 烟雾 + `mesh/dragon.3d` 金属龙 |

## 目录结构

```
GNXRayTracer/
├── core/           # 核心设施：几何/变换、频谱、BSDF、微表面分布、介质、采样、积分器基类、场景加载器等
├── camera/         # 透视相机（Orthographic 保留在代码中，未接入）
├── filters/        # 高斯重建滤波器（GaussianFilter）
├── shape/          # Sphere、Triangle，以及 .3d 网格读取（plyRead.h）
├── accelerator/    # BVHAccel（SAH 划分）
├── integrators/    # PathIntegrator、VolPathIntegrator、DirectLightingIntegrator、WhittedIntegrator
├── lights/         # PointLight、SpotLight、DistantLight、DiffuseAreaLight、InfiniteAreaLight
├── materials/      # Matte、Mirror、Metal、Glass、Plastic、Disney、CookTorrance
├── media/          # HomogeneousMedium、GridDensityMedium
├── samplers/       # HaltonSampler、LowDiscrepancy（Sobol 矩阵）
├── textures/       # ConstantTexture、ImageTexture（MIPMap / EWA）
├── ui/             # main.cpp（命令行入口）、Renderer（窗口、线程池、色调映射）
├── thirdparty/     # minifb、stb、tinyxml2、tinyobjloader
├── Resources/      # 场景 XML、贴图、模型、密度网格、HDR 等资源
├── docs/images/    # README 效果图
└── CMakeLists.txt
```

## 构建

### 依赖

- CMake ≥ 3.5，支持 C++17 的编译器（Windows 下使用 Visual Studio 2022 验证）
- 第三方库均已随仓库提供，无需额外下载：minifb（窗口）、stb（图像读写）、tinyxml2（XML）、tinyobjloader（OBJ）
- Linux 下 minifb 需要 X11 / OpenGL 开发包：`libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libxkbcommon-dev mesa-common-dev libgl1-mesa-dev`

### Windows（Visual Studio 2022）

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\GNXRayTracer.exe
```

### macOS / Linux

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/GNXRayTracer
```

macOS 下目标为 `.app` 包（`MACOSX_BUNDLE TRUE`），可执行文件位于 `build/GNXRayTracer.app/Contents/MacOS/`。

### 编码约定

源码统一为 UTF-8（无 BOM）+ CRLF（见 `.editorconfig`），Windows 下为 MSVC 开启了 `/utf-8` 等编译选项。

## 运行

在仓库根目录直接运行即可打开窗口渲染默认场景 `Resources/scenes/scene20.xml`（程序依次尝试 `Resources/scenes/scene20.xml`、`../Resources/scenes/scene20.xml`、`../../Resources/scenes/scene20.xml`）。

| 命令行参数 | 说明 |
| --- | --- |
| `--scene <xml>` | 指定要渲染的场景文件 |
| `--check-scene [scene] [report]` | 不打开窗口：加载场景并输出统计信息（物体数、图元数、光源数、包围盒、相机参数、逐个光源的 `Sample_Li` 结果、中心/角落像素）到标准错误或 `report` 文件，用于检查场景 |

窗口尺寸、采样数、最大深度、积分器都由场景文件的 `<Render>` 节点决定（缺省为 800×600、500 spp、最大深度 8、`Path`）。渲染使用全部硬件线程，每完成一个像素即刷新到窗口；窗口没有交互控件，关闭窗口即退出。

## 场景文件格式

场景是一个 XML 文件，根节点为 `<Scene>`，包含 `<Camera>`、`<Render>`、`<Media>`、`<Materials>`、`<SceneObjects>`、`<Lights>` 等子节点。坐标与向量写作 `x, y, z`（逗号或空白分隔）。

### `<Camera>`

| 标签 | 说明 | 缺省值 |
| --- | --- | --- |
| `<Position>` | 相机位置 | `0, 0, 0` |
| `<Target>` | 观察目标点 | `0, 0, 1` |
| `<Up>` | 上方向 | `0, 1, 0` |
| `<NearZ>` / `<FarZ>` | 近/远平面（当前解析但不参与投影矩阵） | `0.1` / `1000` |
| `<Fov>` | 视场角（度） | `60` |
| `<Medium>` | 相机所在介质名（引用 `<Media>` 中的 `<Medium>`） | 无 |

### `<Render>`

| 标签 | 说明 | 缺省值 |
| --- | --- | --- |
| `<Integrator>` | `Path` 或 `VolPath`；场景定义了 `<Media>` 时缺省为 `VolPath` | `Path` |
| `<Width>` / `<Height>` | 输出分辨率 | `800` / `600` |
| `<SamplesPerPixel>` | 每像素采样数 | `500` |
| `<MaxDepth>` | 路径最大弹射次数 | `8` |

### `<Media>` 与 `<Medium>`

| 标签 | 说明 |
| --- | --- |
| `<Name>` | 介质名 |
| `<Type>` | `Homogeneous` 或 `GridDensity` |
| `<G>` | Henyey-Greenstein 相函数不对称因子，取值 `(-1, 1)`，缺省 `0` |
| `<SigmaA>` / `<SigmaS>` | `Homogeneous`：吸收/散射系数（RGB） |
| `<File>` | `GridDensity`：密度网格文件，相对场景文件所在目录 |
| `<ScatteringScale>` | `GridDensity`：散射缩放系数，缺省 `1` |
| `<Transform>` | `GridDensity`：`<Position>`、`<Rotation>`、`<Scale>` |

`<SceneObject>` 内的 `<MediumInterface>` 通过 `<Inside>` / `<Outside>` 指定两侧介质（两者必须不同），用于包围介质的边界几何体。

### `<Materials>` 与 `<Material>`

每个材质有 `<Name>`（被 `<SceneObject>` 的 `<Material>` 引用）和 `<Type>`。所有材质都可选的标签：`<NormalMap>`（切空间法线贴图）与 `<BumpScale>`（缺省 `1`，`0` 表示忽略贴图；仅 `Lambert` / `OrenNayar` / `DielectricSpecular` / `Glass` / `CookTorrance` 使用）。

| `<Type>` | 对应实现 | 参数 |
| --- | --- | --- |
| `Lambert` | `MatteMaterial`（`LambertianReflection`） | `<Albedo>` 或 `<AlbedoMap>`（必需其一） |
| `OrenNayar` | `MatteMaterial`（`OrenNayar`） | `<Albedo>` 或 `<AlbedoMap>`；`<Sigma>` 粗糙度（弧度，`[0, π/2]`，缺省 `0`） |
| `Mirror` | `MirrorMaterial`（完美镜面） | `<ReflectionColor>`（缺省 `1,1,1`） |
| `ConductorSpecular` | `MirrorMaterial` + `FresnelConductor` | `<Eta>`、`<AbsorptionCoef>`（必需）；`<ReflectionColor>`（可选） |
| `Metal` | `MetalMaterial`（`MicrofacetReflection` + GGX + `FresnelConductor`） | `<Eta>`、`<AbsorptionCoef>`、`<Roughness>`（必需，`(0, 1]`） |
| `DielectricSpecular` / `Glass` | `GlassMaterial`（光滑时 `FresnelSpecular`，粗糙时微表面反射/透射） | `<Eta>`（缺省 `1.5`）；`<TransmissionColor>`（缺省 `0,0,0`） |
| `CookTorrance` | `CookTorranceMaterial`（`CookTorranceBxDF`） | `<Albedo>` / `<AlbedoMap>`；`<Roughness>` / `<RoughnessMap>`（缺省 `1`）；`<Metallic>` / `<MetallicMap>`（缺省 `0`） |

贴图规则：`<XxxMap>` 存在且文件可读时使用贴图，否则回退到 `<Xxx>` 常量（缺文件会打印 warning）；`AlbedoMap` 按 sRGB 解码，`RoughnessMap` / `MetallicMap` / `NormalMap` 按线性数据处理。

### `<SceneObjects>` 与 `<SceneObject>`

| 标签 | 说明 |
| --- | --- |
| `<Material>` | 引用的材质名；缺省为灰色 Lambert；带 `<MediumInterface>` 时可为空 |
| `<Emissive>` | 出射辐射亮度（RGB）；非零时该对象的每个图元同时成为 `DiffuseAreaLight`，且必须指定 `<Material>` |
| `<Transform>` | `<Position>`、`<Rotation>`（角度，各轴依次 X→Y→Z 旋转）、`<Scale>`（1 个数或 3 个数），变换形式为 `Translate * Rz * Ry * Rx * Scale` |
| `<MediumInterface>` | `<Inside>` / `<Outside>` 介质名 |
| `<Primitives>` | 几何体列表：`<Triangle>`（3 个 `<Vertex>x, y, z[, u, v]</Vertex>`）和/或 `<Sphere>`（`<Radius>`） |
| `<Mesh>` | 模型文件：`.3d` 相对场景文件所在目录，其余（如 `.obj`）相对场景目录下的 `mesh/`（`Resources/scenes/mesh/`）；与 `<Primitives>` 二选一或同时使用 |

球体的 `<Scale>` 以 x 轴方向长度统一缩放半径，`<Rotation>` 只影响球面参数化（UV 极点与纹理走向）。

### `<Lights>`

| 标签 | 参数 |
| --- | --- |
| `<PointLight>` | `<Position>`、`<Intensity>`（RGB）、`<Attenuations>`（`A, B, C`，衰减为 `1 / (C + B·d + A·d²)`，缺省 `1, 0, 0`） |
| `<SpotLight>` | `<Position>`、`<Direction>`、`<Intensity>`、`<InnerAngle>`（缺省 `10`）、`<OuterAngle>`（缺省 `45`）、`<Attenuations>` |
| `<DirectionalLight>` | `<Direction>`（光线传播方向）、`<Radiance>`（RGB） |
| `<InfiniteAreaLight>` | `<Texture>`（等距柱状 HDR 贴图，路径相对场景文件所在目录，如 `texture/MonValley1000.hdr`；省略则为恒定辐射亮度）、`<Intensity>`（RGB，缺省 `1, 1, 1`）、可选 `<Transform>`（贴图顶部为局部 `+Z`，需旋转到世界 `+Y`，例如 `<Rotation>-90, 0, 0</Rotation>`） |

面光源不在这里定义，而是由 `<SceneObject>` 的 `<Emissive>` 产生。

## 示例场景

| 场景 | 内容 | 积分器 |
| --- | --- | --- |
| `scene05_1.xml` | 矩形与球体，仅几何体与相机，无灯光/材质（渲染为黑） | Path |
| `scene05_2.xml` | 康奈尔盒与两个球体，无灯光/材质（渲染为黑） | Path |
| `scene07.xml` | 康奈尔盒 + 方向光、点光源、聚光灯，使用默认灰色材质 | Path |
| `scene08.xml` | Lambert 材质与直接光照（三盏灯） | Path |
| `scene09.xml` | 与 `scene08` 结构相同，反照率与灯位/强度不同 | Path |
| `scene10.xml` | 导体镜面球体（`ConductorSpecular`） | Path |
| `scene11_1.xml` | 电介质反射与折射（`DielectricSpecular`） | Path |
| `scene11_2.xml` | 两个电介质球，其中一个带透射颜色（`Eta=1.4`、`TransmissionColor 1,1,0.75`） | Path |
| `scene13.xml` | Lambert 球 + 电介质球 | Path |
| `scene14.xml` | 天花板自发光面积光 + 漫反射球与玻璃球 | Path |
| `scene16.xml` | 反照率贴图（砖墙 `brick.png`、`painted_cement_albedo.png`）+ 玻璃球 | Path |
| `scene17.xml` | 反照率 + 法线贴图：瓷砖墙（`tile_*`）、水泥球（`painted_cement_*`）、木纹球（`wood_*`） | Path |
| `scene18.xml` | Cook-Torrance 材质（瓷砖、金属球、木纹球） | Path |
| `scene19.xml` | Cook-Torrance + `<Mesh>` 加载 `mesh/spot.obj` | Path |
| `scene20.xml` | 体渲染：`GridDensity` 烟雾 + `mesh/dragon.3d` 金属龙，`<Render>` 指定 720×500 / 512 spp / 深度 15 | VolPath |
| `scene21.xml` | 基于 scene19：删除三面墙与天花板仅保留地板，增加 `<InfiniteAreaLight>` 环境贴图 `texture/MonValley1000.hdr`；小奶牛 `spot.obj` 使用 `Mirror` 镜面材质 | Path |

## 实现说明

- **场景加载**：`LoadSceneFromXml`（`core/SceneLoader.cpp`）解析 XML，把三角形/球体包装为 `GeometricPrimitive`（带材质与可选 `DiffuseAreaLight`），再交给 `BVHAccel`（SAH 划分）构建 `Scene`。
- **渲染循环**：`Renderer`（`ui/Renderer.cpp`）根据场景的相机与 `<Render>` 设定创建 `PerspectiveCamera`、采样器与积分器；每个像素用固定种子 `(y << 16) ^ x` 初始化采样器，按 spp 循环调用积分器的 `Li()`，像素结果经 `ACESFilm` + `GammaCorrect` 转换为 8 位 RGB 写入帧缓冲。
- **直接光照**：`UniformSampleOneLight` + `EstimateDirect`（`core/Integrator.cpp`）：非 delta 光源同时做光源采样与 BSDF 采样，并用幂启发式 `PowerHeuristic` 加权；delta 光源（点、聚光）只做光源采样。
- **体渲染**：`VolPathIntegrator`（`integrators/VolPathIntegrator.cpp`）沿路径对介质调用 `Medium::Sample`（`GridDensityMedium` 为 delta tracking）采样散射事件，用 `VisibilityTester::Tr`（ratio tracking）计算阴影透射率。
- **微表面与 Cook-Torrance**：
  - `MetalMaterial` 使用 `MicrofacetReflection` + `TrowbridgeReitzDistribution`（GGX）+ `FresnelConductor`。
  - `CookTorranceBxDF`（`core/Reflection.cpp`）把漫反射与镜面 DFG 写在同一个 `f()` 中：D 为 GGX（`alpha = roughness²`，各向同性），G 为 Smith + Schlick-GGX（`k = (roughness + 1)² / 8`），F 为 `FresnelSchlick(F0)`，`F0 = mix(0.04, albedo, metallic)`，漫反射权重 `Kd = (1 - F)(1 - metallic)`；`Sample_f` 为 50% 余弦半球采样 + 50% GGX 可见法线采样，`Pdf` 为两者各半的混合。
- **法线贴图**：`Material::NormalMap`（`core/Material.cpp`）由几何法线与切线构造 TBN，把切空间法线转到世界空间，`<BumpScale>` 在 `(0, 0, 1)` 与贴图法线之间插值。
- **色调映射**：`ACESFilm`（Narkowicz 拟合）后接 `GammaCorrect`，见 `ui/Renderer.cpp`。

## 注意事项

- `scene18.xml` 的 `M_CookTorrance_Ball3` 引用的 `ChristmasTreeOrnament018_*` 贴图不在仓库中，加载时会打印 warning 并回退为常量；该材质没有被任何场景对象使用。
- `<Camera>` 的 `<NearZ>` / `<FarZ>` 会被解析，但 `CreatePerspectiveCamera` 固定使用近平面 0.01、远平面 1000。
- `scene05_1` / `scene05_2` 没有灯光，窗口显示为黑色。
- `PlasticMaterial`、`DisneyMaterial`、`Orthographic` 相机与 `GaussianFilter` 已在代码中实现，但尚未接入场景加载器或渲染流程。

## 参考资料

- Matt Pharr, Wenzel Jakob, Greg Humphreys. *Physically Based Rendering: From Theory to Implementation*, 3rd Edition.
- B 站课程《从零打造渲染器》同步代码：<https://github.com/woyaofacai/FortuneRenderer>
- 第三方库：[minifb](https://github.com/emoon/minifb)、[stb](https://github.com/nothings/stb)、[tinyxml2](https://github.com/leethomason/tinyxml2)、[tinyobjloader](https://github.com/tinyobjloader/tinyobjloader)

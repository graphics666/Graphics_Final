# 篝火草坪夜景

双击 `build/bin/CampfireMeadow.exe` 进入山谷。初始机位在火堆南侧约六米处。可查看 [正面渲染](previews/meadow.png) 和 [侧面渲染](previews/side.png)。

| 操作 | 效果 |
| --- | --- |
| W / S | 沿当前朝向前进或后退 |
| A / D | 向左或向右平移 |
| 按住鼠标左键拖动 / 方向键 | 环顾四周 |
| 左 Shift + 移动键 | 快走 |
| 空格 | 暂停火焰、烟雾、火星与风的动画，仍可走动 |
| R | 回到初始机位 |
| F12 | 把当前窗口保存为 PNG，位置为启动时的工作目录 |
| Esc | 退出 |

相机随地形起伏，可在火堆周围约 64 × 64 米的范围内走动。石圈内部设有碰撞边界。

## 工程

`src/landscape.cpp` 生成多频山脊阿尔卑斯雪峰、高密度三段弯曲草叶、分层立体云杉林、雕琢木柴、灰烬火床、灼热炭块与光滑裂理岩石。`src/fluid_sim.cpp` 运行 `144×168×144` 三维 MacCormack 欧拉流体求解器、`64×72×64` 多重散射火光传播场与 GPU 火星粒子动力学。`src/main.cpp` 管理 4× MSAA 几何渲染、2048×2048 六面体软阴影贴图、天空体积云、五级 Jimenez 物理 Bloom 金字塔、AgX 电影色调映射与 2560×1440 高清截图。

`shaders/land.frag` 采用双尺度旋转抗平铺采样、GGX 微表面高光、16 采样泊松软阴影、草叶次表面透射与分层山谷夜雾。`fire.frag` 结合三维流体场、黑体火焰辐射曲线、月光/火光双照明薄烟与阴影遮挡的空气体积散射。`sparks.vert/frag` 基于 GPU 流体速度场渲染带快门运动模糊拖尾的火星。`sky.frag` 实现次体素边缘侵蚀的月夜体积云、多温度星空与银河微尘。

工程复用同级 `volumetric-clouds` 的 OpenGL 加载器、着色器封装、GLFW 压缩包及噪声、云密度和云光照计算着色器。完整运行资源由 CMake 复制到 EXE 旁的 `shaders/` 和 `assets/`。

## 构建与截图

在 Windows x64 Visual Studio 开发者命令提示符中，从本目录执行。需要 CMake 3.24 或以上，以及支持 OpenGL 4.3 的显卡。

```bat
cmake -S . -B build-local -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-local
build-local\bin\CampfireMeadow.exe
build-local\bin\CampfireMeadow.exe --capture previews\meadow.png
build-local\bin\CampfireMeadow.exe --side --capture previews\side.png
build-local\bin\CampfireMeadow.exe --benchmark
```

默认窗口为 1600 × 900，可调整大小。命令行截图以固定动画时刻渲染 2560 × 1440。基准模式在 1600 × 900 关闭垂直同步，预热后测量 60 帧平均耗时。

## 素材

以下素材来自 Poly Haven，采用 CC0。纹理已随工程打包，石圈网格经过尺度调整，冷杉枝叶从原素材的彩色和透明通道中裁出。运行时使用本地文件。

- 林地覆盖物及法线。[Forest Floor](https://polyhaven.com/a/forest_floor)
- 草地与碎石底色。[Aerial Grass Rock](https://polyhaven.com/a/aerial_grass_rock)
- 木柴和树干表面。[Bark Brown 02](https://polyhaven.com/a/bark_brown_02)
- 岩壁颜色和法线。[Rock Face 03](https://polyhaven.com/a/rock_face_03)
- 篝火石圈网格、颜色和法线。[Stone Fire Pit](https://polyhaven.com/a/stone_fire_pit)
- 冷杉枝叶纹理。[Fir Tree 01](https://polyhaven.com/a/fir_tree_01)

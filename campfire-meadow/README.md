# 篝火山谷

双击 `build/bin/CampfireMeadow.exe` 进入白天晴朗的山谷。右上角的时间和天气滑杆可以独立拖动。时间在白天、夕阳和夜晚之间过渡，天气在晴朗、阴天和雨天之间过渡。

阴天接近降雨时阵风增强，草叶、树干和树冠随风弯摆。降雨会打湿地面与岩石，水洼逐渐出现，炭火逐渐熄灭。天气转干后浅水退去，火堆自动复燃。

[九种组合](previews/weather-matrix.jpg) · [近处树冠对照](previews/conifer-comparison.jpg) · [远景同机位对照](previews/teton-terrain-comparison.jpg) · [草地和湿地对照](previews/meadow-lighting-comparison.jpg) · [积水近景](previews/rain-reflections.jpg) · [夕阳正面](previews/sunset.png) · [滑杆操作演示](previews/weather-transition.mp4) · [白天近景与滑杆](previews/weather-controls.png)

| 操作 | 效果 |
| --- | --- |
| 在画面内按住鼠标左键拖动 | 环顾四周 |
| 拖动右上角滑杆 | 调整时间或天气 |
| Tab，左右方向键 | 切换滑杆焦点并微调。焦点离开滑杆后，方向键继续控制视角 |
| W / S / A / D | 前后左右移动 |
| 左 Shift + 移动键 | 快走 |
| 空格 | 暂停风、雨、火焰与火星动画，仍可调整时间和天气 |
| R | 回到初始机位 |
| F12 | 将场景保存为 PNG，位置为启动时的工作目录 |
| Esc | 退出 |

## 构建与截图

在 Windows x64 的 Visual Studio 开发者命令提示符中，从本目录构建。需要 CMake 3.24 或以上，以及支持 OpenGL 4.3 的显卡。

```bat
cmake -S . -B build-local -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-local
build-local\bin\CampfireMeadow.exe
build-local\bin\CampfireMeadow.exe --time .5 --weather 0 --capture previews\sunset.png
build-local\bin\CampfireMeadow.exe --time 1 --weather 1 --capture previews\night-rain.png
build-local\bin\CampfireMeadow.exe --close --capture-ui --capture previews\controls.png
build-local\bin\CampfireMeadow.exe --benchmark
```

`--time` 和 `--weather` 的取值为 0 到 1，三种典型状态分别对应 0、0.5 和 1。`--night` 等价于 `--time 1`。`--procedural-fire` 可调出旧版实时流体作为对照。截图为 2560 × 1440，默认窗口及短时基准为 1600 × 900。

## 渲染

四张实拍 HDR 天空负责白天、夕阳、夜晚与阴雨的渐变。漫反射辐照度和按 GGX 粗糙度预过滤的天空反射共同决定草叶、泥土和岩石的受光。可在已有天空资源上运行 `python tools/bake_sky_reflections.py assets` 重新生成反射层。场景使用 4× MSAA、两级方向光阴影、环境遮蔽、接触阴影和 AgX 映射。方向光阴影随日照方向更新，连续风摆阶段主要依靠当前网格轮廓和局部接触阴影。 [环境反射的分离积分](https://cdn2.unrealengine.com/Resources/files/2013SiggraphPresentationsNotes-26915738.pdf) · [湿材质的受光](https://graphics.stanford.edu/~henrik/papers/egwr99/)

默认篝火流式解码相邻的两个预计算体积帧，分别使用烟雾与火焰通道。GPU 从当前发光场提取火光颜色和位置。林缘六株成年冷杉使用三套立体树干和主枝模型。部分针叶保留为立体几何，小片摄影枝簇沿原树冠的针叶分布填充其余密度。树干与主枝共享弯曲，外侧细枝有独立摆动，树根固定在地面。 [主干与枝叶风动参考](https://developer.nvidia.com/gpugems/gpugems3/part-i-geometry/chapter-6-gpu-generated-procedural-wind-animations-trees)

草地的植被密度和地面的泥土、草皮分布共享同一张覆盖图。近景有细叶草丛、分枝草穗和小片黄花，花瓣与箭形基生叶参考了当地的 Arrowleaf Balsamroot。 [大提顿原生草种](https://home.nps.gov/grte/learn/nature/grasses.htm) · [Arrowleaf Balsamroot](https://research.fs.usda.gov/feis/species-reviews/balsag)

远山的高程和地表图层采用相同的地理裁切。山脊与沟谷使用更密的网格，裸岩、植被与残雪的分布由真彩色和近红外航拍估算。山地林斑驱动远处树木的布置，雾量随视线经过的高度变化。可用 `python -B tools/bake_teton.py terrain-source assets --download` 重新获取并生成这两张图层。

降雨粒子使用已解析的场景深度遮挡。三处地形低洼在雨中逐渐积水，水面反射由半分辨率镜像相机重绘天空和场景几何，随视角和雨滴波纹变化。材质使用近似间接光。 [平面反射](https://dev.epicgames.com/documentation/unreal-engine/planar-reflections?application_version=4.27) · [实时降雨与水面涟漪](https://diglib.eg.org/items/b4d11d22-3e3d-4ac5-b33c-6b091143add1)

资源随构建复制到 EXE 相邻的 `assets/` 和 `shaders/`。离线素材转换脚本位于 `tools/`。

## 素材

- JangaFX 的 Small Camp Fire 提供火焰与烟雾缓存，采用 CC0。工程在原始 200 帧基础上生成了循环体积。 [JangaFX OpenVDB 动画](https://jangafx.com/software/embergen/download/free-vdb-animations#asset-7)
- 大提顿山脉的高程来自 USGS 3DEP，真彩色和近红外影像来自 USDA NAIP。 [3DEP 高程服务](https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer) · [National Map NAIP 影像服务](https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPImagery/ImageServer)
- 实拍天空均为 Poly Haven CC0 素材。 [白天](https://polyhaven.com/a/kloofendal_48d_partly_cloudy_puresky) · [夕阳](https://polyhaven.com/a/kloppenheim_06_puresky) · [夜晚](https://polyhaven.com/a/qwantani_moonrise_puresky) · [阴天](https://polyhaven.com/a/kloofendal_overcast_puresky)
- 地面、树皮、山岩、枝叶、石圈和苔岩来自 Poly Haven，采用 CC0。 [Forest Floor](https://polyhaven.com/a/forest_floor) · [Aerial Grass Rock](https://polyhaven.com/a/aerial_grass_rock) · [Bark Brown 02](https://polyhaven.com/a/bark_brown_02) · [Rock Face 03](https://polyhaven.com/a/rock_face_03) · [Fir Tree 01](https://polyhaven.com/a/fir_tree_01) · [Stone Fire Pit](https://polyhaven.com/a/stone_fire_pit) · [Rock Moss Set 01](https://polyhaven.com/a/rock_moss_set_01)
- 两株幼杉和成年冷杉取自 Poly Haven 的 CC0 模型。成年冷杉可由 1K glTF 和对应的 `fir_tree_01_twig_alpha_1k.png` 经 `tools/bake_mature_firs.py` 重新生成。 [Fir Sapling](https://polyhaven.com/a/fir_sapling) · [Fir Tree 01](https://polyhaven.com/a/fir_tree_01)

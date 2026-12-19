# 篝火山谷

[浏览 40 张 4K 实机截图](previews/README.md)　·　[火焰对照](previews/README.md#火焰大小)　·　[林下近景](previews/README.md#林下近景)　·　[操作](#操作)　·　[构建与截图](#构建与截图)　·　[技术架构](../README.md#技术架构)　·　[渲染](#渲染)

[![同一机位的四季，左上为春，右上为夏，左下为秋，右下为冬](previews/seasons.jpg)](previews/README.md)

## 季节、时间、天气与火焰

双击 `build/bin/CampfireMeadow.exe` 进入白天晴朗的山谷。窗口以 1600 × 900 为基准，随 Windows 显示缩放调整大小，启动时自动适应可用桌面并居中。

右上角的面板跟随所在显示器的缩放比例。四个滑杆可以独立拖动，也可以停在两个刻度之间。默认是夏季晴天。

| 滑杆 | 从左到右 |
| --- | --- |
| 时间 | 白天、夕阳、夜晚 |
| 天气 | 晴朗、阴天、降水 |
| 季节 | 春、夏、秋、冬 |
| 火焰大小 | 熄灭、默认、旺火 |

「火焰大小」的圆点是你设定的大小，橙色亮条显示当前火势。大雨会浇灭篝火，雨势减弱后会逐渐复燃。纯雪天最多减弱约三成火势。把滑杆拖到最左端可以手动熄火，放晴也不会自行点燃。

把季节拖到「春」，营地左右两侧和左侧小径旁的三棵阔叶树会开满粉白色的花。把滑杆停在春夏之间稍偏夏的位置，可以看到花瓣随风飘落，绿叶逐渐长满枝头。到「夏」时，树下仍留有一些残花。

把季节拖到「秋」并停一会儿，林缘的树叶会随风翻转落下。继续往冬天拖，树冠逐渐变稀，露出枝干。远处的常绿林和近处的小冷杉会保留针叶。把天气拖到最右端，入冬时雨会逐渐转为雨夹雪和雪。积雪覆盖量由季节决定，晴天也能看到雪景。

### 同一档旺火遇到不同天气

下图固定火焰大小为 `1`，时间为 `0.35`。先看上排的风和雨怎样改变火舌，再看下排。两张图的天气都调到了最右端，季节决定落下来的是雨还是雪。

| 夏季 · 阴天与暴雨 | 夏季降雨与冬季降雪 |
| :---: | :---: |
| [![阴天的夏季营地，火苗随风倾斜](previews/thumbs/fire-wind.webp)](previews/4k/fire-wind.webp)<br>**夏季 · 阴天起风** | [![雨幕中火焰变矮，仍有几缕亮焰](previews/thumbs/fire-mist.webp)](previews/4k/fire-mist.webp)<br>**夏季 · 雨中减弱** |
| [![暴雨浇灭火焰，石圈里露出湿黑的木柴](previews/thumbs/fire-rain.webp)](previews/4k/fire-rain.webp)<br>**夏季 · 暴雨熄火** | [![相同的降水设定下，雪花飘过仍在燃烧的柴堆](previews/thumbs/fire-snow.webp)](previews/4k/fire-snow.webp)<br>**冬季 · 雪中燃烧** |

在本目录运行以下命令，分别拍摄下排两张图。把 `--fire 1` 改为 `--fire 0.5` 可回到默认火势。

```bat
build\bin\CampfireMeadow.exe --4k --side --time 0.35 --weather 1 --season 0.33 --fire 1 --capture rain.png
build\bin\CampfireMeadow.exe --4k --side --time 0.35 --weather 1 --season 1 --fire 1 --capture snow.png
```

### 从树下到火堆

点击图片查看 4K 原图。[完整画廊](previews/README.md)列出了全部机位说明和环境参数。

| 春末 · 花瓣落在树根旁 | 秋季 · 同一棵树下的落叶 |
| :---: | :---: |
| [![粉白花瓣散落在树根和草丛之间](previews/thumbs/roots-spring.webp)](previews/4k/roots-spring.webp) | [![同一机位下的枯草、落叶和苔藓](previews/thumbs/roots-autumn.webp)](previews/4k/roots-autumn.webp) |
| **夏季 · 林缘松根** | **夏季 · 日落余晖** |
| [![林缘松树的根系沿坡面伸入土中](previews/thumbs/roots-summer.webp)](previews/4k/roots-summer.webp) | [![暮色中的炭火近景](previews/thumbs/close-fire.webp)](previews/4k/close-fire.webp) |
| **秋季 · 雨中倒影** | **冬季 · 暮雪与火光** |
| [![从水洼旁看雨中的秋林和篝火](previews/thumbs/reflections.webp)](previews/4k/reflections.webp) | [![雪花从火堆与远山之间飘过](previews/thumbs/flurries.webp)](previews/4k/flurries.webp) |

## 渲染分辨率

每次启动默认以 **2K** 渲染场景。点击「渲染分辨率」下方的按钮或按数字键即可切换，窗口大小保持不变，文字和控件始终按窗口原生分辨率绘制。

| 数字键 | 档位 | 16∶9 窗口下的场景分辨率 |
| --- | --- | --- |
| 1 | 1080p | 1920 × 1080 |
| 2 | 2K（默认） | 2560 × 1440 |
| 3 | 4K | 3840 × 2160 |
| 4 | 原生 | 跟随窗口像素尺寸 |

其他宽高比下，前三档会在各自的尺寸范围内按窗口比例渲染，避免画面拉伸。面板显示实际渲染尺寸。场景分辨率高于窗口时，程序会先以所选档位渲染，再缩小到窗口显示。

## 操作

| 操作 | 效果 |
| --- | --- |
| 在画面内按住鼠标左键拖动 | 环顾四周 |
| 拖动右上角滑杆 | 调整时间、天气、季节或火焰大小 |
| Tab，左右方向键 | 在时间、天气、季节、火焰大小、分辨率及场景之间切换焦点，用左右键微调滑杆、切换档位或转动视角 |
| W / S / A / D | 前后左右移动 |
| 左 Shift + 移动键 | 快走 |
| 空格 | 暂停风、落花、落叶、雨雪、火焰与火星动画，仍可调整四个滑杆 |
| R | 回到初始机位 |
| F12 | 将场景保存为 PNG，位置为启动时的工作目录 |
| Esc | 退出 |

## 构建与截图

在 Windows x64 的 Visual Studio 开发者命令提示符中，从本目录构建。需要 CMake 3.24 或以上，以及支持 OpenGL 4.3 的显卡。

```bat
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\bin\CampfireMeadow.exe
build\bin\CampfireMeadow.exe --time .5 --weather 0 --capture previews\sunset.png
build\bin\CampfireMeadow.exe --season .20 --capture previews\petals.png
build\bin\CampfireMeadow.exe --time 1 --weather 1 --capture previews\night-rain.png
build\bin\CampfireMeadow.exe --time .35 --weather 1 --season 1 --capture-ui --capture previews\winter.png
build\bin\CampfireMeadow.exe --close --capture-ui --capture previews\controls.png
build\bin\CampfireMeadow.exe --benchmark
build\bin\CampfireMeadow.exe --4k --orbit -23 --time 0.48 --season 0.68 --fire 0.85 --capture previews\hearth-4k.png
build\bin\CampfireMeadow.exe --4k --benchmark
```

`--time`、`--weather`、`--season` 和 `--fire` 均接受 0 到 1 的小数。`--fire` 默认值为 0.5，0 表示熄灭，1 表示旺火。时间和天气的三个刻度分别是 0、0.5 和 1。春夏秋冬分别对应 0、约 0.333333（默认）、约 0.666667 和 1。`--night` 等价于 `--time 1`。`--procedural-fire` 可调出旧版实时流体作为对照。

F12 按窗口最终显示的像素尺寸截图，默认隐藏面板。`--capture` 默认输出 2560 × 1440，`--benchmark` 默认使用 1600 × 900，两者都可以加上 `--4k` 在 3840 × 2160 下运行，不受桌面缩放影响。

交互模式默认使用 2K，按 **3** 或以 `--4k` 启动即可切换到 4K，窗口大小和面板分辨率不变。在较小的屏幕上也可以用 `--4k --capture` 导出完整的 4K 图片。

构建成功后可用 PowerShell 运行 `./packaging/package.ps1`，在 `packaging/dist` 生成便携 ZIP。脚本会检查 x64 程序的 DLL 导入，ZIP 中包含 EXE、着色器、素材与运行说明。

## 渲染

主视图先绘制不透明物体的深度，减少被遮挡表面的材质和光照计算。带透明边缘的针叶和花瓣跳过这一步，保留原来的多重采样抗锯齿。4K 下，木柴纤维、岩石颗粒、树皮、花瓣和叶脉的细节随观察距离平滑淡出，距离超过 5.6 米时沿用原有材质。

阴天接近降雨时阵风增强，草叶、树干和树冠随风弯摆。降雨会打湿地面与岩石，水洼逐渐出现，炭火逐渐熄灭。天气转干后浅水退去，火堆自动复燃。

早期光照版本的同机位对比保留在[夕阳、余晖与雨天](previews/twilight-lighting-comparison.jpg)和[白天、篝火近景与月夜](previews/alpine-light-comparison.jpg)中。

季节控制草色、针叶、山间残雪和谷底积雪。入冬时草叶逐渐压低，篝火附近留出融雪区。飞雪粒子在世界空间随风飘动，按场景深度遮挡。降水中液态水的比例决定地表湿润程度、水洼和溅水强度。

林缘加入七棵阔叶树，树干、分枝、细梢和折叠的叶片各有独立几何。为突出季节变化，部分近景松杉也采用落叶松式的变色和脱叶效果。季节决定留在枝上的叶量与地面落叶密度。空中飘落的叶片从阔叶树梢循环生成，沿风向翻转并落到地形或岩石表面。阴影和水面反射沿用相同的叶片位置与脱叶进度。

春季的五瓣花和新叶共用枝梢位置，开花的三棵树各有不同的花色。花瓣的飘落动画按时间循环，树上花量、绿叶和地面落花密度由季节滑杆决定，向回拖动就能恢复之前的花期。花期结束后，场景和阴影跳过整批花朵的绘制。

晴朗夜空对 HDR 全景中的月晕单独压低亮度，在照片记录的方位绘制月面。月光强度与篝火亮度分开控制。

远山依据局部高差加强山脊和沟谷，再按坡度与朝向分布裸岩和雪。

整个可行走区域及边界外 6 米内的树木都生成贴合地形的根系。粗根从树干基部向外分叉，顺坡没入土中，幼树周围的土层隆起更低。更远处的松树用两圈顶点表现树干基部的外扩和起伏。[林缘树根同机位对比，左为修复前，右为修复后](previews/outer-roots-comparison.jpg)

创建地形时，程序沿八个方向采样山脊高度，估算沟谷里能接收到的天光。林下的天光和落针覆盖量取决于周围树冠的大小及重叠程度。两项结果存入地形顶点，树影仍随风和太阳方向更新。近处的碎石、细枝和石圈额外使用屏幕空间接触阴影。

[火焰近景对比](previews/flame-detail-comparison.jpg)里可以看到暖白的内焰、深橙的外焰和柴缝间的火苗。调整大小时，木柴表面的起燃位置保持固定，火舌的高度、宽度和上方的烟柱随火势变化。木柴按纹理方向开裂，朝向火心的裂缝更亮。拖动天气滑杆到暴雨时，裂缝的亮度随火势衰减，炭层和灰烬留在表面。

五张实拍 HDR 天空负责白天、夕阳、日落余晖、夜晚与阴雨的渐变。夕阳随太阳下降，太阳低于地平线时直射光消退，再由蓝紫色的余晖照亮山谷。漫反射辐照度和按 GGX 粗糙度预过滤的反射跟随天空过渡。可运行 `python tools/bake_sky_reflections.py assets` 重新生成反射层。场景使用 4× MSAA、两级方向光阴影、环境遮蔽、接触阴影和 AgX 映射。太阳或月亮的方向变化时更新两级阴影。近处树木随风摆动时重绘树影，并复用近处地形和其他物体的阴影缓存。 [环境反射的分离积分](https://cdn2.unrealengine.com/Resources/files/2013SiggraphPresentationsNotes-26915738.pdf) · [湿材质的受光](https://graphics.stanford.edu/~henrik/papers/egwr99/)

白天的云影从 HDR 全景的云区估算，按单层云高投影到山谷。地表、山雾和木烟以同一张遮光图计算直射日光，云影随场景转为夕阳或阴雨逐渐淡出。 [云对地表和大气的投影](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-cloud-component-in-unreal-engine)

默认篝火流式解码相邻的两个预计算体积帧，分别使用烟雾与火焰通道。GPU 从当前发光场提取火光颜色和位置。林缘六株成年冷杉使用三套立体树干和主枝模型。部分针叶保留为立体几何，小片摄影枝簇沿原树冠的针叶分布填充其余密度。树干与主枝共享弯曲，外侧细枝有独立摆动，树根固定在地面。 [主干与枝叶风动参考](https://developer.nvidia.com/gpugems/gpugems3/part-i-geometry/chapter-6-gpu-generated-procedural-wind-animations-trees)

草地的植被密度和地面的泥土、草皮分布共享同一张覆盖图。近景的细叶草丛间散布箭叶香根菊。花头有弯曲的黄色舌状花、密集的管状小花与绿色总苞，箭形叶片从根部向两侧展开。整株随同一阵风弯摆。 [大提顿原生草种](https://home.nps.gov/grte/learn/nature/grasses.htm) · [箭叶香根菊的形态记录](https://oregonflora.org/taxa/index.php?taxon=3231)

远山的高程和地表图层采用相同的地理裁切。山脊与沟谷使用更密的网格，裸岩、植被与残雪的分布由真彩色和近红外航拍估算。山地林斑驱动远处树木的布置，雾量随视线经过的高度变化。可用 `python -B tools/bake_teton.py terrain-source assets --download` 重新获取并生成这两张图层。

前景里的扫描苔岩根据底面和周围土坡确定埋入深度。2K 扫描纹理提供基色、法线、粗糙度和环境遮蔽。可运行 `python -B tools/bake_rocks.py assets --maps diffuse.png normal_gl.png roughness.png ao.png` 重新生成贴图。 [Rock Moss Set 01 原始贴图](https://polyhaven.com/a/rock_moss_set_01)

降雨粒子使用已解析的场景深度遮挡。泥土、岩石和木柴通过俯视高度图确定溅水位置，飞溅水珠按重力下落。三处地形低洼在雨中逐渐积水，涟漪和飞溅共用水面落点。水面反射由半分辨率镜像相机重绘天空和场景几何，随视角和雨滴波纹变化。材质使用近似间接光。 [平面反射](https://dev.epicgames.com/documentation/unreal-engine/planar-reflections?application_version=4.27) · [雨滴在不同材质上的飞溅](https://www.cs.columbia.edu/cg/pdfs/135-splash_egsr07.pdf)

资源随构建复制到 EXE 相邻的 `assets/` 和 `shaders/`。离线素材转换脚本位于 `tools/`。

## 素材

- JangaFX 的 Small Camp Fire 提供火焰与烟雾缓存，采用 CC0。工程在原始 200 帧基础上生成了循环体积。 [JangaFX OpenVDB 动画](https://jangafx.com/software/embergen/download/free-vdb-animations#asset-7)
- 大提顿山脉的高程来自 USGS 3DEP，真彩色和近红外影像来自 USDA NAIP。 [3DEP 高程服务](https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer) · [National Map NAIP 影像服务](https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPImagery/ImageServer)
- 实拍天空均为 Poly Haven CC0 素材。 [白天](https://polyhaven.com/a/kloofendal_48d_partly_cloudy_puresky) · [夕阳](https://polyhaven.com/a/kloppenheim_06_puresky) · [余晖](https://polyhaven.com/a/qwantani_dusk_2_puresky) · [夜晚](https://polyhaven.com/a/qwantani_moonrise_puresky) · [阴天](https://polyhaven.com/a/kloofendal_overcast_puresky)
- 地面、树皮、山岩、枝叶、石圈和苔岩来自 Poly Haven，采用 CC0。 [Forest Floor](https://polyhaven.com/a/forest_floor) · [Aerial Grass Rock](https://polyhaven.com/a/aerial_grass_rock) · [Bark Brown 02](https://polyhaven.com/a/bark_brown_02) · [Rock Face 03](https://polyhaven.com/a/rock_face_03) · [Fir Tree 01](https://polyhaven.com/a/fir_tree_01) · [Stone Fire Pit](https://polyhaven.com/a/stone_fire_pit) · [Rock Moss Set 01](https://polyhaven.com/a/rock_moss_set_01)
- 两株幼杉和成年冷杉取自 Poly Haven 的 CC0 模型。成年冷杉可由 1K glTF 和对应的 `fir_tree_01_twig_alpha_1k.png` 经 `tools/bake_mature_firs.py` 重新生成。 [Fir Sapling](https://polyhaven.com/a/fir_sapling) · [Fir Tree 01](https://polyhaven.com/a/fir_tree_01)

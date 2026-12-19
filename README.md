# Graphics Final · 篝火山谷

[![秋日斜阳从山口照进营地，火星升向橙色树冠](campfire-meadow/previews/showcase.jpg)](campfire-meadow/previews/showcase.jpg)

**[浏览 40 张 4K 实机截图](campfire-meadow/previews/README.md)**　·　[操作与渲染说明](campfire-meadow/README.md)　·　[技术架构](#技术架构)　·　[本地构建](#本地构建)　·　[Windows 构建与下载](https://github.com/graphics666/Graphics_Final/actions/workflows/windows.yml)

篝火山谷是一个用 C++ 和 OpenGL 4.3 实时渲染的山地营地。右上角的四个滑杆分别控制**时间、天气、季节和火焰大小**。可以停在两个刻度之间，也可以按空格暂停动画，单独改变其中一项，观察光影、植被和地表的变化。

## 从熄灭到旺火

这四张图拍自同一个机位，时间固定在秋日黄昏，只改变「火焰大小」。小火从柴缝里冒出，火势增大后，几股火舌在柴堆上方汇合。对照石圈两侧的草地，还能看到火光照亮的范围逐渐扩大。点击图片可查看 4K 原图。

| 熄灭与小火 | 默认与旺火 |
| :---: | :---: |
| [![暮色中没有火光的柴堆和石圈](campfire-meadow/previews/thumbs/hearth-off.webp)](campfire-meadow/previews/4k/hearth-off.webp)<br>**熄灭** · `--fire 0` | [![火舌在柴堆顶端汇合，石圈内侧被照亮](campfire-meadow/previews/thumbs/hearth-normal.webp)](campfire-meadow/previews/4k/hearth-normal.webp)<br>**默认** · `--fire 0.5` |
| [![小股橙色火苗从木柴缝隙间冒出](campfire-meadow/previews/thumbs/hearth-low.webp)](campfire-meadow/previews/4k/hearth-low.webp)<br>**小火** · `--fire 0.24` | [![火舌升过柴堆上方，暖光照到两侧的草地](campfire-meadow/previews/thumbs/hearth-high.webp)](campfire-meadow/previews/4k/hearth-high.webp)<br>**旺火** · `--fire 1` |

滑块圆点保留你的设定，橙色亮条显示实际火势。[同样设为旺火](campfire-meadow/previews/README.md#风雨和降雪)，夏天的暴雨会浇灭篝火，冬天的雪地里仍能看到火苗。也可以直接看[四季火光](campfire-meadow/previews/README.md#四季火光)或[复拍这组画面](campfire-meadow/previews/README.md#火焰大小)。

## 同一座山谷的四季

左列在相同的机位和晴朗日光下拍摄，只改变季节。右列换了时间、天气或机位。点开任一张图可查看 **3840 × 2160** 原图。

| 营地晴天 | 时间与天气的变化 |
| :---: | :---: |
| [![春天，篝火两侧的粉白花树](campfire-meadow/previews/thumbs/spring.webp)](campfire-meadow/previews/4k/spring.webp) <br> **春 · 花开满树** | [![春末阴天，花瓣落在刚长出的绿叶和草丛间](campfire-meadow/previews/thumbs/spring-wind.webp)](campfire-meadow/previews/4k/spring-wind.webp) <br> **阴天 · 风吹落花** |
| [![夏天，林地和草甸转绿](campfire-meadow/previews/thumbs/summer.webp)](campfire-meadow/previews/4k/summer.webp) <br> **夏 · 绿叶成荫** | [![夏天下雨，低机位看水洼里的倒影](campfire-meadow/previews/thumbs/puddle.webp)](campfire-meadow/previews/4k/puddle.webp) <br> **大雨 · 水洼倒影** |
| [![秋天，草坡和树冠转为金色](campfire-meadow/previews/thumbs/autumn.webp)](campfire-meadow/previews/4k/autumn.webp) <br> **秋 · 草坡金黄** | [![斜阳照亮树冠和空中飘落的叶片](campfire-meadow/previews/thumbs/autumn-tree.webp)](campfire-meadow/previews/4k/autumn-tree.webp) <br> **斜阳 · 林间落叶** |
| [![冬天，山谷积雪和火堆边的融雪区](campfire-meadow/previews/thumbs/winter.webp)](campfire-meadow/previews/4k/winter.webp) <br> **冬 · 雪后放晴** | [![满月下的雪地和篝火](campfire-meadow/previews/thumbs/moon.webp)](campfire-meadow/previews/4k/moon.webp) <br> **月夜 · 雪地火光** |

### 林缘的同一棵松树

| 夏季 · 树根沿地面分叉 | 冬季 · 积雪盖住细根 |
| :---: | :---: |
| [![松树基部向外展开，粗根分叉后没入泥土](campfire-meadow/previews/thumbs/roots-summer.webp)](campfire-meadow/previews/4k/roots-summer.webp) | [![相同机位的雪地，树干旁仍露出几段粗根](campfire-meadow/previews/thumbs/roots-winter.webp)](campfire-meadow/previews/4k/roots-winter.webp) |

[林下近景](campfire-meadow/previews/README.md#林下近景)还记录了营地左侧花树下的春末落花与秋日落叶。[完整画廊](campfire-meadow/previews/README.md)列出了每张图的机位与四个滑杆的设置。

## 快速上手

在 [Windows 工作流](https://github.com/graphics666/Graphics_Final/actions/workflows/windows.yml) 中打开一次成功的 `main` 推送或手动构建，在 **Artifacts** 下载 `CampfireMeadow-win64.zip`。解压整个压缩包，运行 `CampfireMeadow.exe`。需要 Windows 10/11 x64 和支持 OpenGL 4.3 的显卡驱动。

- 按住鼠标左键拖动环顾四周，用 **W A S D** 移动，按 **R** 回到营地。
- 按 **1 / 2 / 3 / 4** 切换 1080p、2K、4K 和窗口原生分辨率。默认 2K，切换时窗口和界面保持不变。
- 想看雨夹雪，可以把季节停在秋冬之间，天气拖到接近最右端。再把季节移到冬天，雨滴会逐渐变成雪花。

## 技术架构

篝火山谷从三维场景绘制到最终界面合成都使用 **OpenGL 4.3 Core**。C++17 在 CPU 上构建场景、处理交互并调度绘制，GLFW 管理窗口、OpenGL 上下文和输入。GPU 运行 GLSL 4.30 顶点、片元和计算着色器，负责几何变形、光照和动态效果。面板文字由 Windows GDI 生成字形掩码，再上传为 OpenGL 纹理。

[Python 工具](campfire-meadow/tools/)在离线阶段把地形、模型、天空和火焰数据转换为随程序分发的[场景资源](campfire-meadow/assets/)。使用仓库中的资源构建和运行时无需安装 Python。原始数据来源和许可见[素材说明](campfire-meadow/README.md#素材)。

### 场景与模型

[场景构建器](campfire-meadow/src/landscape.cpp)将程序生成的几何体与导入的模型组合成三角网格。[主程序](campfire-meadow/src/main.cpp)按批次组织顶点和索引，上传到 GPU，并用着色器存储缓冲区（SSBO）保存每棵树的根部位置与高度。

- **山脉与地表**　[地形脚本](campfire-meadow/tools/bake_teton.py)将大提顿山脉的 USGS 高程与 USDA 真彩色、近红外航拍影像对齐。高程决定山体轮廓，航拍数据帮助区分裸岩、植被与残雪。着色器再根据坡度、海拔和季节调整积雪。
- **树干与根系**　程序把树干底部的截面与根系网格接在一起，沿地形三角面铺开粗根和分叉。根系覆盖整个可行走区域，并向四周延伸 6 米。更远的松树用两圈顶点表现树干基部的起伏。地形和植被共用根系分布数据，控制泥土隆起、草叶避让和根旁的积雪厚度。
- **枝叶与花朵**　程序沿阔叶树的枝干生成一圈圈逐渐收细的截面，用三角形连接相邻两圈。三棵花树的每朵花有五片弯曲的花瓣，片元着色器补出花脉与花蕊。成年冷杉结合立体主枝和带透明通道的枝叶贴片，远景森林使用简化几何。
- **岩石与营地**　石圈和苔岩使用扫描模型，木柴、草叶和野花由程序生成。岩石的基色、法线、粗糙度和环境遮蔽贴图分别描述颜色、表面起伏、反光和缝隙明暗。

### 一帧如何渲染

| 阶段 | 主要工作 | 关键代码 |
| --- | --- | --- |
| 1. 更新环境 | 将时间、天气、季节转换成日月方向、风力、雨雪比例、花期和落叶量。根据设定的火焰大小和降水情况计算目标火势。计算着色器更新火焰、火星和雨滴落点。 | [主循环与 `sceneWeather`](campfire-meadow/src/main.cpp) · [雨滴落点](campfire-meadow/shaders/rain_impacts.comp) |
| 2. 阴影与反射 | 按需更新日光和月光的阴影，复用启动时生成的篝火六面深度贴图。水洼可见时，用镜像相机以半分辨率重绘反射区域。 | [阴影深度](campfire-meadow/shaders/depth.frag) · [水面反射](campfire-meadow/shaders/puddle.frag) |
| 3. 场景绘制 | 先预绘制不透明物体的深度，再在 4× MSAA 的 HDR 缓冲区绘制场景。4K 下为近处的岩石、木柴、树皮和叶片增加细节。 | [顶点变换](campfire-meadow/shaders/land.vert) · [材质与光照](campfire-meadow/shaders/land.frag) |
| 4. 大气与动效 | 结合场景深度计算环境遮蔽、山雾和体积火焰，再用实例化绘制批量渲染火星、雨滴、溅水和雪花。 | [大气散射](campfire-meadow/shaders/atmosphere.frag) · [火焰与烟雾](campfire-meadow/shaders/fire.frag) |
| 5. 后处理与界面 | 五级 Bloom 生成光晕，AgX 色调映射将 HDR 画面转换到显示范围。最后按窗口原生像素绘制面板，切换场景分辨率时文字仍然清晰。 | [最终合成](campfire-meadow/shaders/finish.frag) · [控制面板](campfire-meadow/src/weather_hud.cpp) |

### 四季与天气如何联动

**风与树影**　[植被顶点着色器](campfire-meadow/shaders/land.vert)让树干的偏移量随相对高度的平方增大。树根固定，树冠摆幅最大，细枝和叶片还会独立颤动。主视图、日月阴影和水面反射共用这段变形逻辑，树影和倒影会跟着枝叶一起动。

**花开与落叶**　每朵花和每片叶子都有固定的随机阈值。拖动季节滑杆时，花朵分批凋谢，绿叶逐渐展开，入秋后树冠变稀。空中的花瓣与落叶随时间循环飘落，沿途翻转并采样地表高度确定落点。地面的落花和落叶密度由季节控制，因此往回拖动滑杆也能恢复原来的花期。

**雨雪与积水**　天气决定降水强度，季节决定雨雪比例和地面积雪。雨滴通过俯视高度图找到泥土、岩石和木柴表面。落在水洼里的雨滴用同一落点生成飞溅和涟漪，波纹会扰动倒影。入冬后，即使把天气调回晴天，地面仍能保留积雪。

### 篝火的两种计算方式

- **默认模式**　[火焰缓存](campfire-meadow/src/fire_cache.cpp)提供相邻四帧的三维数据。[计算着色器](campfire-meadow/shaders/cached_fire.comp)沿上升气流插值，结合风和当前火势调整烟柱与火舌。[燃烧通路检查](campfire-meadow/shaders/flame_sharpen.comp)从炭床和木柴表面逐层向上推进，让火焰沿着柴缝生长。[火光计算](campfire-meadow/shaders/fire_lights.comp)从发光体积中提取光源位置和能量，照亮石圈与地面。
- **实时流体模式**　启动时加上 `--procedural-fire`。[GPU 流体求解器](campfire-meadow/src/fluid_sim.cpp)在三维网格上计算平流、燃烧、浮力与涡量，再用 Jacobi 迭代求解压力并修正速度场。

两种模式都通过[光线步进（Ray Marching）](campfire-meadow/shaders/fire.frag)绘制火焰。着色器沿相机视线穿过体积，逐步累积火焰发光、烟雾散射与透射率，并用场景深度处理前方岩石和木柴的遮挡。

### 山谷天空与独立体积云实验

山谷的[天空着色器](campfire-meadow/shaders/sky.frag)按时间与天气混合五套 HDR 全景，并从白天的全景估算[云影](campfire-meadow/shaders/cloud_shadow.comp)。仓库中的 [CloudLight](volumetric-clouds/README.md) 是独立运行的体积云实验，使用计算着色器生成三维噪声、云密度和光照场，再沿视线步进计算云体散射与自阴影。两个程序共享 OpenGL 函数加载和着色器管理代码。

## 本地构建

在 Windows 的 x64 Visual Studio 开发者命令提示符中，从仓库根目录运行。需要 CMake 3.24 或以上。

```bat
cmake -S campfire-meadow -B campfire-meadow/build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build campfire-meadow/build
campfire-meadow\build\bin\CampfireMeadow.exe
```

| 项目 | 内容 |
| --- | --- |
| [篝火山谷](campfire-meadow/README.md) | 体积火焰、山地植被、雨雪、水面反射、四季与昼夜变化 |
| [体积云光照实验](volumetric-clouds/README.md) | 独立的云体散射与自阴影实验，也为篝火山谷提供共享的 OpenGL 代码和 GLFW 源码 |

Windows CI 会构建两个项目，并检查篝火山谷可执行文件的 DLL 依赖和便携包。Visual C++ 运行库已静态链接，着色器和素材随包提供。

# Graphics Final · 篝火山谷

[![秋天的山谷，阳光从山口照进营地，红叶和篝火映在一起](campfire-meadow/previews/showcase.jpg)](campfire-meadow/previews/showcase.jpg)

**[浏览 24 张 4K 实机截图](campfire-meadow/previews/README.md)**　·　[操作与渲染说明](campfire-meadow/README.md)　·　[本地构建](#本地构建)　·　[Windows 构建与下载](https://github.com/graphics666/Graphics_Final/actions/workflows/windows.yml)

篝火山谷是一个用 C++ 和 OpenGL 4.3 实时渲染的山地营地。右上角的三个滑杆分别控制**时间、天气、季节**。可以停在两个刻度之间，也可以按空格暂停动画，单独改变其中一项，观察光影、植被和地表的变化。

## 同一座山谷的四季

左列在相同的机位和晴朗日光下拍摄，只改变季节。右列换了时间、天气或机位。点开任一张图可查看 **3840 × 2160** 原图。

| 营地晴天 | 时间与天气的变化 |
| :---: | :---: |
| [![春天，篝火两侧的粉白花树](campfire-meadow/previews/thumbs/spring.webp)](campfire-meadow/previews/4k/spring.webp) <br> **春 · 花开满树** | [![春末阴天，花瓣落在刚长出的绿叶和草丛间](campfire-meadow/previews/thumbs/spring-wind.webp)](campfire-meadow/previews/4k/spring-wind.webp) <br> **阴天 · 风吹落花** |
| [![夏天，林地和草甸转绿](campfire-meadow/previews/thumbs/summer.webp)](campfire-meadow/previews/4k/summer.webp) <br> **夏 · 绿叶成荫** | [![夏天下雨，低机位看水洼里的倒影](campfire-meadow/previews/thumbs/puddle.webp)](campfire-meadow/previews/4k/puddle.webp) <br> **大雨 · 水洼倒影** |
| [![秋天，草坡和树冠转为金色](campfire-meadow/previews/thumbs/autumn.webp)](campfire-meadow/previews/4k/autumn.webp) <br> **秋 · 草坡金黄** | [![斜阳照亮树冠和空中飘落的叶片](campfire-meadow/previews/thumbs/autumn-tree.webp)](campfire-meadow/previews/4k/autumn-tree.webp) <br> **斜阳 · 林间落叶** |
| [![冬天，山谷积雪和火堆边的融雪区](campfire-meadow/previews/thumbs/winter.webp)](campfire-meadow/previews/4k/winter.webp) <br> **冬 · 雪后放晴** | [![满月下的雪地和篝火](campfire-meadow/previews/thumbs/moon.webp)](campfire-meadow/previews/4k/moon.webp) <br> **月夜 · 雪地火光** |

[完整画廊](campfire-meadow/previews/README.md)标出了每张图的机位和三个滑杆的数值，还可以看到树下落花、雨中熄火、秋冬交替的雨夹雪和暮色里的飞雪。

## 快速上手

在 [Windows 工作流](https://github.com/graphics666/Graphics_Final/actions/workflows/windows.yml) 中打开一次成功的 `main` 推送或手动构建，在 **Artifacts** 下载 `CampfireMeadow-win64.zip`。解压整个压缩包，运行 `CampfireMeadow.exe`。需要 Windows 10/11 x64 和支持 OpenGL 4.3 的显卡驱动。

- 按住鼠标左键拖动环顾四周，用 **W A S D** 移动，按 **R** 回到营地。
- 按 **1 / 2 / 3 / 4** 切换 1080p、2K、4K 和窗口原生分辨率。默认 2K，切换时窗口和界面保持不变。
- 想看雨夹雪，可以把季节停在秋冬之间，天气拖到接近最右端。再把季节移到冬天，雨滴会逐渐变成雪花。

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

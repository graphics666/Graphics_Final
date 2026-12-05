# Graphics Final

两个基于 OpenGL 4.3 的实时渲染项目。

- [篝火山谷](campfire-meadow/README.md)是主场景。用两个独立滑杆改变时间和天气，观察夕阳、风动植被、雨水与篝火的变化。
- [体积云光照实验](volumetric-clouds/README.md)可以单独运行，用于观察云体散射和自阴影。篝火项目也从这个目录读取共享的 OpenGL 代码和 GLFW 源码。

[查看篝火山谷的同机位画面对比](campfire-meadow/previews/twilight-lighting-comparison.jpg)

## 构建

在 Windows 的 x64 Visual Studio 开发者命令提示符中，从仓库根目录运行。需要 CMake 3.24 或以上及支持 OpenGL 4.3 的显卡。

```bat
cmake -S campfire-meadow -B campfire-meadow/build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build campfire-meadow/build
campfire-meadow\build\bin\CampfireMeadow.exe
```

体积云的单独构建命令和两个项目的操作说明见各自的文档。

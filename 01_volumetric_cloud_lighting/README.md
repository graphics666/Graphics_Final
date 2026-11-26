# OpenGL 体积云光照实验

这是第一个独立实验，用来先验证总场景里最关键的体积云光照关系。程序只保留天空、星空、月亮和云体，方便观察云层自身的明暗层次。

## 已实现

- OpenGL 4.3 Core Profile 全屏光线步进
- 程序化 3D FBM 噪声构造云团和卷云细节
- 云体包围盒求交
- 沿太阳方向的 Beer–Lambert 体积阴影步进
- Henyey–Greenstein 前向散射与弱后向散射
- 云边缘银边、环境天光、星空和月亮
- 鼠标左键旋转视角，滚轮缩放
- 上下方向键调整云量，左右方向键调整消光密度

## 构建

```powershell
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

如果使用 Visual Studio 生成器，执行对应配置的构建命令即可。

## 运行与截图

```powershell
.\build\bin\VolumetricCloudLighting.exe
.\build\bin\VolumetricCloudLighting.exe --screenshot 120 screenshots\cloud_lighting.png
```

`--screenshot` 会隐藏窗口，等待指定帧数让云层动画稳定后导出 PNG。

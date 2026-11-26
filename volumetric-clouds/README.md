# OpenGL 体积云光照实验

双击 `build/bin/CloudLight.exe` 进入日光场景。按 **2** 切换到月夜，太阳和月亮共用一个可移动的光照方向，便于在同一机位比较云缘、云腹和云隙。实际渲染截图在 [日光](previews/day.png) 和 [月夜](previews/night.png)。

| 操作 | 效果 |
| --- | --- |
| 1 / 2 | 日光 / 月光 |
| 方向键 | 左右调整光源方位，上下调整仰角 |
| 按住鼠标左键拖动 | 转动视角 |
| 空格 | 暂停或恢复云形演变 |
| S | 开关定向光的体积自阴影 |
| Q | 循环切换每条视线 72、132、228 步采样，初始为 132 步 |
| R | 恢复初始机位、光照和画质 |
| F12 / Esc | 保存 PNG 到当前工作目录 / 退出 |

暂停后，按住左方向键一两秒，再按 S 对比。光源位置固定时，能直接看到前方云团怎样遮住后方云团的受光面。

## 渲染实现

`density.comp` 给低层积云设定凝结高度和倾斜的上升区，给高层云带设定受风拉伸的薄层。不同尺度的三维 Worley 和连续值噪声以各自的速度通过这些区域，改变云团内部密度、边缘和空隙。每个密度场为 448 × 160 × 384。`light.comp` 从体素沿太阳或月亮方向积分光学厚度，并沿两个天空方向估计环境光遮挡。改变光源方向时会重新计算光照体积。

`cloud.frag` 对视线与云体包围盒的交段做前向步进，用 Beer–Lambert 透射率累积云内散射和湿润空气中的散射。定向光使用相位函数，慢衰减项近似云内多次散射。星点和程序化月面按视线剩余透射率合成。渲染时对相隔三秒的两组密度与光照场插值，并在视线采样处补上细尺度边缘侵蚀。第三组体积按切片提前生成，供下一个时间段使用。

## 构建和复现

Windows，支持 OpenGL 4.3 的显卡，CMake 3.24 或以上。GLFW 源码压缩包随项目提供。下面的命令在本目录的 x64 Visual Studio 开发者命令提示符中运行。

```bat
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\bin\CloudLight.exe
build\bin\CloudLight.exe --high --capture previews\day.png
build\bin\CloudLight.exe --high --night --capture previews\night.png
build\bin\CloudLight.exe --benchmark
```

`--capture` 从 OpenGL 后缓冲读取图像。`--time 12` 可将初始云场设在第 12 秒，以固定机位复现云形。`--benchmark` 在隐藏窗口关闭垂直同步，预热 10 帧后测量 60 帧平均耗时。可附加 `--high` 或 `--night`。移动程序时，将 EXE 与其旁边的 `shaders` 文件夹放在一起。

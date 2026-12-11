# 课后作业3-2：对 3 通道彩色图像做直方图均衡

**日期：2026 年 12 月 11 日（周五）**

第 11 周课堂练习 2：OpenCV 的 `equalizeHist` 只能处理单通道，要求实现"可以对 3 通道图像做直方图均衡"。

## 任务

`cv::equalizeHist` 的文档就写着输入必须是 8 位单通道，对彩色图直接调用会抛异常（本程序里把这条异常打印出来了，实测报 `_src.type() == CV_8UC1`）。要均衡彩色图，关键是**先决定"在哪条通道上做均衡"**：

| 方案 | 做法 | 问题 |
| --- | --- | --- |
| A | BGR 三通道**各自独立**均衡再合并 | 三个通道分布不同，各自被拉到不同位置 → 偏色 |
| B | 转 HSV，只均衡 V（明度） | 保色好，但饱和度被一起放大 |
| C | 转 YCrCb，只均衡 Y（亮度） | 最接近"只改亮度"，色度几乎不动 |

本次测试图：`images/lena.png`（563 × 564），即 2-3 摆正后的那张彩色照片。

> 为什么不用 3-1/3-3 那张暗场景图：那张图要提亮 5 档以上才看得见东西，三个方案的结果全都过曝失真，看不出"偏色"这种细微差别。换一张正常曝光的彩色图，三种方案的差异才明显。

## 目录结构

```
课后作业3-2/
├── CMakeLists.txt
├── src/main.cpp
├── images/lena.png
├── results/
│   ├── equalized_bgr.png       # 方案 A：三通道独立均衡
│   ├── equalized_hsv.png       # 方案 B：HSV 只均衡 V
│   ├── equalized_ycrcb.png     # 方案 C：YCrCb 只均衡 Y
│   ├── compare_grid.png        # 原图 + 三方案 2×2 拼图
│   ├── hist_compare.png        # 上：原图三通道直方图；下：独立均衡后
│   └── self_vs_cv.png          # 自实现 vs cv::equalizeHist 差值图
├── run.bat
├── build/                      # 已忽略
└── .vscode/                    # 已忽略
```

## 算法

1. **自实现单通道均衡**：统计直方图 → 累积分布 CDF → 映射表

   \[
   \mathrm{lut}[i] = \frac{\mathrm{cdf}[i] - \mathrm{cdf}_{\min}}{\text{total} - \mathrm{cdf}_{\min}} \times 255
   \]

   再按表遍历像素（和 OpenCV 的公式一致，所以能对得上）；
2. **方案 A**：`split` → 三个通道各自均衡 → `merge`；
3. **方案 B**：`cvtColor(BGR2HSV)` → 只把 V 通道均衡 → `merge` → 转回 BGR；
4. **方案 C**：`cvtColor(BGR2YCrCb)` → 只均衡 Y → 转回 BGR。

## 运行结果（实测）

自实现与 `cv::equalizeHist` 在灰度图上的**最大差异 = 0**（完全一致）。

| 方案 | B 均值 | G 均值 | R 均值 | 平均饱和度 | Lab 色度 (a,b) | Δab |
| --- | --- | --- | --- | --- | --- | --- |
| 原图 | 115 | 109 | 184 | 123.6 | (30.8, 10.5) | 0.0 |
| A 三通道独立均衡 | 129 | 128 | 128 | 78.9 | (1.9, 0.2) | **30.7** |
| B HSV 只均衡 V | 81 | 82 | 128 | 125.8 | (19.1, 9.3) | 11.8 |
| C YCrCb 只均衡 Y | 111 | 106 | 179 | 136.4 | (29.7, 11.5) | **1.5** |

Δab = Lab 色度分量相对原图的偏移量，越大说明颜色被改得越多。

- 方案 A 的 Δab 高达 30.7：画面从暖橙调被拉成偏青的冷调，蓝色羽毛变成亮蓝、肤色发灰——这就是"每个通道各自均衡"的典型偏色；同时饱和度从 123.6 掉到 78.9（颜色被冲淡）；
- 方案 B 保色明显好于 A（Δab 11.8），但 V 拉高的同时 S 原样保留，颜色会显得更艳、噪点也被放大；
- 方案 C 最接近原图色调（Δab 仅 1.5），代价是饱和度略升；
- `hist_compare.png` 直接给出了原因：独立均衡后三条直方图各自变成"均匀但梳齿状"的分布，而且互相对不齐——三通道的相对关系被破坏，自然就偏色了。

结论：**彩色图做直方图均衡，不要逐通道独立做；应该转到亮度和色度分离的空间（HSV 的 V、YCrCb 的 Y、或 Lab 的 L），只在亮度通道上均衡。**

## 编译与运行

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR=D:/OpenCV_5.0.0/opencv/build
cmake --build build --config Release

build\Release\hist_equalize.exe images/lena.png --out results
build\Release\hist_equalize.exe images/dark_scene.jpg --out results --headless
```

## 遇到的坑

- **`cv::equalizeHist` 对三通道会直接抛异常**，不是"结果不对"而是"根本不执行"：`_src.type() == CV_8UC1`。所以"实现 3 通道均衡"必须先拆通道或换色彩空间；
- **自己写的均衡和 OpenCV 差 1**：一开始用 `static_cast<int>` 截断，OpenCV 用的是 `saturate_cast`（四舍五入），改成 `cvRound` 后差异归 0；
- **用"通道均值极差"衡量偏色是错的**：独立均衡会把每个通道都拉到均值 ≈128，极差反而最小（1.7），看上去"最不偏色"，但画面明显发青。改用 Lab 的 (a,b) 色度偏移 Δab 才符合肉眼判断；
- **白底照片的白色背景会主导直方图**：2-3 原图四角是旋转留下的白三角，255 处一根极高的柱子把其余分布压扁，所以直方图用对数纵轴画；这也是选择"已摆正、已裁边"的 straightened.png 作输入的原因之一。
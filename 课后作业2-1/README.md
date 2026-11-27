# 课后作业2-1：检测金属件最外侧两条长直线边缘

**日期：2026 年 11 月 27 日（周五）**

同一次课的第 4 个练习（老师练习 3）：对金属件图片做边缘检测，并把最外面两条很长的直线边缘找出来。

## 任务

输入一张金属件图片，输出边缘图，并在原图上用两条直线标出零件的**最外侧两条长边**——
就是老师截图里那两条沿零件长边方向的黄色直线。

本次题目图片：`images/part.png`（108 × 48，聊天工具压缩后的小图）。

## 环境

| 项目 | 版本/位置 |
| --- | --- |
| 系统 | Windows 10/11 x64 |
| 编译器 | Visual Studio 2022（MSVC，x64） |
| OpenCV | 5.0.0（`D:\OpenCV_5.0.0\opencv\build`，vc16 库） |
| 构建 | CMake 3.29.5 |
| 编辑器 | VS Code |

## 目录结构

```
课后作业2-1/
├── CMakeLists.txt            # 工程定义（链接 OpenCV、复制 dll）
├── src/main.cpp              # 边缘检测 + 长直线筛选
├── images/part.png           # 题目输入图
├── results/                  # 输出：
│   ├── edges.png             # Canny 边缘图
│   ├── long_lines.png        # 原图 + 两条黄色长边
│   └── long_lines_4x.png     # 同上，放大 4 倍便于查看
├── run.bat                   # 双击运行（已编译后）
├── build/                    # CMake 生成目录（已忽略，不入库）
└── .vscode/                  # 本机 VS Code 配置（已忽略，不入库）
```

## 算法流程

1. **灰度 + 高斯平滑**：`cvtColor` → `GaussianBlur(3×3)`，压掉金属表面的纹理噪点；
2. **Canny 边缘检测**：阈值 50 / 150，得到细边缘（存 `results/edges.png`）；
3. **HoughLinesP 概率霍夫**：阈值 20、最短线段 `0.45 × 图宽 = 48 px`、最大间隔 6 px，
   只保留足够长的线段；
4. **按角度聚类**：把线段按倾角分类（容差 5°），两条长边因为互相平行会落进同一族；
   取"线段总长度最大"的那一族，就是零件长边所在的平行族；
5. **法向投影取最外两条**：用族内倾角中位数构造法向量，把每条线段中点投影到法向上得到偏移量 `rho`，
   `rho` 最小和最大的两条就是最外侧的两条长边；
6. **标注输出**：原图上画两条黄色直线，并打印端点、长度、倾角和两条边的间距。

## 关键代码

```cpp
// 只保留足够长的线段
cv::HoughLinesP(edges, rawLines, 1.0, CV_PI / 180.0, opt.houghThresh, minLen, opt.maxGap);

// 族内法向投影：rho 最小/最大就是最外侧两条
cv::Point2d normal(-std::sin(rad), std::cos(rad));
segs[idx].rho = normal.dot((segs[idx].a + segs[idx].b) * 0.5);
```

## 运行结果

| 项目 | 上边 | 下边 |
| --- | --- | --- |
| 端点 | (12, 3) → (102, 13) | (8, 34) → (101, 45) |
| 长度 | 90 px | 93 px |
| 倾角 | 6.3° | 6.7° |
| 两长边间距 | 31.6 px | |

两条边几乎平行（倾角差 0.4°），一上一下正好夹住零件本体，与老师"练习3"的标注一致。

> 原图只有 108 × 48，直接看结果非常小，所以额外存了一张放大 4 倍的 `long_lines_4x.png` 便于对照；
> 控制台打印的坐标仍是原图尺度。

## 编译与运行

命令行（当前目录为 `课后作业2-1`）：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR=D:/OpenCV_5.0.0/opencv/build
cmake --build build --config Release

# 带窗口（边缘图 + 标注图，按任意键退出）
build\Release\edge_long_lines.exe images/part.png --out results

# 无窗口，打印每条候选线段的倾角/长度/偏移
build\Release\edge_long_lines.exe images/part.png --out results --headless --debug
```

可调参数：`--canny-low`、`--canny-high`、`--hough-thresh`、`--min-len-ratio`、`--max-gap`、`--angle-tol`、`--upscale`。

## 遇到的坑

- **OpenCV 5.0 头文件位置变了**：轮廓/几何函数在 `opencv2/geometry/2d.hpp`，不额外包含会报 C3861；
- **短线段太多**：最短长度阈值按"图宽比例"而不是固定像素给，换分辨率也能用；
- **角度聚类容差**：容差太小同一长边会被拆成两族，太大会把矩形槽的边也并进来，5° 比较合适；
- **控制台中文乱码**：`main()` 开头 `SetConsoleOutputCP(CP_UTF8)`，且在 `windows.h` 前定义 `NOMINMAX`。

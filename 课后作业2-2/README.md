# 课后作业2-2：在 2-1 基础上把内部边缘也检测出来

**日期：2026 年 11 月 27 日（周五）**

同一次课的第 5 个练习（老师练习 4）：还是那张金属件图片，这次不只找外两条长边，内部的边缘（长条槽、两个小孔、端部圆弧）也要一起勾出来。

## 任务

输入同一张金属件图片，输出边缘图，并在原图上把**所有边缘**标出来——外轮廓、内部矩形槽的轮廓、两个小孔的圆周。
对应老师"练习4"截图的效果：整件东西的内部结构都被描出来。

本次题目图片：`images/part.png`（108 × 48，与 2-1 同一张）。

## 与 2-1 的区别

| | 2-1 | 2-2 |
| --- | --- | --- |
| 目标 | 只要最外侧两条长直线 | 所有边缘，含内部槽、孔、圆弧 |
| 手段 | Canny + HoughLinesP + 平行族筛选 | Canny + `findContours(RETR_LIST)` + 更短阈值的 HoughLinesP |
| 输出 | 只剩 2 条线 | 12 条边缘轮廓 + 11 条直线段 |

2-1 是"做减法"（把不是长边的都丢掉），2-2 是"做加法"（把所有边缘都保留下来）。

## 目录结构

```
课后作业2-2/
├── CMakeLists.txt          # 工程定义
├── src/main.cpp            # 边缘轮廓 + 内部直线段
├── images/part.png         # 题目输入图
├── results/                # 输出：
│   ├── edges.png           # Canny 边缘图
│   ├── edges_inner.png     # 原图 + 绿色轮廓 + 黄色直线段
│   └── edges_inner_4x.png  # 同上，放大 4 倍
├── run.bat
├── build/                  # 已忽略，不入库
└── .vscode/                # 已忽略，不入库
```

## 算法流程

1. **灰度 + 3×3 高斯**；
2. **Canny 30 / 90**：阈值比 2-1 低，避免细小的内边缘（小孔圆周）被丢掉；
3. **`findContours(RETR_LIST)`**：把边缘图上每条闭合边缘都提成轮廓并绘制
   —— 外轮廓和内部结构天然都在里面，不需要额外判断"哪条是内部的"；
4. **`HoughLinesP`**：最短线段压到 `0.08 × 图宽 = 8 px`、间隔 4 px，把内部长条槽的四条直边也单独标成黄色；
5. **叠加输出**：绿色细线画所有轮廓，黄色短线画直线段，并统计最大轮廓的外接框。

## 关键代码

```cpp
// 所有边缘都提出来（RETR_LIST 不分层，内部外部都拿到）
cv::findContours(edges, contours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);
cv::drawContours(canvas, contours, -1, cv::Scalar(0, 220, 0), 1, cv::LINE_AA);

// 内部槽的直边：阈值放宽，最短只要求 8 px
cv::HoughLinesP(edges, lines, 1.0, CV_PI / 180.0, 10, minLen, 4.0);
```

## 运行结果

- 边缘轮廓 **12 条**，直线段 **11 条**；
- 最大边缘轮廓（零件外轮廓）外接框：`(3, 3) 103 × 43`，周长 266 px；
- 图中可以看到：外轮廓 + 中间矩形槽一圈 + 两个小孔各自的圆周，全部被勾出，
  槽的上下左右四条直边另有黄色短线加粗标注。

与老师"练习4"的结果对照：同样是"整件零件描边 + 内部结构不遗漏"。

## 编译与运行

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR=D:/OpenCV_5.0.0/opencv/build
cmake --build build --config Release

# 带窗口
build\Release\edge_detail.exe images/part.png --out results

# 无窗口
build\Release\edge_detail.exe images/part.png --out results --headless
```

可调参数：`--canny-low`、`--canny-high`、`--hough-thresh`、`--min-len-ratio`、`--max-gap`、`--upscale`。

## 遇到的坑

- **Canny 阈值**：按 2-1 的 50/150，小孔圆周会被漏掉一圈，降到 30/90 才完整；
- **`RETR_LIST` 会重复描边**：同一条边缘的两侧各产生一条轮廓，视觉上是双线，但这不是"重复计数"，
  只是 `findContours` 的特性；画细线（1 px）就不会糊成一片；
- **原图只有 108 × 48**：所以同样额外输出 4 倍放大图 `edges_inner_4x.png`，坐标以原图为准；
- **OpenCV 5.0 头文件位置变了**：几何/轮廓函数要 `#include <opencv2/geometry/2d.hpp>`。

# 课后作业2-3：把白底上倾斜的照片旋转摆正

**日期：2026 年 11 月 27 日（周五）**

同一次课的第 6 个练习（老师练习 5，简单那道）：一张照片斜放在白底上，把它旋正。

## 任务

输入一张白底上倾斜摆放的照片，输出摆正后的照片。因为背景是纯白，主体（照片）与背景灰度差别很大，这道题属于"简单"。

本次题目图片：`images/photo.png`（628 × 628），**实测倾斜 8.8°，摆正后 563 × 564**。

## 目录结构

```
课后作业2-3/
├── CMakeLists.txt          # 工程定义
├── src/main.cpp            # 阈值分割 + 连通域 + 最小外接矩形 + 旋转裁剪
├── images/photo.png        # 题目输入图
├── results/                # 输出：
│   ├── straightened.png    # 摆正后的照片
│   ├── compare.png         # 左原图 / 右摆正
│   └── mask.png            # 前景掩膜（照片区域）
├── run.bat
├── build/                  # 已忽略，不入库
└── .vscode/                # 已忽略，不入库
```

## 算法流程

1. **灰度 + 固定阈值 240**：灰度 < 240 视为前景（非白即主体），3×3 开运算去掉零星噪点；
2. **连通域分析**：`connectedComponentsWithStats`，优先取"面积最大且不贴图像边框"的区域
   —— 题目图最上面一行带一条截图灰边（灰度 128），贴边过滤可以把它排除；
   如果所有区域都贴边（本次照片本身就几乎占满画面），自动退回"最大面积"方案；
3. **最小外接矩形定倾角**：对该区域外轮廓求 `minAreaRect`，用矩形的**长边方向**得到摆正角
   （长边摆水平 / 摆竖直两个候选里取旋转量最小的，因为题目只是略微倾斜）；
4. **扩画布再旋转**：画布先扩到对角线尺寸，再 `warpAffine` 旋转，避免旋转后四角被切掉；
5. **按旋转后掩膜裁剪**：用旋转后的掩膜外接框裁掉多余白边，输出摆正结果。

## 关键代码

```cpp
// 长边方向 -> 摆正角
cv::RotatedRect rr = cv::minAreaRect(contour);
double angle = deskewAngle(contour, rr);

// 先扩画布（对角线尺寸），再旋转
int side = static_cast<int>(std::ceil(std::hypot(src.cols, src.rows))) + 8;
cv::Mat M = cv::getRotationMatrix2D(cv::Point2f(side / 2.0f, side / 2.0f), angle, 1.0);
cv::warpAffine(canvas, rotated, M, cv::Size(side, side),
               cv::INTER_CUBIC, cv::BORDER_CONSTANT, cv::Scalar(255, 255, 255));
```

`deskewAngle` 里的约定：`getRotationMatrix2D` 旋转 `angle` 度后，方向角 φ 变为 φ - angle，
所以 `angle` 直接取长边的 φ（或 φ - 90），就能把长边摆到与坐标轴平行。

## 运行结果

- 前景占比 75.8%，选中区域外接框几乎覆盖全图（照片本身占满画面）；
- 最小外接矩形 **551.2 × 549.4**，需旋转 **8.8°**；
- 摆正后尺寸 **563 × 564**（接近正方形，与照片本身比例一致）；
- 摆正后照片的四条边均为水平/竖直，四角留下的是旋转产生的白色三角（原图背景就是白，视觉上无缝）。

## 编译与运行

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR=D:/OpenCV_5.0.0/opencv/build
cmake --build build --config Release

build\Release\deskew_white.exe images/photo.png --out results
build\Release\deskew_white.exe images/photo.png --out results --headless --debug
```

可调参数：`--thresh`（白背景判定阈值，默认 240）、`--margin`（裁剪边距）。

## 遇到的坑

（这几个坑都是实际调试中踩出来的，记下来免得下次再犯）

- **形态学默认边框值会让掩膜变成全白**：`morphologyEx` 默认 `borderValue` 是"魔术值"，
  dilate/erode 在边界上的处理会让细边界连成环，结果最大轮廓变成整幅图（面积 627²）。
  解决：显式传 `cv::BORDER_CONSTANT, cv::Scalar(0)`；
- **题目图最上一行是截图灰边（灰度 128）**：和主体连起来后外接框会撑满全图、倾角算成 0°。
  解决：连通域里优先选"不贴边框"的区域，并保留"全部贴边则退回最大面积"的兜底；
- **先旋转后裁剪会切边**：直接在原尺寸画布上旋转，四角会被裁掉，必须先扩画布到对角线尺寸；
- **PCA 求倾角不够稳**：轮廓上几个不均匀分布的点就能把二阶矩主轴带偏（实测算出 20.8°，
  真值是 8.8°），改用最小外接矩形的边方向既准又快；
- **OpenCV 5.0 头文件位置变了**：`minAreaRect` / `findContours` 需要 `opencv2/geometry/2d.hpp`。

# 课后作业3-1：实现 gamma 矫正（逐像素法 / 查表法）

**日期：2026 年 12 月 11 日（周五）**

第 11 周课堂练习 1：实现 gamma 矫正，老师给了两种写法——遍历像素现算，和建 256 项 LUT 查表。

## 任务

把输入图像按 \(I_{out} = 255 \cdot (I_{in}/255)^{\gamma}\) 做逐像素映射，要求：

1. **逐像素法**：每个像素、每个通道都算一次 `pow`；
2. **查表法**：先建 `size == 256` 的 `Lut`，把 \([0,255]\) 每个输入值算好；遍历像素时以像素值作下标直接读表。

两种写法的映射函数必须一致，所以结果应当**逐位相同**，差别只在速度。

本次题目图片：`images/dark_scene.jpg`（1281 × 720），原图平均亮度只有 **15.9**，大量像素挤在低灰度区，gamma 的效果一眼看得出来。

> 说明：老师这一周只给练习 3 配了图，练习 1 / 2 没指定图片，所以 3-1 与 3-3 统一用这张暗场景图做测试图。

## 目录结构

```
课后作业3-1/
├── CMakeLists.txt              # 工程定义
├── src/main.cpp                # 两种 gamma 实现 + 验证 + 可视化
├── images/dark_scene.jpg       # 题目输入图
├── results/
│   ├── gamma_0.30.png          # 提亮（gamma<1）
│   ├── gamma_0.50.png
│   ├── gamma_1.00.png          # 原样输出（对照）
│   ├── gamma_2.20.png          # 压暗（gamma>1）
│   ├── gamma_grid.png          # 4 档拼图（带均值标注）
│   ├── lut_curve.png           # LUT 曲线：横轴输入灰度，纵轴输出灰度
│   ├── pixel_vs_lut_diff.png   # 两种实现的差值图（放大 20 倍，全黑 = 完全一致）
│   └── hist_compare.png        # 原图 / gamma 0.30 的灰度直方图（对数纵轴）
├── run.bat
├── build/                      # 已忽略，不入库
└── .vscode/                    # 已忽略，不入库
```

## 算法

```cpp
// ① 逐像素法
for (int x = 0; x < cols * 3; ++x) {
    double v = s[x] / 255.0;                       // 1. 归一化
    double o = std::pow(v, gamma);                 // 2. 幂运算
    d[x] = cv::saturate_cast<uchar>(o * 255.0);    // 3. 反归一化（四舍五入 + 截断）
}

// ② 查表法：同一套映射只算 256 次
for (int i = 0; i < 256; ++i)
    lut[i] = cv::saturate_cast<uchar>(std::pow(i / 255.0, gamma) * 255.0);
// 遍历时
d[x] = lut[s[x]];
```

两处都用 `cv::saturate_cast<uchar>`（内部 `cvRound` + 截断），取整规则一致，所以结果能逐位相同。
如果一边用 `static_cast<int>` 截断、一边用四舍五入，就会出现 ±1 的差异——这一点在 3-2 里真踩到了。

## 运行结果（实测）

| gamma | 输出平均亮度 | 逐像素 vs 查表最大差异 |
| --- | --- | --- |
| 0.30 | 79.6 | 0 |
| 0.50 | 43.1 | 0 |
| 1.00 | 15.9 | 0 |
| 2.20 | 8.7 | 0 |

- 两种实现**最大像素差 = 0**，差值图 `pixel_vs_lut_diff.png` 全黑；
- 耗时（1281×720，Release，各跑 3 次取最好）：逐像素法 **68.1 ms**，查表法 **1.5 ms**，**快 44.8 倍**；
- gamma < 1 提亮、> 1 压暗，`lut_curve.png` 里四条曲线关于 y = x 各自弯曲，方向一目了然；
- `hist_compare.png` 用对数纵轴，能看到 gamma 0.30 把暗区拉长后出现的**量化空洞**（直方图呈梳齿状）——这是 8 位 gamma 拉伸的固有代价，扩宽了低灰度的间距但补不出新信息。

## 编译与运行

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DOpenCV_DIR=D:/OpenCV_5.0.0/opencv/build
cmake --build build --config Release

build\Release\gamma_correct.exe images/dark_scene.jpg --out results
build\Release\gamma_correct.exe images/dark_scene.jpg --out results --headless --gamma 0.45
```

可调参数：`--gamma`（默认 0.30）、`--out`、`--headless`、`--debug`。

## 遇到的坑

- **取整方式不一致会破坏"两种方法结果相同"这个结论**：`static_cast<int>` 是截断，`saturate_cast<uchar>(double)` 是四舍五入，混用就会出现 ±1 差。两边统一用 `saturate_cast` 才得到严格 0；
- **差值图必须放大再显示**：差 0 时是全黑，差 1 时肉眼几乎看不出，所以把差值乘 20 再画，并在图上直接写出 max diff 数值；
- **线性纵轴的直方图没法看**：原图有海量像素堆在灰度 0 附近，线性轴下其余部分被压成一条线，换对数轴才看得清梳齿状空洞；
- **耗时要在 Release 下测**：Debug 下 `pow` 的调用开销被放大，两种方法的倍数关系不可信。
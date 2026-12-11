// 课后作业 3-1 —— 实现 gamma 矫正（OpenCV C++）
//
// 题目（第 11 周 练习 1）：实现 gamma 矫正，要求给出两种写法
//   ① 逐像素法：遍历所有像素，归一化到 [0,1] -> pow -> *255
//   ② 查表法：先建 size==256 的 LUT，下标归一化后算出 Lut[i]，遍历像素时直接查表
//
// 两种写法的映射函数完全一样，所以结果必须逐位相同；差别只在速度
// （逐像素法每个像素都要算一次 pow，查表法只算 256 次）。
//
// 输入图：images/dark_scene.jpg（本周 PPT 里的暗场景图，1281x720）
//   老师只给练习 3 配了图，练习 1/2 没指定图片，这里统一用它做测试图：
//   画面整体偏暗、大量像素挤在低灰度区，gamma 的效果一眼能看出来。
//
// 输出：
//   results/gamma_<g>.png          各个 gamma 的结果
//   results/gamma_grid.png         4 个 gamma 的拼图（2x2，带标注）
//   results/lut_curve.png          LUT 曲线（横轴输入灰度，纵轴输出灰度）
//   results/pixel_vs_lut_diff.png  逐像素法 vs 查表法 的差值图（放大 20 倍显示）
//   results/hist_compare.png       原图与 gamma 0.30 的灰度直方图对比

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <opencv2/opencv.hpp>
#include <opencv2/geometry/2d.hpp>
#include <opencv2/imgproc.hpp>

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Options {
    std::string input = "images/dark_scene.jpg";
    std::string outDir = "results";
    double gamma = 0.30;          // 默认给一个"提亮"的值
    bool headless = false;
    bool debug = false;
};

cv::Mat readImage(const std::string& path, int flags = cv::IMREAD_COLOR) {
    std::ifstream in(fs::path(path), std::ios::binary);
    if (!in) return {};
    std::vector<uchar> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (buf.empty()) return {};
    return cv::imdecode(buf, flags);
}

bool writeImage(const std::string& path, const cv::Mat& img) {
    std::vector<uchar> buf;
    std::vector<int> params{cv::IMWRITE_PNG_COMPRESSION, 3};
    if (!cv::imencode(".png", img, buf, params)) return false;
    std::ofstream out(fs::path(path), std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    return out.good();
}

// ---------- 两种 gamma 实现 ----------

// ① 逐像素法：每个像素、每个通道现算 pow
cv::Mat gammaPixelwise(const cv::Mat& src, double gamma) {
    cv::Mat dst(src.size(), src.type());
    for (int y = 0; y < src.rows; ++y) {
        const uchar* s = src.ptr<uchar>(y);
        uchar* d = dst.ptr<uchar>(y);
        const int n = src.cols * src.channels();
        for (int x = 0; x < n; ++x) {
            const double v = s[x] / 255.0;                        // 1. 归一化到 [0,1]
            const double o = std::pow(v, gamma);                   // 2. 幂运算
            d[x] = cv::saturate_cast<uchar>(o * 255.0);            // 3. 反归一化（四舍五入 + 截断）
        }
    }
    return dst;
}

// ② 查表法：256 项 LUT，只算 256 次 pow
std::array<uchar, 256> buildLut(double gamma) {
    std::array<uchar, 256> lut{};
    for (int i = 0; i < 256; ++i) {
        const double v = i / 255.0;
        const double o = std::pow(v, gamma);
        lut[i] = cv::saturate_cast<uchar>(o * 255.0);   // 与逐像素法同一套取整规则
    }
    return lut;
}

cv::Mat gammaLookup(const cv::Mat& src, const std::array<uchar, 256>& lut) {
    cv::Mat dst(src.size(), src.type());
    for (int y = 0; y < src.rows; ++y) {
        const uchar* s = src.ptr<uchar>(y);
        uchar* d = dst.ptr<uchar>(y);
        const int n = src.cols * src.channels();
        for (int x = 0; x < n; ++x) d[x] = lut[s[x]];   // 像素值当下标，直接读表
    }
    return dst;
}

// ---------- 可视化辅助 ----------

std::string fmt(double v, int prec = 2) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(prec) << v;
    return os.str();
}

// 把若干张图按 cols 列拼成一张，每张缩放到 cellW 宽，上方留 26px 写标注
cv::Mat makeGrid(const std::vector<std::pair<std::string, cv::Mat>>& items, int cols, int cellW) {
    if (items.empty()) return {};
    const int n = static_cast<int>(items.size());
    const int rows = (n + cols - 1) / cols;
    const int labelH = 26, pad = 6;

    std::vector<cv::Mat> scaled;
    scaled.reserve(n);
    int cellH = 0;
    for (const auto& it : items) {
        if (it.second.empty()) { scaled.push_back({}); continue; }
        const double k = static_cast<double>(cellW) / it.second.cols;
        cv::Mat s;
        cv::resize(it.second, s, cv::Size(), k, k, cv::INTER_AREA);
        cellH = std::max(cellH, s.rows);
        scaled.push_back(s);
    }

    cv::Mat canvas(rows * (cellH + labelH + pad) + pad, cols * (cellW + pad) + pad, CV_8UC3,
                   cv::Scalar(245, 245, 245));
    for (int i = 0; i < n; ++i) {
        const int r = i / cols, c = i % cols;
        const int x0 = pad + c * (cellW + pad);
        const int y0 = pad + r * (cellH + labelH + pad);
        cv::putText(canvas, items[i].first, cv::Point(x0 + 2, y0 + 18), cv::FONT_HERSHEY_SIMPLEX,
                    0.55, cv::Scalar(30, 30, 30), 1, cv::LINE_AA);
        if (!scaled[i].empty()) {
            scaled[i].copyTo(canvas(cv::Rect(x0, y0 + labelH, scaled[i].cols, scaled[i].rows)));
        }
    }
    return canvas;
}

// 画 LUT 曲线：横轴输入灰度 0..255，纵轴输出灰度 0..255
cv::Mat drawLutCurves(const std::vector<double>& gammas) {
    const int W = 420, H = 420, m = 60;
    cv::Mat canvas(H, W, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::rectangle(canvas, cv::Rect(m, m, W - 2 * m, H - 2 * m), cv::Scalar(60, 60, 60), 1);
    auto toPx = [&](int in, int out) {
        const double x = m + in / 255.0 * (W - 2 * m);
        const double y = (H - m) - out / 255.0 * (H - 2 * m);
        return cv::Point(cvRound(x), cvRound(y));
    };
    for (int t = 0; t <= 255; t += 51) {   // 网格
        cv::line(canvas, toPx(t, 0), toPx(t, 255), cv::Scalar(230, 230, 230), 1);
        cv::line(canvas, toPx(0, t), toPx(255, t), cv::Scalar(230, 230, 230), 1);
    }
    cv::line(canvas, toPx(0, 0), toPx(255, 255), cv::Scalar(190, 190, 190), 1, cv::LINE_AA);  // y=x 参考线

    const cv::Scalar colors[] = {cv::Scalar(0, 0, 230), cv::Scalar(0, 150, 0), cv::Scalar(230, 130, 0),
                                 cv::Scalar(160, 0, 160)};
    for (size_t g = 0; g < gammas.size(); ++g) {
        const auto lut = buildLut(gammas[g]);
        for (int i = 0; i < 255; ++i) {
            cv::line(canvas, toPx(i, lut[i]), toPx(i + 1, lut[i + 1]), colors[g % 4], 2, cv::LINE_AA);
        }
        cv::putText(canvas, "gamma=" + fmt(gammas[g]),
                    cv::Point(W - 148, H - m - 86 + 22 * static_cast<int>(g)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.55, colors[g % 4], 1, cv::LINE_AA);
    }
    cv::putText(canvas, "in 0..255", cv::Point(m, H - 22), cv::FONT_HERSHEY_SIMPLEX, 0.5,
                cv::Scalar(70, 70, 70), 1, cv::LINE_AA);
    cv::putText(canvas, "out 0..255", cv::Point(4, m - 14), cv::FONT_HERSHEY_SIMPLEX, 0.5,
                cv::Scalar(70, 70, 70), 1, cv::LINE_AA);
    return canvas;
}

// 画灰度直方图（两种颜色叠在一起对比）
cv::Mat drawHistCompare(const cv::Mat& a, const cv::Mat& b) {
    auto hist = [](const cv::Mat& img) {
        cv::Mat gray;
        if (img.channels() == 3) cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);
        else gray = img;
        std::array<double, 256> h{};
        for (int y = 0; y < gray.rows; ++y) {
            const uchar* p = gray.ptr<uchar>(y);
            for (int x = 0; x < gray.cols; ++x) h[p[x]] += 1.0;
        }
        return h;
    };
    const auto ha = hist(a), hb = hist(b);
    double mx = 1.0;
    for (int i = 0; i < 256; ++i) mx = std::max({mx, ha[i], hb[i]});

    const int W = 600, H = 340, m = 40;
    cv::Mat canvas(H, W, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::rectangle(canvas, cv::Rect(m, 20, W - 2 * m, H - m - 30), cv::Scalar(60, 60, 60), 1);
    auto xpx = [&](int i) { return m + i * (W - 2 * m) / 255; };
    // 用对数纵轴：原图有大量像素堆在灰度 0 附近，线性轴会把其余部分压成一条线
    const double lg = std::log1p(mx);
    auto ypx = [&](double v) {
        return (H - 30) - static_cast<int>(std::log1p(v) / lg * (H - m - 40));
    };
    for (int i = 0; i < 255; ++i) {
        cv::line(canvas, cv::Point(xpx(i), ypx(ha[i])), cv::Point(xpx(i + 1), ypx(ha[i + 1])),
                 cv::Scalar(140, 140, 140), 1);
        cv::line(canvas, cv::Point(xpx(i), ypx(hb[i])), cv::Point(xpx(i + 1), ypx(hb[i + 1])),
                 cv::Scalar(0, 90, 220), 1);
    }
    cv::putText(canvas, "gray (input)", cv::Point(m + 6, 40), cv::FONT_HERSHEY_SIMPLEX, 0.5,
                cv::Scalar(140, 140, 140), 1, cv::LINE_AA);
    cv::putText(canvas, "gray after gamma (log scale)", cv::Point(m + 6, 62), cv::FONT_HERSHEY_SIMPLEX, 0.5,
                cv::Scalar(0, 90, 220), 1, cv::LINE_AA);
    return canvas;
}

double meanOf(const cv::Mat& img) {
    cv::Scalar m = cv::mean(img);
    return (m[0] + m[1] + m[2]) / 3.0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    Options opt;
    std::string inputGiven;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--out" && i + 1 < argc) opt.outDir = argv[++i];
        else if (a == "--gamma" && i + 1 < argc) opt.gamma = std::stod(argv[++i]);
        else if (a == "--headless") opt.headless = true;
        else if (a == "--debug") opt.debug = true;
        else if (a.size() > 2 && a.rfind("--", 0) == 0) { std::cerr << "未知选项: " << a << "\n"; return 2; }
        else inputGiven = a;
    }
    if (!inputGiven.empty()) opt.input = inputGiven;

    cv::Mat src = readImage(opt.input);
    if (src.empty()) { std::cerr << "读图失败: " << opt.input << "\n"; return 1; }
    std::cout << "输入图片: " << opt.input << "  (" << src.cols << " x " << src.rows
              << ", " << src.channels() << " 通道)\n";
    std::cout << "原图平均亮度: " << fmt(meanOf(src), 1) << "\n\n";

    // 一组 gamma：<1 提亮、=1 不变、>1 压暗，正好说明 gamma 的方向
    const std::vector<double> gammas{0.30, 0.50, 1.00, 2.20};

    fs::create_directories(fs::path(opt.outDir));
    std::vector<std::pair<std::string, cv::Mat>> cells;

    std::cout << "gamma   平均亮度   逐像素/查表 最大差异\n";
    std::cout << "----------------------------------------\n";
    for (double g : gammas) {
        const cv::Mat byPixel = gammaPixelwise(src, g);
        const auto lut = buildLut(g);
        const cv::Mat byLut = gammaLookup(src, lut);
        const double maxDiff = cv::norm(byPixel, byLut, cv::NORM_INF);

        const std::string name = "gamma_" + fmt(g);
        writeImage((fs::path(opt.outDir) / (name + ".png")).string(), byPixel);
        cells.emplace_back(name + "  mean=" + fmt(meanOf(byPixel), 1), byPixel);

        std::cout << fmt(g) << "    " << fmt(meanOf(byPixel), 1) << "      " << fmt(maxDiff, 0) << "\n";
    }

    // 逐像素法 vs 查表法：结果完全一致，差值图应该是纯黑
    const cv::Mat a = gammaPixelwise(src, opt.gamma);
    const cv::Mat b = gammaLookup(src, buildLut(opt.gamma));
    cv::Mat diff;
    cv::absdiff(a, b, diff);
    const double dmax = cv::norm(a, b, cv::NORM_INF);
    cv::Mat diffShow;
    diff.convertTo(diffShow, -1, 20.0);        // 放大 20 倍，万一有 1 的差也能看见
    cv::putText(diffShow, "|pixelwise - LUT| x20   max diff = " + fmt(dmax, 0),
                cv::Point(12, 30), cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(0, 255, 0), 2, cv::LINE_AA);

    // 耗时对比（各跑 3 次取平均）
    auto bench = [&](const std::function<cv::Mat()>& fn) {
        double best = 1e9;
        for (int r = 0; r < 3; ++r) {
            const auto t0 = std::chrono::steady_clock::now();
            cv::Mat tmp = fn();
            const auto t1 = std::chrono::steady_clock::now();
            best = std::min(best, std::chrono::duration<double, std::milli>(t1 - t0).count());
            if (tmp.empty()) break;
        }
        return best;
    };
    const double tPixel = bench([&] { return gammaPixelwise(src, opt.gamma); });
    const double tLut = bench([&] { return gammaLookup(src, buildLut(opt.gamma)); });

    std::cout << "\n[对比] gamma=" << fmt(opt.gamma) << " 逐像素法 " << fmt(tPixel, 1) << " ms，查表法 "
              << fmt(tLut, 1) << " ms，加速 " << fmt(tPixel / std::max(tLut, 1e-6), 2) << " 倍\n";
    std::cout << "[验证] 两种实现最大像素差 = " << fmt(dmax, 0) << "（0 表示逐位一致）\n";

    // 拼图与辅助图
    cv::Mat grid = makeGrid(cells, 2, 560);
    cv::Mat curves = drawLutCurves(gammas);
    cv::Mat histCmp = drawHistCompare(src, a);

    writeImage((fs::path(opt.outDir) / "gamma_grid.png").string(), grid);
    writeImage((fs::path(opt.outDir) / "lut_curve.png").string(), curves);
    writeImage((fs::path(opt.outDir) / "pixel_vs_lut_diff.png").string(), diffShow);
    writeImage((fs::path(opt.outDir) / "hist_compare.png").string(), histCmp);

    std::cout << "\n[保存] " << (fs::path(opt.outDir) / "gamma_grid.png").string() << "（4 个 gamma 拼图）\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "lut_curve.png").string() << "（LUT 曲线）\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "pixel_vs_lut_diff.png").string() << "（两种实现差值）\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "hist_compare.png").string() << "（灰度直方图对比）\n";

    if (!opt.headless) {
        cv::imshow("gamma_grid", grid);
        cv::imshow("lut_curve", curves);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}
// 课后作业 3-2 —— 对 3 通道彩色图像做直方图均衡（OpenCV C++）
//
// 题目（第 11 周 练习 2）：OpenCV 的 equalizeHist 只能处理单通道图像，
// 要求实现"可以对 3 通道图像做直方图均衡"。
//
// 做法与对比：
//   ① 自实现单通道 equalizeHist（统计直方图 -> 累积分布 -> 映射表），
//      与 cv::equalizeHist 逐像素对比，验证自己写的和 OpenCV 一致；
//   ② 方案 A：BGR 三个通道**各自独立**均衡再合并
//      —— 这是很多人第一反应的做法，问题是三个通道的灰度分布不同，
//         均衡后三个通道的均值被拉向不同位置，画面会偏色；
//   ③ 方案 B：转到 HSV，只均衡 V（明度）通道，H/S 不动 -> 色调基本不变；
//   ④ 方案 C：转到 YCrCb，只均衡 Y（亮度）通道 -> 同样保色，且更接近"人眼亮度"。
//
// 输出：
//   results/equalized_bgr.png     三通道独立均衡（会偏色）
//   results/equalized_hsv.png     HSV 只均衡 V（推荐）
//   results/equalized_ycrcb.png   YCrCb 只均衡 Y
//   results/compare_grid.png      原图 + 三种方案 拼图
//   results/hist_compare.png      上：原图三通道直方图；下：独立均衡后三通道直方图
//   results/self_vs_cv.png        自实现 vs cv::equalizeHist 的差值图

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <opencv2/opencv.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Options {
    std::string input = "images/lena.png";
    std::string outDir = "results";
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

std::string fmt(double v, int prec = 1) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(prec) << v;
    return os.str();
}

// 自实现单通道直方图均衡：直方图 -> 累积分布(CDF) -> 映射表 -> 查表
// 与 cv::equalizeHist 的公式一致：lut[i] = (cdf[i] - cdf[first]) * 255 / (total - cdf[first])
cv::Mat equalizeGray(const cv::Mat& gray, cv::Mat* lutOut = nullptr) {
    CV_Assert(gray.type() == CV_8UC1);
    std::array<int, 256> hist{};
    for (int y = 0; y < gray.rows; ++y) {
        const uchar* p = gray.ptr<uchar>(y);
        for (int x = 0; x < gray.cols; ++x) ++hist[p[x]];
    }
    const int total = gray.rows * gray.cols;

    int first = 0;
    while (first < 255 && hist[first] == 0) ++first;
    if (hist[first] == total) {                     // 全图一个灰度值，直接原样返回
        cv::Mat flat(gray.size(), CV_8U, cv::Scalar(first));
        if (lutOut) { *lutOut = cv::Mat(1, 256, CV_8U, cv::Scalar(first)); }
        return flat;
    }

    std::array<int, 256> cdf{};
    int acc = 0;
    for (int i = 0; i < 256; ++i) { acc += hist[i]; cdf[i] = acc; }

    const float scale = 255.0f / static_cast<float>(total - hist[first]);
    cv::Mat lut(1, 256, CV_8U);
    for (int i = 0; i < 256; ++i) {
        const int v = cvRound((cdf[i] - cdf[first]) * scale);
        lut.at<uchar>(0, i) = cv::saturate_cast<uchar>(std::max(0, v));
    }

    cv::Mat dst(gray.size(), CV_8U);
    for (int y = 0; y < gray.rows; ++y) {
        const uchar* s = gray.ptr<uchar>(y);
        uchar* d = dst.ptr<uchar>(y);
        for (int x = 0; x < gray.cols; ++x) d[x] = lut.at<uchar>(0, s[x]);
    }
    if (lutOut) *lutOut = lut;
    return dst;
}

// 方案 A：BGR 三个通道各自独立均衡
cv::Mat equalizeBgrIndependent(const cv::Mat& bgr) {
    std::vector<cv::Mat> ch;
    cv::split(bgr, ch);
    for (auto& c : ch) c = equalizeGray(c);
    cv::Mat out;
    cv::merge(ch, out);
    return out;
}

// 方案 B：HSV 只均衡 V
cv::Mat equalizeHsvValue(const cv::Mat& bgr) {
    cv::Mat hsv;
    cv::cvtColor(bgr, hsv, cv::COLOR_BGR2HSV);
    std::vector<cv::Mat> ch;
    cv::split(hsv, ch);
    ch[2] = equalizeGray(ch[2]);
    cv::Mat merged, out;
    cv::merge(ch, merged);
    cv::cvtColor(merged, out, cv::COLOR_HSV2BGR);
    return out;
}

// 方案 C：YCrCb 只均衡 Y
cv::Mat equalizeYcrcbY(const cv::Mat& bgr) {
    cv::Mat ycc;
    cv::cvtColor(bgr, ycc, cv::COLOR_BGR2YCrCb);
    std::vector<cv::Mat> ch;
    cv::split(ycc, ch);
    ch[0] = equalizeGray(ch[0]);
    cv::Mat merged, out;
    cv::merge(ch, merged);
    cv::cvtColor(merged, out, cv::COLOR_YCrCb2BGR);
    return out;
}

// 三通道直方图（画在一张图里，B/G/R 三种颜色）
cv::Mat drawTripleHist(const cv::Mat& bgr, const std::string& title) {
    std::array<std::array<double, 256>, 3> h{};
    std::vector<cv::Mat> ch;
    cv::split(bgr, ch);
    for (int c = 0; c < 3; ++c) {
        for (int y = 0; y < ch[c].rows; ++y) {
            const uchar* p = ch[c].ptr<uchar>(y);
            for (int x = 0; x < ch[c].cols; ++x) h[c][p[x]] += 1.0;
        }
    }
    double mx = 1.0;
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < 256; ++i) mx = std::max(mx, h[c][i]);

    const int W = 620, H = 260, m = 42;
    cv::Mat canvas(H, W, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::rectangle(canvas, cv::Rect(m, 26, W - 2 * m, H - m - 34), cv::Scalar(60, 60, 60), 1);
    const cv::Scalar colors[3] = {cv::Scalar(255, 0, 0), cv::Scalar(0, 160, 0), cv::Scalar(0, 0, 255)};  // B G R
    const char* names[3] = {"B", "G", "R"};
    auto xpx = [&](int i) { return m + i * (W - 2 * m) / 255; };
    // 对数纵轴：白色背景在 255 处有一个极高的柱子，线性轴会把其余部分压成一条线
    const double lg = std::log1p(mx);
    auto ypx = [&](double v) {
        return (H - 34) - static_cast<int>(std::log1p(v) / lg * (H - m - 44));
    };
    for (int c = 0; c < 3; ++c) {
        for (int i = 0; i < 255; ++i) {
            cv::line(canvas, cv::Point(xpx(i), ypx(h[c][i])), cv::Point(xpx(i + 1), ypx(h[c][i + 1])),
                     colors[c], 1, cv::LINE_AA);
        }
        cv::putText(canvas, names[c], cv::Point(m + 8 + 22 * c, 18), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                    colors[c], 2, cv::LINE_AA);
    }
    cv::putText(canvas, title, cv::Point(m + 90, 18), cv::FONT_HERSHEY_SIMPLEX, 0.5,
                cv::Scalar(80, 80, 80), 1, cv::LINE_AA);
    return canvas;
}

// 拼图：每张缩放到 cellW 宽，上方 26px 标注
cv::Mat makeGrid(const std::vector<std::pair<std::string, cv::Mat>>& items, int cols, int cellW) {
    if (items.empty()) return {};
    const int n = static_cast<int>(items.size());
    const int rows = (n + cols - 1) / cols;
    const int labelH = 26, pad = 6;
    std::vector<cv::Mat> scaled;
    int cellH = 0;
    for (const auto& it : items) {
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
        cv::putText(canvas, items[i].first, cv::Point(x0 + 2, y0 + 18), cv::FONT_HERSHEY_SIMPLEX, 0.52,
                    cv::Scalar(30, 30, 30), 1, cv::LINE_AA);
        scaled[i].copyTo(canvas(cv::Rect(x0, y0 + labelH, scaled[i].cols, scaled[i].rows)));
    }
    return canvas;
}

// 色偏指标：平均饱和度 + Lab 色度分量 (a,b) 相对原图的偏移（Δab 越大越偏色）
struct ColorStats {
    double meanB = 0, meanG = 0, meanR = 0;
    double sat = 0;      // HSV 的 S 均值
    double a = 0, b = 0; // Lab 的色度（已减去 128 的偏移）
};

ColorStats colorStats(const cv::Mat& bgr) {
    ColorStats s;
    cv::Scalar m = cv::mean(bgr);
    s.meanB = m[0]; s.meanG = m[1]; s.meanR = m[2];

    cv::Mat hsv, lab;
    cv::cvtColor(bgr, hsv, cv::COLOR_BGR2HSV);
    std::vector<cv::Mat> hch;
    cv::split(hsv, hch);
    s.sat = cv::mean(hch[1])[0];

    cv::cvtColor(bgr, lab, cv::COLOR_BGR2Lab);   // 8U：L,a,b 都在 0..255，a/b 以 128 为中心
    std::vector<cv::Mat> lch;
    cv::split(lab, lch);
    s.a = cv::mean(lch[1])[0] - 128.0;
    s.b = cv::mean(lch[2])[0] - 128.0;
    return s;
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
        else if (a == "--headless") opt.headless = true;
        else if (a == "--debug") opt.debug = true;
        else if (a.size() > 2 && a.rfind("--", 0) == 0) { std::cerr << "未知选项: " << a << "\n"; return 2; }
        else inputGiven = a;
    }
    if (!inputGiven.empty()) opt.input = inputGiven;

    cv::Mat src = readImage(opt.input);
    if (src.empty()) { std::cerr << "读图失败: " << opt.input << "\n"; return 1; }
    std::cout << "输入图片: " << opt.input << "  (" << src.cols << " x " << src.rows << ")\n";

    // 0) 先确认"OpenCV 原函数只能吃单通道"
    cv::Mat gray0;
    cv::cvtColor(src, gray0, cv::COLOR_BGR2GRAY);
    cv::Mat cvEq;
    cv::equalizeHist(gray0, cvEq);                 // 单通道：正常
    std::string threeChError = "no throw";
    try {
        cv::Mat bad;
        cv::equalizeHist(src, bad);                // 三通道：会抛异常
    } catch (const cv::Exception& e) {
        threeChError = e.err.c_str();
        const auto pos = threeChError.find('\n');
        if (pos != std::string::npos) threeChError = threeChError.substr(0, pos);
    }
    std::cout << "对 3 通道直接调用 cv::equalizeHist -> " << threeChError << "\n";

    // 1) 自实现单通道均衡 vs cv::equalizeHist
    cv::Mat selfEq = equalizeGray(gray0);
    const double eqDiff = cv::norm(selfEq, cvEq, cv::NORM_INF);
    std::cout << "[验证] 自实现 equalizeHist 与 cv::equalizeHist 在灰度图上的最大差异 = "
              << fmt(eqDiff, 0) << "\n";

    // 2) 三种三通道方案
    cv::Mat bgrEq = equalizeBgrIndependent(src);
    cv::Mat hsvEq = equalizeHsvValue(src);
    cv::Mat yccEq = equalizeYcrcbY(src);

    // 3) 指标
    const ColorStats s0 = colorStats(src);
    const ColorStats s1 = colorStats(bgrEq);
    const ColorStats s2 = colorStats(hsvEq);
    const ColorStats s3 = colorStats(yccEq);
    std::cout << "\n方案 | B均值 | G均值 | R均值 | 饱和度 | Lab(a,b) | Δab\n";
    std::cout << "------------------------------------------------------------\n";
    auto row = [&](const std::string& name, const ColorStats& s) {
        const double dab = std::hypot(s.a - s0.a, s.b - s0.b);
        std::cout << name << " | " << fmt(s.meanB, 0) << " | " << fmt(s.meanG, 0) << " | "
                  << fmt(s.meanR, 0) << " | " << fmt(s.sat, 1) << " | (" << fmt(s.a, 1) << ", "
                  << fmt(s.b, 1) << ") | " << fmt(dab, 1) << "\n";
    };
    row("原图              ", s0);
    row("A 三通道独立均衡  ", s1);
    row("B HSV 只均衡 V    ", s2);
    row("C YCrCb 只均衡 Y  ", s3);
    std::cout << "\nΔab = Lab 色度 (a,b) 相对原图的偏移量，越大说明颜色被改得越多（越偏色）\n";

    // 4) 输出
    fs::create_directories(fs::path(opt.outDir));
    writeImage((fs::path(opt.outDir) / "equalized_bgr.png").string(), bgrEq);
    writeImage((fs::path(opt.outDir) / "equalized_hsv.png").string(), hsvEq);
    writeImage((fs::path(opt.outDir) / "equalized_ycrcb.png").string(), yccEq);

    std::vector<std::pair<std::string, cv::Mat>> cells{
        {"input (R mean " + fmt(s0.meanR, 0) + ")", src},
        {"A: BGR each ch (R mean " + fmt(s1.meanR, 0) + ")", bgrEq},
        {"B: HSV V only (R mean " + fmt(s2.meanR, 0) + ")", hsvEq},
        {"C: YCrCb Y only (R mean " + fmt(s3.meanR, 0) + ")", yccEq}};
    writeImage((fs::path(opt.outDir) / "compare_grid.png").string(), makeGrid(cells, 2, 560));

    cv::Mat h1 = drawTripleHist(src, "before");
    cv::Mat h2 = drawTripleHist(bgrEq, "after: BGR independent");
    cv::Mat histCmp(h1.rows + h2.rows, h1.cols, CV_8UC3, cv::Scalar(255, 255, 255));
    h1.copyTo(histCmp(cv::Rect(0, 0, h1.cols, h1.rows)));
    h2.copyTo(histCmp(cv::Rect(0, h1.rows, h2.cols, h2.rows)));
    writeImage((fs::path(opt.outDir) / "hist_compare.png").string(), histCmp);

    cv::Mat diff;
    cv::absdiff(selfEq, cvEq, diff);
    cv::Mat diffShow;
    diff.convertTo(diffShow, -1, 20.0);
    cv::putText(diffShow, "self vs cv::equalizeHist  x20  max = " + fmt(eqDiff, 0), cv::Point(12, 34),
                cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(0, 255, 0), 2, cv::LINE_AA);
    writeImage((fs::path(opt.outDir) / "self_vs_cv.png").string(), diffShow);

    std::cout << "\n[保存] results/equalized_bgr.png、equalized_hsv.png、equalized_ycrcb.png\n";
    std::cout << "[保存] results/compare_grid.png（原图 + 三种方案）\n";
    std::cout << "[保存] results/hist_compare.png（原图 / 独立均衡后 三通道直方图）\n";
    std::cout << "[保存] results/self_vs_cv.png（自实现 vs OpenCV）\n";

    if (!opt.headless) {
        cv::imshow("compare_grid", makeGrid(cells, 2, 480));
        cv::imshow("hist_compare", histCmp);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}
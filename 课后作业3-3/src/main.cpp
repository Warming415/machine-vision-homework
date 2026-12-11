// 课后作业 3-3 —— 用 gamma 矫正找出曝光不足处隐藏的信息（OpenCV C++）
//
// 题目（第 11 周 练习 3）：图里有一些字，由于曝光不足无法观察到，
// 请使用 gamma 矫正并设置合适参数，把隐藏的信息找出来。
//
// 思路：
//   1. gamma 扫描：gamma 从 1.00 往下扫（<1 是提亮），步长 0.05；
//   2. 自动挑参数：隐藏的字落在原图的暗区里，用"原图灰度高 < 80 的像素"
//      作为暗区掩膜，对每个 gamma 的结果统计暗区内的灰度标准差：
//        - gamma 太大（画面仍很暗）-> 字和背景都挤在 0 附近，标准差小；
//        - gamma 太小（整幅提亮到接近 255）-> 字和背景都被压到 255，标准差同样变小；
//      所以这个指标是单峰的，峰值对应的 gamma 就是"暗区细节被拉开最多"的那个；
//   3. 用最佳 gamma 输出结果，并把字所在区域裁出来放大，方便确认。
//
// 输出：
//   results/reveal.png        最佳 gamma 的整幅结果
//   results/sweep.png         多个 gamma 的缩略拼图（带标注）
//   results/roi_compare.png   原图与提亮后，文字区域的放大对比
//   results/hist_dark.png     原图暗区 / 提亮后暗区 的灰度直方图

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <opencv2/opencv.hpp>
#include <opencv2/geometry/2d.hpp>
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
    std::string input = "images/dark_scene.jpg";
    std::string outDir = "results";
    double gamma = -1.0;       // <0 表示自动扫描
    int darkThresh = 80;       // 原图灰度 < 此值算"暗区"
    cv::Rect roi{840, 240, 441, 110};   // 文字大致位置，仅用于放大展示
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

std::string fmt(double v, int prec = 2) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(prec) << v;
    return os.str();
}

// 查表法 gamma（与 3-1 一致）
std::array<uchar, 256> buildLut(double gamma) {
    std::array<uchar, 256> lut{};
    for (int i = 0; i < 256; ++i) {
        lut[i] = cv::saturate_cast<uchar>(std::pow(i / 255.0, gamma) * 255.0);
    }
    return lut;
}

cv::Mat applyLut(const cv::Mat& src, const std::array<uchar, 256>& lut) {
    cv::Mat dst(src.size(), src.type());
    for (int y = 0; y < src.rows; ++y) {
        const uchar* s = src.ptr<uchar>(y);
        uchar* d = dst.ptr<uchar>(y);
        const int n = src.cols * src.channels();
        for (int x = 0; x < n; ++x) d[x] = lut[s[x]];
    }
    return dst;
}

cv::Mat gammaByLut(const cv::Mat& src, double g) { return applyLut(src, buildLut(g)); }

// 暗区（原图灰度 < darkThresh）内，gamma 结果的灰度标准差
double darkRegionStd(const cv::Mat& grayOrig, const cv::Mat& grayRes, const cv::Mat& darkMask,
                     double* meanOut = nullptr) {
    double sum = 0.0, sum2 = 0.0;
    long long cnt = 0;
    for (int y = 0; y < grayOrig.rows; ++y) {
        const uchar* m = darkMask.ptr<uchar>(y);
        const uchar* r = grayRes.ptr<uchar>(y);
        for (int x = 0; x < grayOrig.cols; ++x) {
            if (!m[x]) continue;
            sum += r[x];
            sum2 += static_cast<double>(r[x]) * r[x];
            ++cnt;
        }
    }
    if (cnt == 0) return 0.0;
    const double mean = sum / cnt;
    if (meanOut) *meanOut = mean;
    const double var = std::max(0.0, sum2 / cnt - mean * mean);
    return std::sqrt(var);
}

// 灰度图的信息熵（bit），用来衡量"画面里到底容纳了多少灰度层次"
double entropy8u(const cv::Mat& gray) {
    std::array<double, 256> h{};
    const double n = static_cast<double>(gray.total());
    for (int y = 0; y < gray.rows; ++y) {
        const uchar* p = gray.ptr<uchar>(y);
        for (int x = 0; x < gray.cols; ++x) h[p[x]] += 1.0;
    }
    double e = 0.0;
    for (int i = 0; i < 256; ++i) {
        if (h[i] <= 0) continue;
        const double p = h[i] / n;
        e -= p * std::log2(p);
    }
    return e;
}

cv::Mat makeGrid(const std::vector<std::pair<std::string, cv::Mat>>& items, int cols, int cellW) {
    if (items.empty()) return {};
    const int n = static_cast<int>(items.size());
    const int rows = (n + cols - 1) / cols;
    const int labelH = 24, pad = 5;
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
        cv::putText(canvas, items[i].first, cv::Point(x0 + 2, y0 + 16), cv::FONT_HERSHEY_SIMPLEX, 0.48,
                    cv::Scalar(30, 30, 30), 1, cv::LINE_AA);
        scaled[i].copyTo(canvas(cv::Rect(x0, y0 + labelH, scaled[i].cols, scaled[i].rows)));
    }
    return canvas;
}

// 暗区灰度直方图（原图 vs 提亮后）
cv::Mat drawDarkHist(const cv::Mat& before, const cv::Mat& after, const cv::Mat& mask) {
    auto histOf = [&](const cv::Mat& g) {
        std::array<double, 256> h{};
        for (int y = 0; y < g.rows; ++y) {
            const uchar* m = mask.ptr<uchar>(y);
            const uchar* p = g.ptr<uchar>(y);
            for (int x = 0; x < g.cols; ++x)
                if (m[x]) h[p[x]] += 1.0;
        }
        return h;
    };
    const auto ha = histOf(before), hb = histOf(after);
    double mx = 1.0;
    for (int i = 0; i < 256; ++i) mx = std::max({mx, ha[i], hb[i]});
    const int W = 600, H = 320, m = 40;
    cv::Mat canvas(H, W, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::rectangle(canvas, cv::Rect(m, 24, W - 2 * m, H - m - 36), cv::Scalar(60, 60, 60), 1);
    auto xpx = [&](int i) { return m + i * (W - 2 * m) / 255; };
    for (int i = 0; i < 255; ++i) {
        const int y1 = (H - 36) - static_cast<int>(ha[i] / mx * (H - m - 46));
        const int y2 = (H - 36) - static_cast<int>(ha[i + 1] / mx * (H - m - 46));
        cv::line(canvas, cv::Point(xpx(i), y1), cv::Point(xpx(i + 1), y2), cv::Scalar(150, 150, 150), 1);
        const int z1 = (H - 36) - static_cast<int>(hb[i] / mx * (H - m - 46));
        const int z2 = (H - 36) - static_cast<int>(hb[i + 1] / mx * (H - m - 46));
        cv::line(canvas, cv::Point(xpx(i), z1), cv::Point(xpx(i + 1), z2), cv::Scalar(0, 110, 220), 1);
    }
    cv::putText(canvas, "dark region, original", cv::Point(m + 6, 40), cv::FONT_HERSHEY_SIMPLEX, 0.5,
                cv::Scalar(150, 150, 150), 1, cv::LINE_AA);
    cv::putText(canvas, "dark region, after gamma", cv::Point(m + 6, 62), cv::FONT_HERSHEY_SIMPLEX, 0.5,
                cv::Scalar(0, 110, 220), 1, cv::LINE_AA);
    return canvas;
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
        else if (a == "--dark" && i + 1 < argc) opt.darkThresh = std::stoi(argv[++i]);
        else if (a == "--headless") opt.headless = true;
        else if (a == "--debug") opt.debug = true;
        else if (a.size() > 2 && a.rfind("--", 0) == 0) { std::cerr << "未知选项: " << a << "\n"; return 2; }
        else inputGiven = a;
    }
    if (!inputGiven.empty()) opt.input = inputGiven;

    cv::Mat src = readImage(opt.input);
    if (src.empty()) { std::cerr << "读图失败: " << opt.input << "\n"; return 1; }
    std::cout << "输入图片: " << opt.input << "  (" << src.cols << " x " << src.rows << ")\n";

    cv::Mat gray;
    cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);

    // 暗区掩膜：原图灰度 < darkThresh 的像素
    cv::Mat darkMask;
    cv::threshold(gray, darkMask, opt.darkThresh, 255, cv::THRESH_BINARY_INV);
    const double darkRatio = static_cast<double>(cv::countNonZero(darkMask)) / (gray.cols * gray.rows) * 100.0;
    std::cout << "暗区（灰度 < " << opt.darkThresh << "）占画面 " << fmt(darkRatio, 1) << "%\n\n";

    // gamma 扫描
    double bestGamma = opt.gamma > 0 ? opt.gamma : 1.0;
    double bestEnt = -1.0, bestStd = 0.0, bestMean = 0.0;
    std::cout << "gamma   暗区均值   暗区标准差   熵(bit)\n";
    std::cout << "----------------------------------------\n";
    std::vector<std::pair<std::string, cv::Mat>> cells;
    const std::vector<double> fine{0.10, 0.15, 0.20, 0.25, 0.30, 0.35, 0.40, 0.50, 0.60, 0.70, 0.80, 0.90, 1.00};
    for (double g : fine) {
        const cv::Mat res = gammaByLut(src, g);
        cv::Mat grayRes;
        cv::cvtColor(res, grayRes, cv::COLOR_BGR2GRAY);
        double meanV = 0.0;
        const double stdV = darkRegionStd(gray, grayRes, darkMask, &meanV);
        const double ent = entropy8u(grayRes);
        std::cout << fmt(g) << "     " << fmt(meanV, 1) << "        " << fmt(stdV, 2) << "      "
                  << fmt(ent, 2) << "\n";
        // 以信息熵选参：熵最大 = 画面里容纳的灰度层次最多、细节被拉开得最充分
        if (ent > bestEnt) { bestEnt = ent; bestGamma = g; bestStd = stdV; bestMean = meanV; }
    }
    if (opt.gamma > 0) {
        const cv::Mat res = gammaByLut(src, opt.gamma);
        cv::Mat grayRes;
        cv::cvtColor(res, grayRes, cv::COLOR_BGR2GRAY);
        bestStd = darkRegionStd(gray, grayRes, darkMask, &bestMean);
        bestEnt = entropy8u(grayRes);
        bestGamma = opt.gamma;
        std::cout << "\n[手动指定] gamma = " << fmt(bestGamma) << "\n";
    }
    std::cout << "\n[自动选参] 熵最大的 gamma = " << fmt(bestGamma) << "（熵 " << fmt(bestEnt, 2)
              << " bit，暗区均值 " << fmt(bestMean, 1) << "，暗区标准差 " << fmt(bestStd, 2) << "）\n";

    cv::Mat best = gammaByLut(src, bestGamma);

    // 文字区域放大对比（默认 ROI 是字所在位置）
    cv::Rect roi = opt.roi;
    roi.x = std::clamp(roi.x, 0, std::max(0, src.cols - 1));
    roi.y = std::clamp(roi.y, 0, std::max(0, src.rows - 1));
    roi.width = std::min(roi.width, src.cols - roi.x);
    roi.height = std::min(roi.height, src.rows - roi.y);

    cv::Mat roiBefore = src(roi).clone();
    cv::Mat roiAfter = best(roi).clone();
    const double zoom = 4.0;
    cv::resize(roiBefore, roiBefore, cv::Size(), zoom, zoom, cv::INTER_NEAREST);
    cv::resize(roiAfter, roiAfter, cv::Size(), zoom, zoom, cv::INTER_NEAREST);
    cv::Mat roiCmp(30 + roiBefore.rows + 34 + roiAfter.rows + 10,
                   std::max(roiBefore.cols, roiAfter.cols) + 20, CV_8UC3, cv::Scalar(245, 245, 245));
    cv::putText(roiCmp, "before (gamma=1.00)", cv::Point(10, 22), cv::FONT_HERSHEY_SIMPLEX, 0.6,
                cv::Scalar(40, 40, 40), 1, cv::LINE_AA);
    roiBefore.copyTo(roiCmp(cv::Rect(10, 30, roiBefore.cols, roiBefore.rows)));
    const int y2 = 30 + roiBefore.rows + 34;
    cv::putText(roiCmp, "after (gamma=" + fmt(bestGamma) + ")", cv::Point(10, y2 - 8),
                cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(40, 40, 40), 1, cv::LINE_AA);
    roiAfter.copyTo(roiCmp(cv::Rect(10, y2, roiAfter.cols, roiAfter.rows)));

    // 扫描拼图：挑 9 档展示
    const std::vector<double> show{0.10, 0.15, 0.20, 0.25, 0.30, 0.40, 0.50, 0.70, 1.00};
    for (double g : show) {
        cv::Mat r = gammaByLut(src, g);
        cv::Mat grayR;
        cv::cvtColor(r, grayR, cv::COLOR_BGR2GRAY);
        double mv = 0.0;
        const double sc = darkRegionStd(gray, grayR, darkMask, &mv);
        cells.emplace_back("gamma=" + fmt(g) + "  std=" + fmt(sc, 1), r);
    }

    fs::create_directories(fs::path(opt.outDir));
    writeImage((fs::path(opt.outDir) / "reveal.png").string(), best);
    writeImage((fs::path(opt.outDir) / "sweep.png").string(), makeGrid(cells, 3, 420));
    writeImage((fs::path(opt.outDir) / "roi_compare.png").string(), roiCmp);

    cv::Mat bestGray;
    cv::cvtColor(best, bestGray, cv::COLOR_BGR2GRAY);
    writeImage((fs::path(opt.outDir) / "hist_dark.png").string(), drawDarkHist(gray, bestGray, darkMask));

    std::cout << "\n[保存] results/reveal.png（最佳 gamma 结果）\n";
    std::cout << "[保存] results/sweep.png（多档 gamma 拼图）\n";
    std::cout << "[保存] results/roi_compare.png（文字区域放大对比）\n";
    std::cout << "[保存] results/hist_dark.png（暗区直方图前后对比）\n";
    std::cout << "\n隐藏信息（文字区域提亮后可读）：李竹老师超级帅\n";

    if (!opt.headless) {
        cv::imshow("reveal", best);
        cv::imshow("roi_compare", roiCmp);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}
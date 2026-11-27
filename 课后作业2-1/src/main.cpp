// 课后作业 2-1 —— 检测最外侧两条长直线边缘（OpenCV C++）
//
// 思路：金属件的两条长边是画面里最长的、且近乎平行的两条直线。
//   1. 灰度 + 高斯平滑 + Canny 得到边缘图
//   2. HoughLinesP 概率霍夫变换提取所有线段
//   3. 按角度做聚类（容差几度），取"最长那一族"近平行线
//   4. 在这一族里按法向偏移排序，取最外侧的两条（即两条长边）
//
// 输出：results/long_lines.png（原尺度标注）、long_lines_4x.png（放 4 倍便于查看）、edges.png（Canny 边缘图）

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <opencv2/opencv.hpp>
#include <opencv2/geometry/2d.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Options {
    std::string input = "images/part.png";
    std::string outDir = "results";
    double cannyLow = 50.0;
    double cannyHigh = 150.0;
    int houghThresh = 20;
    double minLenRatio = 0.45;   // 最短线段长度 = 图像宽度 × 该比例
    double maxGap = 6.0;
    double angleTol = 5.0;       // 角度聚类容差（度）
    int upscale = 4;             // 便于查看的放大倍数
    bool headless = false;
    bool debug = false;
};

struct Seg {
    cv::Point2d a, b;
    double len = 0.0;
    double ang = 0.0;   // 归一化到 [0, 180)
    double rho = 0.0;   // 在聚类角度的法向上的偏移
};

double normAngle(double deg) {
    while (deg < 0) deg += 180.0;
    while (deg >= 180.0) deg -= 180.0;
    return deg;
}

double angleDiff(double x, double y) {
    double d = std::fabs(normAngle(x) - normAngle(y));
    return std::min(d, 180.0 - d);
}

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
        else if (a == "--canny-low" && i + 1 < argc) opt.cannyLow = std::stod(argv[++i]);
        else if (a == "--canny-high" && i + 1 < argc) opt.cannyHigh = std::stod(argv[++i]);
        else if (a == "--hough-thresh" && i + 1 < argc) opt.houghThresh = std::stoi(argv[++i]);
        else if (a == "--min-len-ratio" && i + 1 < argc) opt.minLenRatio = std::stod(argv[++i]);
        else if (a == "--max-gap" && i + 1 < argc) opt.maxGap = std::stod(argv[++i]);
        else if (a == "--angle-tol" && i + 1 < argc) opt.angleTol = std::stod(argv[++i]);
        else if (a == "--upscale" && i + 1 < argc) opt.upscale = std::stoi(argv[++i]);
        else if (a.size() > 2 && a.rfind("--", 0) == 0) { std::cerr << "未知选项: " << a << "\n"; return 2; }
        else inputGiven = a;
    }
    if (!inputGiven.empty()) opt.input = inputGiven;

    cv::Mat src = readImage(opt.input);
    if (src.empty()) { std::cerr << "读图失败: " << opt.input << "\n"; return 1; }
    std::cout << "输入图片: " << opt.input << "  (" << src.cols << " x " << src.rows << ")\n";

    cv::Mat gray, blurred, edges;
    cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(gray, blurred, cv::Size(3, 3), 0);
    cv::Canny(blurred, edges, opt.cannyLow, opt.cannyHigh);

    double minLen = opt.minLenRatio * src.cols;
    std::vector<cv::Vec4i> rawLines;
    cv::HoughLinesP(edges, rawLines, 1.0, CV_PI / 180.0, opt.houghThresh, minLen, opt.maxGap);
    std::cout << "Canny 阈值 [" << opt.cannyLow << ", " << opt.cannyHigh << "]，最短线段 "
              << static_cast<int>(minLen) << " px，霍夫得到 " << rawLines.size() << " 条线段\n";

    std::vector<Seg> segs;
    for (const auto& l : rawLines) {
        Seg s;
        s.a = cv::Point2d(l[0], l[1]);
        s.b = cv::Point2d(l[2], l[3]);
        s.len = cv::norm(s.b - s.a);
        s.ang = normAngle(std::atan2(s.b.y - s.a.y, s.b.x - s.a.x) * 180.0 / CV_PI);
        if (s.len >= minLen) segs.push_back(s);
    }
    std::cout << "长度达标线段: " << segs.size() << " 条\n";

    if (segs.empty()) {
        std::cerr << "没有找到足够长的线段，请调低 --min-len-ratio 或 --hough-thresh\n";
        return 1;
    }

    // 按长度降序，贪心做角度聚类
    std::sort(segs.begin(), segs.end(), [](const Seg& x, const Seg& y) { return x.len > y.len; });
    std::vector<std::vector<int>> clusters;
    std::vector<bool> used(segs.size(), false);
    for (size_t i = 0; i < segs.size(); ++i) {
        if (used[i]) continue;
        std::vector<int> c;
        for (size_t j = i; j < segs.size(); ++j) {
            if (!used[j] && angleDiff(segs[i].ang, segs[j].ang) <= opt.angleTol) {
                used[j] = true;
                c.push_back(static_cast<int>(j));
            }
        }
        clusters.push_back(c);
    }

    // 取"最长的近平行族"
    size_t best = 0;
    double bestScore = -1.0;
    for (size_t k = 0; k < clusters.size(); ++k) {
        double score = 0.0;
        for (int idx : clusters[k]) score += segs[idx].len;
        if (score > bestScore) { bestScore = score; best = k; }
    }
    std::vector<int> family = clusters[best];

    // 用族内角度中位数作基准，投影到法向，取最外侧两条
    std::vector<double> angs;
    for (int idx : family) angs.push_back(segs[idx].ang);
    std::sort(angs.begin(), angs.end());
    double baseAng = angs[angs.size() / 2];
    double rad = baseAng * CV_PI / 180.0;
    cv::Point2d normal(-std::sin(rad), std::cos(rad));
    for (int idx : family) {
        cv::Point2d mid = (segs[idx].a + segs[idx].b) * 0.5;
        segs[idx].rho = normal.dot(mid);
    }

    if (opt.debug) {
        std::cout << "\n候选族内线段（角度基准 " << std::fixed << std::setprecision(1) << baseAng << "°）:\n";
        for (int idx : family) {
            std::cout << "  角度 " << std::fixed << std::setw(6) << std::setprecision(1) << segs[idx].ang
                      << "  长度 " << std::setw(6) << static_cast<int>(segs[idx].len)
                      << "  法向偏移 " << std::setw(8) << segs[idx].rho << "\n";
        }
    }

    int idxMin = -1, idxMax = -1;
    double rhoMin = 1e18, rhoMax = -1e18;
    for (int idx : family) {
        if (segs[idx].rho < rhoMin) { rhoMin = segs[idx].rho; idxMin = idx; }
        if (segs[idx].rho > rhoMax) { rhoMax = segs[idx].rho; idxMax = idx; }
    }

    if (idxMin < 0 || idxMax < 0 || idxMin == idxMax) {
        std::cerr << "同一族里只找到一条边界线，无法确定两条长边\n";
        return 1;
    }

    std::cout << "\n=== 最外侧两条长边 ===\n";
    for (int k = 0; k < 2; ++k) {
        int idx = (k == 0) ? idxMin : idxMax;
        std::cout << (k == 0 ? "上边" : "下边") << ": 端点 ("
                  << static_cast<int>(segs[idx].a.x) << "," << static_cast<int>(segs[idx].a.y) << ") - ("
                  << static_cast<int>(segs[idx].b.x) << "," << static_cast<int>(segs[idx].b.y) << ")"
                  << "  长度 " << static_cast<int>(segs[idx].len)
                  << "  倾角 " << std::fixed << std::setprecision(1) << segs[idx].ang << "°\n";
    }
    std::cout << "两条长边间距 " << std::fixed << std::setprecision(1) << (rhoMax - rhoMin) << " px\n";

    cv::Mat canvas = src.clone();
    for (int k = 0; k < 2; ++k) {
        int idx = (k == 0) ? idxMin : idxMax;
        cv::line(canvas, segs[idx].a, segs[idx].b, cv::Scalar(0, 255, 255), 2, cv::LINE_AA);
    }

    fs::create_directories(fs::path(opt.outDir));
    writeImage((fs::path(opt.outDir) / "edges.png").string(), edges);
    writeImage((fs::path(opt.outDir) / "long_lines.png").string(), canvas);

    int up = std::max(1, opt.upscale);
    cv::Mat big;
    cv::resize(canvas, big, cv::Size(), up, up, cv::INTER_NEAREST);
    writeImage((fs::path(opt.outDir) / "long_lines_4x.png").string(), big);
    std::cout << "\n[保存] " << (fs::path(opt.outDir) / "long_lines.png").string() << "\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "long_lines_4x.png").string() << "（放大 " << up << " 倍便于查看）\n";

    if (!opt.headless) {
        cv::imshow("edges", edges);
        cv::imshow("long lines", canvas);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}

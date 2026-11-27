// 课后作业 2-2 —— 在 2-1 的基础上，把零件上的 5 条"结构线"检测出来（OpenCV C++）
//
// 题目效果（老师"练习4"的截图）是 5 条黄线：
//   ① 零件外侧上边（长直线）
//   ② 零件外侧下边（长直线）
//   ③ 零件外侧右边的短竖线（右端面）
//   ④ 中间长条槽的上边
//   ⑤ 中间长条槽的下边
// 槽的左端是半圆、右侧的两个小孔是圆，都不画；槽的两条竖边也不画。
//
// 所以做法不是"把所有边缘都画出来"，而是：
//   1. Canny 得到边缘图
//   2. HoughLinesP 提出所有够长的线段
//   3. 按方向分成"近水平"和"近竖直"两类
//   4. 近水平的按"到参考直线的垂距"聚类（同一条边上的碎片会并成一条），
//      合并后长度够的留下 —— 正好是 上边、下边、槽上边、槽下边 四条
//   5. 近竖直的同样聚类，只取最靠右的那一条 —— 右端面
//
// 输出：results/edges.png（Canny 边缘图）、five_lines.png（5 条线标注）、five_lines_4x.png（放大 4 倍）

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
    double cannyLow = 40.0;
    double cannyHigh = 120.0;
    int houghThresh = 8;
    double houghMinLenRatio = 0.09;   // 霍夫阶段的最短线段（相对图宽）
    double maxGap = 4.0;
    double angTol = 12.0;             // 判定"近水平/近竖直"的角度容差（度）
    double clusterDist = 3.0;         // 同一族线段到参考直线的最大垂距（px）
    double minHorizRatio = 0.20;      // 水平线合并后的最短长度（相对图宽）
    double minVertRatio = 0.25;       // 竖直线合并后的最短长度（相对图高）
    int upscale = 4;
    bool headless = false;
    bool debug = false;
};

struct Seg {
    cv::Point2d a, b;
    double len = 0.0;
    double ang = 0.0;    // 归一化到 (-90, 90]
};

double normAngle(double deg) {
    while (deg > 90.0) deg -= 180.0;
    while (deg <= -90.0) deg += 180.0;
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

// 把同一族（角度接近 + 到参考直线足够近）的线段合并成一条长线
std::vector<Seg> mergeFamily(const std::vector<Seg>& segs, std::vector<bool>& used,
                             double angTol, double clusterDist) {
    std::vector<Seg> merged;
    for (size_t i = 0; i < segs.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        const Seg& ref = segs[i];
        cv::Point2d d = (ref.b - ref.a) / ref.len;      // 参考方向（单位向量）

        std::vector<const Seg*> group{&ref};
        for (size_t j = i + 1; j < segs.size(); ++j) {
            if (used[j]) continue;
            if (angleDiff(ref.ang, segs[j].ang) > angTol) continue;
            cv::Point2d mid = (segs[j].a + segs[j].b) * 0.5;
            cv::Point2d v = mid - ref.a;
            double dist = std::fabs(v.x * d.y - v.y * d.x);   // 点到参考直线的垂距
            if (dist > clusterDist) continue;
            used[j] = true;
            group.push_back(&segs[j]);
        }

        // 沿参考方向把所有端点投影，取最远的两端 -> 合并后的线段
        double t0 = d.dot(ref.a);
        double tmin = 1e18, tmax = -1e18;
        for (const Seg* s : group) {
            for (const cv::Point2d& p : {s->a, s->b}) {
                double t = d.dot(p);
                tmin = std::min(tmin, t);
                tmax = std::max(tmax, t);
            }
        }
        Seg m = ref;
        m.a = ref.a + d * (tmin - t0);
        m.b = ref.a + d * (tmax - t0);
        m.len = tmax - tmin;
        merged.push_back(m);
    }
    return merged;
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
        else if (a == "--min-len-ratio" && i + 1 < argc) opt.houghMinLenRatio = std::stod(argv[++i]);
        else if (a == "--max-gap" && i + 1 < argc) opt.maxGap = std::stod(argv[++i]);
        else if (a == "--angle-tol" && i + 1 < argc) opt.angTol = std::stod(argv[++i]);
        else if (a == "--cluster-dist" && i + 1 < argc) opt.clusterDist = std::stod(argv[++i]);
        else if (a == "--upscale" && i + 1 < argc) opt.upscale = std::stoi(argv[++i]);
        else if (a.size() > 2 && a.rfind("--", 0) == 0) { std::cerr << "未知选项: " << a << "\n"; return 2; }
        else inputGiven = a;
    }
    if (!inputGiven.empty()) opt.input = inputGiven;

    cv::Mat src = readImage(opt.input);
    if (src.empty()) { std::cerr << "读图失败: " << opt.input << "\n"; return 1; }
    std::cout << "输入图片: " << opt.input << "  (" << src.cols << " x " << src.rows << ")\n";

    // 1) 边缘图
    cv::Mat gray, blurred, edges;
    cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(gray, blurred, cv::Size(3, 3), 0);
    cv::Canny(blurred, edges, opt.cannyLow, opt.cannyHigh);

    // 2) 所有够长的线段
    double minLen = opt.houghMinLenRatio * src.cols;
    std::vector<cv::Vec4i> lines;
    cv::HoughLinesP(edges, lines, 1.0, CV_PI / 180.0, opt.houghThresh, minLen, opt.maxGap);
    std::cout << "Canny [" << opt.cannyLow << ", " << opt.cannyHigh << "]，最短线段 "
              << static_cast<int>(minLen) << " px，霍夫得到 " << lines.size() << " 条线段\n";

    std::vector<Seg> horiz, vert;
    for (const auto& l : lines) {
        Seg s;
        s.a = cv::Point2d(l[0], l[1]);
        s.b = cv::Point2d(l[2], l[3]);
        s.len = cv::norm(s.b - s.a);
        s.ang = normAngle(std::atan2(s.b.y - s.a.y, s.b.x - s.a.x) * 180.0 / CV_PI);
        if (s.len < minLen) continue;
        if (std::fabs(s.ang) <= opt.angTol) horiz.push_back(s);
        else if (std::fabs(s.ang) >= 90.0 - opt.angTol) vert.push_back(s);
    }
    std::cout << "  近水平线段 " << horiz.size() << " 条，近竖直线段 " << vert.size() << " 条\n";

    // 3) 近水平：合并后取若干条长线（上边、下边、槽上边、槽下边）
    std::vector<bool> usedH(horiz.size(), false);
    std::vector<Seg> hMerged = mergeFamily(horiz, usedH, opt.angTol, opt.clusterDist);
    double minH = opt.minHorizRatio * src.cols;
    std::vector<Seg> keepH;
    for (const auto& s : hMerged) if (s.len >= minH) keepH.push_back(s);
    // 按垂直位置排序，输出顺序与图上从上到下一致
    std::sort(keepH.begin(), keepH.end(), [](const Seg& x, const Seg& y) {
        return (x.a.y + x.b.y) < (y.a.y + y.b.y);
    });

    // 4) 近竖直：合并后只取最靠右的一条（右端面）
    std::vector<bool> usedV(vert.size(), false);
    std::vector<Seg> vMerged = mergeFamily(vert, usedV, opt.angTol, opt.clusterDist);
    double minV = opt.minVertRatio * src.rows;
    int rightIdx = -1;
    double rightMost = -1e18;
    for (size_t k = 0; k < vMerged.size(); ++k) {
        if (vMerged[k].len < minV) continue;
        double x = (vMerged[k].a.x + vMerged[k].b.x) * 0.5;
        if (x > rightMost) { rightMost = x; rightIdx = static_cast<int>(k); }
    }

    if (opt.debug) {
        std::cout << "\n合并后的水平线候选：\n";
        for (const auto& s : hMerged) {
            std::cout << "  长度 " << std::setw(4) << static_cast<int>(s.len)
                      << "  y≈" << std::setw(4) << static_cast<int>((s.a.y + s.b.y) / 2)
                      << (s.len >= minH ? "  保留" : "  丢弃") << "\n";
        }
        std::cout << "合并后的竖直线候选：\n";
        for (const auto& s : vMerged) {
            std::cout << "  长度 " << std::setw(4) << static_cast<int>(s.len)
                      << "  x≈" << std::setw(4) << static_cast<int>((s.a.x + s.b.x) / 2)
                      << (s.len >= minV ? "  长度够" : "  太短") << "\n";
        }
    }

    // 5) 绘制
    cv::Mat canvas = src.clone();
    std::cout << "\n=== 检测结果 ===\n";
    for (size_t i = 0; i < keepH.size(); ++i) {
        const Seg& s = keepH[i];
        cv::line(canvas, s.a, s.b, cv::Scalar(0, 255, 255), 1, cv::LINE_AA);
        std::cout << "水平线 " << (i + 1) << ": (" << static_cast<int>(s.a.x) << "," << static_cast<int>(s.a.y) << ") - ("
                  << static_cast<int>(s.b.x) << "," << static_cast<int>(s.b.y) << ")  长度 "
                  << static_cast<int>(s.len) << "  倾角 " << std::fixed << std::setprecision(1) << s.ang << "°\n";
    }
    std::cout << std::defaultfloat;
    if (rightIdx >= 0) {
        const Seg& s = vMerged[rightIdx];
        cv::line(canvas, s.a, s.b, cv::Scalar(0, 255, 255), 1, cv::LINE_AA);
        std::cout << "竖直线（右端面）: (" << static_cast<int>(s.a.x) << "," << static_cast<int>(s.a.y)
                  << ") - (" << static_cast<int>(s.b.x) << "," << static_cast<int>(s.b.y)
                  << ")  长度 " << static_cast<int>(s.len) << "  倾角 " << std::fixed << std::setprecision(1)
                  << s.ang << "°\n";
    } else {
        std::cout << "竖直线：没有找到够长的右端面\n";
    }
    int total = static_cast<int>(keepH.size()) + (rightIdx >= 0 ? 1 : 0);
    std::cout << "共 " << total << " 条线（题目要求 5 条：外侧上/下/右 + 槽上/下）\n";

    fs::create_directories(fs::path(opt.outDir));
    writeImage((fs::path(opt.outDir) / "edges.png").string(), edges);
    writeImage((fs::path(opt.outDir) / "five_lines.png").string(), canvas);

    int up = std::max(1, opt.upscale);
    cv::Mat big;
    cv::resize(canvas, big, cv::Size(), up, up, cv::INTER_NEAREST);
    writeImage((fs::path(opt.outDir) / "five_lines_4x.png").string(), big);
    std::cout << "\n[保存] " << (fs::path(opt.outDir) / "five_lines.png").string() << "\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "five_lines_4x.png").string() << "（放大 " << up << " 倍）\n";

    if (!opt.headless) {
        cv::imshow("edges", edges);
        cv::imshow("five lines", canvas);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}

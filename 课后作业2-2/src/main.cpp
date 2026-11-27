// 课后作业 2-2 —— 在 2-1 的基础上把内部边缘也检测出来（OpenCV C++）
//
// 与 2-1 的区别：2-1 只要最外侧两条长直线，2-2 要把零件内部的边缘（长条槽的轮廓、
// 两个小孔的圆周、端部圆弧等）一起勾出来。
//
// 做法：
//   1. 灰度 + 高斯平滑 + Canny（阈值比 2-1 略低，以免细小的内边缘被丢掉）
//   2. findContours(RETR_LIST) 把边缘图上的每条闭合边缘都提成轮廓并绘制
//      —— 这一步天然同时覆盖外轮廓和内部结构
//   3. HoughLinesP 用更短的最短线段阈值，把内部的直线段（长条槽的四条边）也单独标出
//   4. 两张图叠加输出，内部边缘用绿色轮廓 + 黄色直线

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
    double cannyLow = 30.0;
    double cannyHigh = 90.0;
    int houghThresh = 10;
    double minLenRatio = 0.08;   // 内部直线的长度下限（相对图像宽度）
    double maxGap = 4.0;
    int upscale = 4;
    bool headless = false;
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
        else if (a == "--canny-low" && i + 1 < argc) opt.cannyLow = std::stod(argv[++i]);
        else if (a == "--canny-high" && i + 1 < argc) opt.cannyHigh = std::stod(argv[++i]);
        else if (a == "--hough-thresh" && i + 1 < argc) opt.houghThresh = std::stoi(argv[++i]);
        else if (a == "--min-len-ratio" && i + 1 < argc) opt.minLenRatio = std::stod(argv[++i]);
        else if (a == "--max-gap" && i + 1 < argc) opt.maxGap = std::stod(argv[++i]);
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

    // 1) 边缘轮廓：外轮廓 + 内部结构（槽、孔、圆弧）
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(edges, contours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);
    std::cout << "Canny 阈值 [" << opt.cannyLow << ", " << opt.cannyHigh << "]，边缘轮廓 "
              << contours.size() << " 条\n";

    // 2) 内部直线段
    double minLen = opt.minLenRatio * src.cols;
    std::vector<cv::Vec4i> lines;
    cv::HoughLinesP(edges, lines, 1.0, CV_PI / 180.0, opt.houghThresh, minLen, opt.maxGap);
    std::cout << "最短直线 " << static_cast<int>(minLen) << " px，霍夫得到 " << lines.size()
              << " 条线段（含内部槽边）\n";

    cv::Mat canvas = src.clone();
    // 轮廓细线：绿色
    cv::drawContours(canvas, contours, -1, cv::Scalar(0, 220, 0), 1, cv::LINE_AA);
    // 直线段：黄色
    for (const auto& l : lines) {
        cv::line(canvas, cv::Point(l[0], l[1]), cv::Point(l[2], l[3]), cv::Scalar(0, 255, 255), 1, cv::LINE_AA);
    }

    // 统计：按面积给出最外轮廓的包围框，方便核对零件位置
    if (!contours.empty()) {
        int bestIdx = 0;
        double bestArea = 0.0;
        for (size_t i = 0; i < contours.size(); ++i) {
            double a = cv::contourArea(contours[i]);
            if (a > bestArea) { bestArea = a; bestIdx = static_cast<int>(i); }
        }
        cv::Rect box = cv::boundingRect(contours[bestIdx]);
        std::cout << "最大边缘轮廓外接框: (" << box.x << "," << box.y << ") "
                  << box.width << "x" << box.height << "，长度 " << cv::arcLength(contours[bestIdx], true) << " px\n";
    }

    fs::create_directories(fs::path(opt.outDir));
    writeImage((fs::path(opt.outDir) / "edges.png").string(), edges);
    writeImage((fs::path(opt.outDir) / "edges_inner.png").string(), canvas);

    int up = std::max(1, opt.upscale);
    cv::Mat big;
    cv::resize(canvas, big, cv::Size(), up, up, cv::INTER_NEAREST);
    writeImage((fs::path(opt.outDir) / "edges_inner_4x.png").string(), big);
    std::cout << "\n[保存] " << (fs::path(opt.outDir) / "edges_inner.png").string() << "\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "edges_inner_4x.png").string() << "（放大 " << up << " 倍便于查看）\n";

    if (!opt.headless) {
        cv::imshow("edges", edges);
        cv::imshow("inner edges", canvas);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}

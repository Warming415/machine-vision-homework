// 课后作业 2-3 —— 把白底上倾斜的照片旋转摆正（OpenCV C++）
//
// 背景是纯白色，主体（照片）与背景灰度差异大，思路：
//   1. 灰度阈值（< 240 视为非背景）得到前景掩膜，开运算去掉零星噪点
//   2. 连通域分析：取"面积最大且不贴图像边框"的那一块
//      —— 题目图最上面一行常带一条截图灰边，贴边过滤可以把它排除掉
//   3. 对该区域的外轮廓求最小外接矩形，用其长边方向确定摆正角
//      （长边摆水平 / 摆竖直两个候选里取旋转量最小的，因为只是略微倾斜）
//   4. 画布先按对角线尺寸扩容再旋转，保证旋转后不切边
//   5. 按旋转后掩膜的最小外接矩形裁剪，去掉多余白边
//
// 输出：results/straightened.png（摆正结果）、compare.png（左原图/右摆正）、mask.png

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
    std::string input = "images/photo.png";
    std::string outDir = "results";
    int thresh = 240;
    int margin = 6;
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

// 最小外接矩形长边方向 -> 摆正角（度）。两个候选里取旋转量最小的
double deskewAngle(const std::vector<cv::Point>& pts, cv::RotatedRect& rr) {
    rr = cv::minAreaRect(pts);
    cv::Point2f cp[4];
    rr.points(cp);
    double l01 = cv::norm(cp[1] - cp[0]);
    double l12 = cv::norm(cp[2] - cp[1]);
    cv::Point2f e = (l01 >= l12) ? (cp[1] - cp[0]) : (cp[2] - cp[1]);
    double phi = std::atan2(e.y, e.x) * 180.0 / CV_PI;
    while (phi > 90.0) phi -= 180.0;
    while (phi <= -90.0) phi += 180.0;
    double alt = phi - 90.0;
    while (alt > 90.0) alt -= 180.0;
    while (alt <= -90.0) alt += 180.0;
    return (std::fabs(phi) <= std::fabs(alt)) ? phi : alt;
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
        else if (a == "--thresh" && i + 1 < argc) opt.thresh = std::stoi(argv[++i]);
        else if (a == "--margin" && i + 1 < argc) opt.margin = std::stoi(argv[++i]);
        else if (a.size() > 2 && a.rfind("--", 0) == 0) { std::cerr << "未知选项: " << a << "\n"; return 2; }
        else inputGiven = a;
    }
    if (!inputGiven.empty()) opt.input = inputGiven;

    cv::Mat src = readImage(opt.input);
    if (src.empty()) { std::cerr << "读图失败: " << opt.input << "\n"; return 1; }
    std::cout << "输入图片: " << opt.input << "  (" << src.cols << " x " << src.rows << ")\n";

    // 1) 前景掩膜
    cv::Mat gray, bin;
    cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
    cv::threshold(gray, bin, opt.thresh, 255, cv::THRESH_BINARY_INV);
    cv::Mat k3 = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(bin, bin, cv::MORPH_OPEN, k3, cv::Point(-1, -1), 1,
                     cv::BORDER_CONSTANT, cv::Scalar(0));
    std::cout << "灰度阈值 " << opt.thresh << "，前景占比 " << std::fixed << std::setprecision(1)
              << (static_cast<double>(cv::countNonZero(bin)) / (src.cols * src.rows) * 100.0) << "%\n";

    // 2) 连通域：最大且不贴边框的那一块
    cv::Mat labels, stats, centroids;
    int nLabels = cv::connectedComponentsWithStats(bin, labels, stats, centroids, 8, CV_32S);
    int bestLabel = 0;
    int bestArea = 0;
    for (int i = 1; i < nLabels; ++i) {
        int area = stats.at<int>(i, cv::CC_STAT_AREA);
        int x = stats.at<int>(i, cv::CC_STAT_LEFT);
        int y = stats.at<int>(i, cv::CC_STAT_TOP);
        int w = stats.at<int>(i, cv::CC_STAT_WIDTH);
        int h = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        bool touches = (x <= 2 || y <= 2 || x + w >= src.cols - 2 || y + h >= src.rows - 2);
        if (opt.debug) {
            std::cout << "  连通域#" << i << " 面积 " << area << " 框 (" << x << "," << y << ") "
                      << w << "x" << h << (touches ? "  贴边框(忽略)" : "") << "\n";
        }
        if (touches) continue;
        if (area > bestArea) { bestArea = area; bestLabel = i; }
    }
    if (bestLabel == 0) {
        // 所有区域都贴边时退回"最大面积"方案
        for (int i = 1; i < nLabels; ++i) {
            int area = stats.at<int>(i, cv::CC_STAT_AREA);
            if (area > bestArea) { bestArea = area; bestLabel = i; }
        }
    }
    if (bestLabel == 0) { std::cerr << "没找到前景区域，试试调高 --thresh\n"; return 1; }

    cv::Mat chosen;
    cv::compare(labels, bestLabel, chosen, cv::CMP_EQ);   // 255 = 该连通域
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(chosen, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    if (contours.empty()) { std::cerr << "前景区域没有轮廓\n"; return 1; }
    int bestIdx = 0;
    double bestContArea = 0.0;
    for (size_t i = 0; i < contours.size(); ++i) {
        double a = cv::contourArea(contours[i]);
        if (a > bestContArea) { bestContArea = a; bestIdx = static_cast<int>(i); }
    }
    cv::Mat solid = cv::Mat::zeros(gray.size(), CV_8U);
    cv::drawContours(solid, contours, bestIdx, cv::Scalar(255), cv::FILLED);

    cv::Rect box = cv::boundingRect(contours[bestIdx]);
    std::cout << "选中前景 面积 " << static_cast<int>(bestContArea) << " 外接框 (" << box.x << ","
              << box.y << ") " << box.width << "x" << box.height << "\n";

    // 3) 最小外接矩形定倾角
    cv::RotatedRect rr;
    double angle = deskewAngle(contours[bestIdx], rr);
    std::cout << "最小外接矩形 " << std::setprecision(1) << rr.size.width << " x " << rr.size.height
              << "，需旋转 " << angle << "° 摆正\n";

    // 4) 扩画布后旋转
    int side = static_cast<int>(std::ceil(std::hypot(src.cols, src.rows))) + 8;
    cv::Mat canvas(side, side, src.type(), cv::Scalar(255, 255, 255));
    cv::Mat canvasMask = cv::Mat::zeros(side, side, CV_8U);
    int offX = (side - src.cols) / 2, offY = (side - src.rows) / 2;
    src.copyTo(canvas(cv::Rect(offX, offY, src.cols, src.rows)));
    solid.copyTo(canvasMask(cv::Rect(offX, offY, src.cols, src.rows)));

    cv::Mat M = cv::getRotationMatrix2D(cv::Point2f(side / 2.0f, side / 2.0f), angle, 1.0);
    cv::Mat rotated, rotatedMask;
    cv::warpAffine(canvas, rotated, M, cv::Size(side, side), cv::INTER_CUBIC, cv::BORDER_CONSTANT, cv::Scalar(255, 255, 255));
    cv::warpAffine(canvasMask, rotatedMask, M, cv::Size(side, side), cv::INTER_NEAREST, cv::BORDER_CONSTANT, cv::Scalar(0));

    // 5) 裁剪
    cv::Rect content = cv::boundingRect(rotatedMask);
    int x0 = std::max(content.x - opt.margin, 0);
    int y0 = std::max(content.y - opt.margin, 0);
    int x1 = std::min(content.x + content.width + opt.margin, rotated.cols);
    int y1 = std::min(content.y + content.height + opt.margin, rotated.rows);
    cv::Mat straightened = rotated(cv::Rect(x0, y0, x1 - x0, y1 - y0)).clone();
    std::cout << "摆正后尺寸: " << straightened.cols << " x " << straightened.rows << "\n";

    // 对比图：左原图 / 右摆正
    int h = std::max(src.rows, straightened.rows);
    int w = src.cols + 12 + straightened.cols;
    cv::Mat compare(h, w, CV_8UC3, cv::Scalar(235, 235, 235));
    src.copyTo(compare(cv::Rect(0, 0, src.cols, src.rows)));
    straightened.copyTo(compare(cv::Rect(src.cols + 12, 0, straightened.cols, straightened.rows)));

    fs::create_directories(fs::path(opt.outDir));
    writeImage((fs::path(opt.outDir) / "straightened.png").string(), straightened);
    writeImage((fs::path(opt.outDir) / "compare.png").string(), compare);
    writeImage((fs::path(opt.outDir) / "mask.png").string(), solid);
    std::cout << "\n[保存] " << (fs::path(opt.outDir) / "straightened.png").string() << "\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "compare.png").string() << "（左原图 / 右摆正）\n";

    if (!opt.headless) {
        cv::imshow("mask", solid);
        cv::imshow("straightened", straightened);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}

// 课后作业 2-4 —— 把木纹桌面上斜放的蓝色《实验室安全手册》摆正（OpenCV C++）
//
// 难点：背景是木板纹理，灰度阈值完全分不开（木纹明暗与书的明暗重叠），
// 但两者颜色差别明显：书是蓝色，桌面是暖棕/黄褐色，所以用 HSV 颜色分割。
//
// 步骤：
//   1. 转 HSV，蓝色相区间（H≈90~135）+ 饱和度/亮度下限做 inRange 分割
//      —— 木纹色相在 10~30 之间、饱和度低，被自然排除
//   2. 开运算去木纹上的零星蓝点
//   3. 封面中部有浅色渐变带，饱和度低会被割断，所以把面积够大的若干块
//      一起取出来做凸包（书是凸的矩形，凸包正好补回中间的浅色带）
//   4. 对凸包点求二阶矩（PCA）得主轴倾角 theta，扩画布后旋转 -theta
//   5. 按旋转后掩膜裁剪，去掉背景木纹
//
// 输出：results/hsv_seg.png、mask.png、straightened.png、compare.png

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
    std::string input = "images/book.png";
    std::string outDir = "results";
    int hMin = 90;
    int hMax = 135;
    int sMin = 60;
    int vMin = 25;
    double keepRatio = 0.15;   // 面积 >= 最大块 15% 的蓝块都算书的一部分
    int margin = -2;           // 裁剪边距：负数 = 向里收（正好切到书边以内，不留木纹），正数 = 留背景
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

// 用最小外接矩形的长边方向求摆正角（两个候选里取旋转量最小的）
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
        else if (a == "--h-min" && i + 1 < argc) opt.hMin = std::stoi(argv[++i]);
        else if (a == "--h-max" && i + 1 < argc) opt.hMax = std::stoi(argv[++i]);
        else if (a == "--s-min" && i + 1 < argc) opt.sMin = std::stoi(argv[++i]);
        else if (a == "--v-min" && i + 1 < argc) opt.vMin = std::stoi(argv[++i]);
        else if (a == "--keep-ratio" && i + 1 < argc) opt.keepRatio = std::stod(argv[++i]);
        else if (a == "--margin" && i + 1 < argc) opt.margin = std::stoi(argv[++i]);
        else if (a.size() > 2 && a.rfind("--", 0) == 0) { std::cerr << "未知选项: " << a << "\n"; return 2; }
        else inputGiven = a;
    }
    if (!inputGiven.empty()) opt.input = inputGiven;

    cv::Mat src = readImage(opt.input);
    if (src.empty()) { std::cerr << "读图失败: " << opt.input << "\n"; return 1; }
    std::cout << "输入图片: " << opt.input << "  (" << src.cols << " x " << src.rows << ")\n";

    // 1) HSV 蓝色分割
    cv::Mat hsv, raw;
    cv::cvtColor(src, hsv, cv::COLOR_BGR2HSV);
    cv::inRange(hsv, cv::Scalar(opt.hMin, opt.sMin, opt.vMin), cv::Scalar(opt.hMax, 255, 255), raw);
    double rawRatio = static_cast<double>(cv::countNonZero(raw)) / (src.cols * src.rows) * 100.0;
    std::cout << "HSV H[" << opt.hMin << "," << opt.hMax << "] S>=" << opt.sMin << " V>=" << opt.vMin
              << "，初始掩膜占比 " << std::fixed << std::setprecision(1) << rawRatio << "%\n";

    // 2) 开运算去噪
    cv::Mat k5 = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(5, 5));
    cv::Mat mask;
    cv::morphologyEx(raw, mask, cv::MORPH_OPEN, k5);

    // 3) 取面积够大的蓝块，合并后求凸包（书是凸矩形，凸包能补回封面浅色带）
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(mask, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
    if (contours.empty()) { std::cerr << "没分割出蓝色书体，试着放宽 --h-min/--s-min\n"; return 1; }

    double maxArea = 0.0;
    for (const auto& c : contours) maxArea = std::max(maxArea, cv::contourArea(c));
    std::cout << "蓝色连块 " << contours.size() << " 块，最大块面积 " << static_cast<int>(maxArea) << " px²\n";

    std::vector<cv::Point> allPts;
    double keptArea = 0.0;
    for (const auto& c : contours) {
        double a = cv::contourArea(c);
        if (a < opt.keepRatio * maxArea) continue;
        keptArea += a;
        for (const auto& p : c) allPts.push_back(p);
        if (opt.debug) {
            cv::Rect r = cv::boundingRect(c);
            std::cout << "  保留块 面积 " << static_cast<int>(a) << " 框 (" << r.x << "," << r.y << ") "
                      << r.width << "x" << r.height << "\n";
        }
    }
    if (allPts.size() < 3) { std::cerr << "有效蓝块不足，无法求凸包\n"; return 1; }

    std::vector<cv::Point> hull;
    cv::convexHull(allPts, hull);
    cv::Mat solid = cv::Mat::zeros(mask.size(), CV_8U);
    cv::drawContours(solid, std::vector<std::vector<cv::Point>>{hull}, 0, cv::Scalar(255), cv::FILLED);

    cv::Rect box = cv::boundingRect(hull);
    std::cout << "凸包外接框: (" << box.x << "," << box.y << ") " << box.width << "x" << box.height
              << "，蓝色块合计占全图 " << std::setprecision(1)
              << (keptArea / (static_cast<double>(src.cols) * src.rows) * 100.0) << "%\n";

    // 4) 最小外接矩形定倾角 -> 旋转（扩画布，避免切边）
    cv::RotatedRect rr;
    double angle = deskewAngle(hull, rr);
    std::cout << "最小外接矩形 " << std::fixed << std::setprecision(1)
              << rr.size.width << " x " << rr.size.height
              << "，需旋转 " << angle << "° 摆正\n";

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

    // 5) 裁剪：书边并不是数学上的完美矩形（实物封面略有弧、凸包也会外凸一两像素），
    //    所以不用凸包的包围框直接裁，而是按"每列/每行的掩膜覆盖率"找书的真实边界：
    //    真正书体所在的行列覆盖率接近 100%，边缘外凸的那一两像素只占很窄一条，会被切掉。
    cv::Mat colSum, rowSum;
    cv::reduce(rotatedMask, colSum, 0, cv::REDUCE_SUM, CV_32S);   // 1 x W，每列的和
    cv::reduce(rotatedMask, rowSum, 1, cv::REDUCE_SUM, CV_32S);   // H x 1，每行的和
    int maxCol = 0, maxRow = 0;
    for (int i = 0; i < colSum.cols; ++i) maxCol = std::max(maxCol, colSum.at<int>(0, i));
    for (int i = 0; i < rowSum.rows; ++i) maxRow = std::max(maxRow, rowSum.at<int>(i, 0));
    const double coverNeed = 0.6;   // 相对"最满的一列/一行"的覆盖率

    int bx0 = 0, bx1 = rotatedMask.cols - 1, by0 = 0, by1 = rotatedMask.rows - 1;
    while (bx0 < bx1 && colSum.at<int>(0, bx0) < coverNeed * maxCol) ++bx0;
    while (bx1 > bx0 && colSum.at<int>(0, bx1) < coverNeed * maxCol) --bx1;
    while (by0 < by1 && rowSum.at<int>(by0, 0) < coverNeed * maxRow) ++by0;
    while (by1 > by0 && rowSum.at<int>(by1, 0) < coverNeed * maxRow) --by1;

    if (opt.debug) {
        std::cout << "覆盖率定出的书体框: (" << bx0 << "," << by0 << ") "
                  << (bx1 - bx0 + 1) << "x" << (by1 - by0 + 1) << "\n";
    }

    // margin 为负时向里收（切进书边以内），为正时留背景
    int cx0 = std::max(bx0 - opt.margin, 0);
    int cy0 = std::max(by0 - opt.margin, 0);
    int cx1 = std::min(bx1 + opt.margin, rotated.cols - 1);
    int cy1 = std::min(by1 + opt.margin, rotated.rows - 1);
    if (cx1 - cx0 < 20 || cy1 - cy0 < 20) {
        cx0 = bx0; cy0 = by0; cx1 = bx1; cy1 = by1;
    }
    cv::Mat straightened = rotated(cv::Rect(cx0, cy0, cx1 - cx0 + 1, cy1 - cy0 + 1)).clone();
    std::cout << "裁剪后尺寸: " << straightened.cols << " x " << straightened.rows << "\n";

    // 对比图：左原图 / 中掩膜 / 右摆正（每块在画布里垂直居中）
    cv::Mat maskBgr;
    cv::cvtColor(solid, maskBgr, cv::COLOR_GRAY2BGR);
    int h = std::max({src.rows, maskBgr.rows, straightened.rows});
    int w = src.cols + 12 + maskBgr.cols + 12 + straightened.cols;
    cv::Mat compare(h, w, CV_8UC3, cv::Scalar(235, 235, 235));
    src.copyTo(compare(cv::Rect(0, (h - src.rows) / 2, src.cols, src.rows)));
    maskBgr.copyTo(compare(cv::Rect(src.cols + 12, (h - maskBgr.rows) / 2, maskBgr.cols, maskBgr.rows)));
    straightened.copyTo(compare(cv::Rect(src.cols + maskBgr.cols + 24, (h - straightened.rows) / 2,
                                          straightened.cols, straightened.rows)));

    fs::create_directories(fs::path(opt.outDir));
    writeImage((fs::path(opt.outDir) / "hsv_seg.png").string(), raw);
    writeImage((fs::path(opt.outDir) / "mask.png").string(), solid);
    writeImage((fs::path(opt.outDir) / "straightened.png").string(), straightened);
    writeImage((fs::path(opt.outDir) / "compare.png").string(), compare);
    std::cout << "\n[保存] " << (fs::path(opt.outDir) / "straightened.png").string() << "\n";
    std::cout << "[保存] " << (fs::path(opt.outDir) / "compare.png").string() << "（左原图 / 中掩膜 / 右摆正）\n";

    if (!opt.headless) {
        cv::imshow("mask", solid);
        cv::imshow("straightened", straightened);
        std::cout << "\n按任意键退出...\n";
        cv::waitKey(0);
    }
    return 0;
}

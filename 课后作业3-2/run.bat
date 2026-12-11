@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在对 images\lena.png 做 3 通道直方图均衡（三种方案对比）...
"build\Release\hist_equalize.exe" "images\lena.png" --out results
echo.
echo 处理完成：results\compare_grid.png 为三种方案拼图，hist_compare.png 为直方图对比。
pause
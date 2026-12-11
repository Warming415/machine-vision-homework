@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在对 images\dark_scene.jpg 做 gamma 矫正（逐像素法 + 查表法）...
"build\Release\gamma_correct.exe" "images\dark_scene.jpg" --out results
echo.
echo 处理完成：results\gamma_grid.png 为 4 档 gamma 拼图，lut_curve.png 为 LUT 曲线。
pause
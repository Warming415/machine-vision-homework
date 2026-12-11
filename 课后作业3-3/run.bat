@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在用 gamma 矫正找 images\dark_scene.jpg 里隐藏的字...
"build\Release\reveal_hidden.exe" "images\dark_scene.jpg" --out results
echo.
echo 处理完成：results\reveal.png 为最佳 gamma 结果，roi_compare.png 为文字区域放大对比。
pause
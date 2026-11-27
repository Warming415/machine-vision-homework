@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在检测 images\part.png 的最外侧长边 ...
"build\Release\edge_long_lines.exe" "images\part.png" --out results
echo.
echo 处理完成：results\long_lines.png 为标注图，long_lines_4x.png 为 4 倍放大图。
pause

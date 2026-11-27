@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在检测 images\part.png 上的 5 条结构线 ...
"build\Release\edge_detail.exe" "images\part.png" --out results
echo.
echo 处理完成：results\five_lines.png 为标注图，five_lines_4x.png 为 4 倍放大图。
pause

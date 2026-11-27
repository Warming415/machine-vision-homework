@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在检测 images\part.png 的全部边缘（含内部槽、孔）...
"build\Release\edge_detail.exe" "images\part.png" --out results
echo.
echo 处理完成：results\edges_inner.png 为标注图，edges_inner_4x.png 为 4 倍放大图。
pause

@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在摆正 images\book.png（木纹桌面上的蓝皮书）...
"build\Release\deskew_book.exe" "images\book.png" --out results
echo.
echo 处理完成：results\straightened.png 为摆正结果，compare.png 为 原图/掩膜/结果 对比。
pause

@echo off
chcp 65001 >nul
cd /d "%~dp0"
echo 正在摆正 images\photo.png ...
"build\Release\deskew_white.exe" "images\photo.png" --out results
echo.
echo 处理完成：results\straightened.png 为摆正结果，compare.png 为左右对比图。
pause

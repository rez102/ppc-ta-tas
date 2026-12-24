@echo off
setlocal
cd /d "%~dp0"
g++ -std=c++20 -Wall -Wextra -O2 -static -Isrc tests.cpp -o tests.exe || exit /b 1
.\tests.exe || exit /b 1
g++ -std=c++20 -Wall -Wextra -O2 -shared -static -Isrc src\tas_player.cpp -o puyo_esports_tas.dll || exit /b 1
g++ -std=c++20 -Wall -Wextra -O2 -static -municode src\inject.cpp -o inject.exe || exit /b 1
echo Build OK

# 0.9.7 is the last version for Qt 4; its generators need Python 2, those of 0.9.8 do not.
git -C "$WORK/src/telepathy-qt" archive telepathy-qt-0.9.8 tools | tar x -C src --exclude=CMakeLists.txt
# This Qt is built as C++98.
sed -i /std::initializer_list/d src/tools/qt-types-gen.py

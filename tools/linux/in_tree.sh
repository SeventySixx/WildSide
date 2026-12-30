#!/bin/sh
# The part of build_release.sh that runs inside the Ubuntu 22.04 tree, with the repository at /src; the CI runs it
# directly on an Ubuntu 22.04 runner.
set -eu
sdl=3.4.22
python_release=20261215
python=cpython-3.13.18+$python_release-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz
cmake_release=3.31.6  # the tree's own is older than libs/retrofx asks for
src=${SRC:-/src}  # the repository; the CI, which needs no tree, says where its own is
work=${WORK:-/work}
cache=$work/downloads
mkdir -p $cache

# fetch FILE URL SHA256
fetch() {
    [ -f "$cache/$1" ] || curl -sSfL -o "$cache/$1" "$2"
    echo "$3  $cache/$1" | sha256sum -c --quiet
}
fetch SDL3-$sdl.tar.gz https://github.com/libsdl-org/SDL/releases/download/release-$sdl/SDL3-$sdl.tar.gz \
    60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
fetch $python "https://github.com/astral-sh/python-build-standalone/releases/download/$python_release/$python" \
    ff74eb4cbfedf13968cb04545b4626bbcd1c05bf976f7dbaa625cb5143ef44b7
fetch appimagetool https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
fetch runtime https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

fetch cmake-$cmake_release.tar.gz \
    https://github.com/Kitware/CMake/releases/download/v$cmake_release/cmake-$cmake_release-linux-x86_64.tar.gz \
    5a1133ff103c71eb5120e2cc3de922733e7d8a26a98ae716397e8676adb367bf
[ -x $work/cmake-$cmake_release-linux-x86_64/bin/cmake ] || tar -xzf $cache/cmake-$cmake_release.tar.gz -C $work
export PATH=$work/cmake-$cmake_release-linux-x86_64/bin:$PATH

export CC=gcc-12 CXX=g++-12
rm -rf $work/build/CMakeCache.txt $work/build/CMakeFiles
if [ ! -f $work/sdl/lib/libSDL3.so ]; then
    rm -rf $work/SDL3-$sdl && tar -xzf $cache/SDL3-$sdl.tar.gz -C $work
    cmake -S $work/SDL3-$sdl -B $work/sdl-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$work/sdl \
        -DCMAKE_INSTALL_LIBDIR=lib -DSDL_TESTS=OFF
    cmake --build $work/sdl-build
    cmake --install $work/sdl-build
fi

cmake -S $src -B $work/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$work/sdl \
    -DWILDSIDE_STATIC_RUNTIME=ON
cmake --build $work/build --target wildside wildside-setup ws_tests
ctest --test-dir $work/build --output-on-failure

version=$(sed -n 's/^project(WildSide VERSION \([0-9.]*\).*/\1/p' $src/CMakeLists.txt)
name=WildSide-v$version-Linux-x64  # RecompLauncher picks by these words
out=$work/stage/$name
rm -rf $work/stage && mkdir -p "$out/converter" "$out/licenses" $src/dist
cp $work/build/wildside $work/build/wildside-setup "$out/"
strip "$out/wildside" "$out/wildside-setup"
cp -L $work/sdl/lib/libSDL3.so.0 "$out/"
cp $src/images/logo.png $src/images/icon.png $src/LICENSE $src/licenses.md $src/packaging/linux/README.txt \
    $src/packaging/recomplauncher.json "$out/"
cp $src/tools/convert_levels.py $src/tools/extract_*.py $src/tools/md_*.py "$out/converter/"
tar -xzf $cache/$python -C "$out"  # makes python/
rm -rf "$out"/python/include "$out"/python/share "$out"/python/lib/python3.13/test \
    "$out"/python/lib/python3.13/idlelib "$out"/python/lib/python3.13/tkinter "$out"/python/lib/python3.13/ensurepip \
    "$out"/python/lib/python3.13/site-packages/pip* "$out"/python/lib/tcl* "$out"/python/lib/tk* \
    "$out"/python/lib/itcl* "$out"/python/lib/thread*
# what a converter does not use: the library for embedding (the interpreter has its own), Tcl/Tk and the databases
rm -rf "$out"/python/lib/libpython*.so* "$out"/python/lib/libtcl* "$out"/python/lib/python3.13/sqlite3 \
    "$out"/python/lib/python3.13/dbm "$out"/python/lib/python3.13/turtledemo \
    "$out"/python/lib/python3.13/lib-dynload/_sqlite3* "$out"/python/lib/python3.13/lib-dynload/_dbm* \
    "$out"/python/lib/python3.13/lib-dynload/_gdbm* "$out"/python/lib/python3.13/lib-dynload/_tkinter*
find "$out/python" -name __pycache__ -type d -exec rm -rf {} +

# the licences of what is linked in or shipped
deps=$work/build/_deps
cp $deps/zlib-src/LICENSE "$out/licenses/zlib.txt"
cp $deps/bzip2-src/LICENSE "$out/licenses/bzip2.txt"
cp $deps/xz-src/COPYING.0BSD "$out/licenses/xz.txt"
cp $deps/libarchive-src/COPYING "$out/licenses/libarchive.txt"
cp $src/third_party/ymfm/LICENSE "$out/licenses/ymfm.txt"
cp $src/libs/retrofx/LICENSE "$out/licenses/retrofx.txt"
cp $work/SDL3-$sdl/LICENSE.txt "$out/licenses/SDL3.txt"
cp /usr/share/doc/gcc-12-base/copyright "$out/licenses/gcc-runtime.txt"
# The libraries inside the portable Python: texts taken from the "full" archive of the same release, for the modules
# left in the package (its PYTHON.json says who links what). Take them again when python_release changes.
cp $src/packaging/linux/licenses/python-*.txt "$out/licenses/"

tar -czf "$src/dist/$name.tar.gz" -C $work/stage $name

app=$work/stage/WildSide.AppDir
mkdir -p "$app/usr/bin"
cp -a "$out/." "$app/usr/bin/"
cp $src/packaging/linux/AppRun $src/packaging/linux/wildside.desktop "$app/"
chmod 755 "$app/AppRun"
cp $src/packaging/recomplauncher.json "$app/"  # RecompLauncher reads it from the root of the image
cp $src/images/icon.png "$app/wildside.png"
ln -s wildside.png "$app/.DirIcon"
chmod +x $cache/appimagetool
# unpacked rather than mounted, so that a build machine without FUSE can run it
ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 $cache/appimagetool --no-appstream --runtime-file $cache/runtime "$app" \
    "$src/dist/$name.AppImage"
echo "release: dist/$name.tar.gz dist/$name.AppImage"

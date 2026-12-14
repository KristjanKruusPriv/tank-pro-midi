#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build dist
fetch() {
  if [[ ! -d build/$1 ]]; then
    git init -q "build/$1"
    git -C "build/$1" fetch --quiet --depth 1 "https://github.com/$2.git" "$3"
    git -C "build/$1" checkout --quiet --detach FETCH_HEAD
  fi
  test "$(git -C "build/$1" rev-parse HEAD)" = "$3"
}
fetch clap-sdk free-audio/clap e0657772aac32bb40ab383d9bc2e342ee77aab6a
fetch json-sdk nlohmann/json 55f93686c01528224f448c19128836e7df245f72
fetch rtmidi thestk/rtmidi 1e5b49925aa60065db52de44c366d446a902547b
python3 plugin/generate_catalog.py
python3 - <<'PY'
from pathlib import Path
with open('build/artwork.h','w') as f:
    for i,name in enumerate('wah fx1 fx2 drive nam cab eq mod delay reverb'.split()):
        data=Path(f'desktop/assets/{name}.png').read_bytes()
        print(f'static const unsigned char asset{i}[]={{',file=f)
        for j in range(0,len(data),128):print(','.join(map(str,data[j:j+128]))+',',file=f)
        print('};',file=f)
    print('static const unsigned char* art[]={'+','.join(f'asset{i}' for i in range(10))+'};',file=f)
    print('static constexpr size_t artLen[]={'+','.join(f'sizeof(asset{i})' for i in range(10))+'};',file=f)
PY
flags=(-std=c++17 -O2 -fPIC -fvisibility=hidden -Ibuild/clap-sdk/include -Ibuild/rtmidi -pthread)
if [[ $(uname) = Darwin ]]; then
  flags+=(-arch x86_64 -arch arm64 -mmacosx-version-min=11.0 -D__MACOSX_CORE__)
  lang=(-x objective-c++ -fobjc-arc)
  libs=(-framework Cocoa -framework CoreMIDI -framework CoreFoundation -framework CoreAudio)
  target=dist/TankProMIDI.clap/Contents
  mkdir -p "$target/MacOS"
  cat > "$target/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>TankProMIDI</string>
<key>CFBundleIdentifier</key><string>com.kristjankruuspriv.tank-pro-midi</string>
<key>CFBundleName</key><string>Tank Pro MIDI</string>
<key>CFBundlePackageType</key><string>BNDL</string>
<key>CFBundleShortVersionString</key><string>2.0.1</string>
<key>CFBundleVersion</key><string>2.0.1</string>
</dict></plist>
PLIST
  binary="$target/MacOS/TankProMIDI"
  shared=(-bundle)
else
  flags+=(-D__LINUX_ALSA__ $(pkg-config --cflags cairo x11 alsa))
  lang=()
  libs=($(pkg-config --libs cairo x11 alsa) -ldl)
  binary=dist/TankProMIDI.clap
  shared=(-shared -Wl,--no-undefined)
fi
c++ "${flags[@]}" -c build/rtmidi/RtMidi.cpp -o build/midi.o
c++ "${flags[@]}" "${lang[@]}" -c plugin/tank_midi.cpp -o build/plugin.o
c++ "${flags[@]}" "${shared[@]}" build/plugin.o build/midi.o "${libs[@]}" -o "$binary"
if [[ $(uname) = Darwin ]]; then
  plutil -lint "$target/Info.plist"
  lipo "$binary" -verify_arch x86_64 arm64
  codesign --force --sign - dist/TankProMIDI.clap
  codesign --verify --strict dist/TankProMIDI.clap
fi
c++ "${flags[@]}" "${lang[@]}" -c plugin/test.cpp -o build/test.o
c++ "${flags[@]}" build/test.o build/midi.o "${libs[@]}" -o build/test
build/test
file "$binary"

# SF2Palette のビルド

公開バイナリを再現する場合は [Windows x64 配布用ビルド](RELEASING.md) を使う。

## 開発環境

Windows x64 で Visual Studio の「C++ によるデスクトップ開発」ワークロードを使い、MSVC x64 と Windows SDK を用意する。CMake 3.24 以上と Ninja が必要。

初回の構成時に JUCE 8.0.12 と FluidSynth 2.4.8 を GitHub から取得する。

## VST3 のビルド

「x64 Native Tools Command Prompt」を開き、リポジトリのルートで実行する。

```cmd
cmake -S . -B build/ninja -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/ninja --target SoundFontMCP_VST3
```

生成先は `build/ninja/SoundFontMCP_artefacts/Release/VST3/SF2Palette.vst3`。FluidSynth の DLL もこのフォルダーに入る。DAW への導入は [README のインストール手順](../README.md#インストール) を参照。

## テスト

演奏補正の単体テストを実行する。

```cmd
cmake --build build/ninja --target PerformanceShaperTests
ctest --test-dir build/ninja --output-on-failure
```

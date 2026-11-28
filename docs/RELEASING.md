# Windows x64 配布用ビルド

ビルド済みプラグインと対応ソースを同じリリースページで提供する。対応ソースZIPにはSF2Paletteのソース、ビルド手順、JUCE 8.0.12とランタイムに使用したライブラリのソースを含む。

## 対応ソースからビルド

Windows x64で Visual Studio の C++ デスクトップ開発、PowerShell 7、CMake 3.24以上、Ninjaを用意する。x64 Native Tools Command Promptから、展開した対応ソースのルートで実行する。CMakeとNinjaはPATHに追加する。

```powershell
pwsh -NoProfile -File packaging/build-release.ps1
```

`vendor` 内のソースアーカイブをハッシュで照合し、そこから依存DLLとVST3をビルドする。ソースアーカイブに含めたFluidSynth 2.6.3は、リリースビルドに不要な上流テスト用 `.sf2`、`.sf3`、`.dls` を除いたもの。ビルドに使う上流のコードはそのまま収録している。libsndfileはVorbis対応を有効、MPEG対応を無効にしてビルドする。プラグインは音声出力をDAWに任せるため、FluidSynthのSDL3ドライバーは無効。

出力は `build/sf2palette-release/plugin/SoundFontMCP_artefacts/Release/VST3/SF2Palette.vst3`。互換性のある改変版DLLを利用する場合は、DAWを閉じてから `Contents/x86_64-win` 内の同名DLLを差し替える。

## 配布物を公開

同じリリースページに `SF2Palette-<version>-Windows-x64.zip` と `SF2Palette-<version>-Corresponding-Source.zip` をアップロードし、ソースを無償でダウンロードできるようにする。版を更新するときも、各バイナリに対応するソースを同じページから入手できるようにする。

バイナリZIPには `LICENSE`、`LICENSES`、`THIRD_PARTY_NOTICES.txt`、`CORRESPONDING-SOURCE.txt` を含める。対応ソースの再圧縮時は各依存ソースの著作権・許諾表示を保持する。上流URLとSHA-256は [release-sources.json](../packaging/release-sources.json) に記録している。

メンテナーがGit作業ツリーから配布ZIPを作る場合は、上記のビルドに使ったアーカイブを `--archives` に指定する。FluidSynthには対応ソースZIPと同じテスト用音源を除いたアーカイブを使う。Python 3.11以上で実行する。

```powershell
python packaging/package-release.py --archives vendor --version 0.1.0
```

# SoundFont MCP

SoundFont（SF2 / SF3）を読み込み、REAPERのMIDIトラックから演奏できる Windows 11 x64 向けVST3音源。

- インスタンスごとに1つのSoundFontを読み込み、ステレオで出力する。
- ノート、ベロシティ、サステインペダル（CC64）、ピッチベンド、基本的なMIDI CCに対応する。
- 音色を名前やBank / Programで検索し、一覧から選べる。
- SoundFontのパスと選択した音色をREAPERプロジェクトに保存する。

## REAPERで音を鳴らす

`SoundFont MCP.vst3` フォルダーを丸ごと `C:\Program Files\Common Files\VST3` に配置し、REAPERのVSTプラグインを再スキャンする。ビルドする場合は下記の手順を使う。

1. トラックの **FX** から **VST3i: SoundFont MCP** を追加する。
2. プラグインの **Browse...** を押し、SF2またはSF3ファイルを選ぶ。
3. **Ready** が表示されたら、そのトラックのMIDIアイテムを再生する。

読み込み直後は Bank 0 / Program 0 を優先し、収録されていなければ Bank / Program の組が最小の音色を選ぶ。**Search presets...** で絞り込み、一覧から音色を選べる。表示番号は0始まりで、MIDIチャンネル1〜16に同じ音色が適用される。

保存したプロジェクトで **Load failed** と表示された場合は **Browse...** からファイルを選び直し、プロジェクトを保存する。SoundFontの実体は元のファイルに置いたまま使う。

## ソースからビルドする

Visual Studioの **C++によるデスクトップ開発** ワークロード（MSVC x64、Windows SDK、CMake）とCMake 3.24以上を使用する。初回構成時に固定版の依存ライブラリをGitHubから取得する。

Visual Studioの **x64 Native Tools Command Prompt** で次を実行する。

```cmd
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target SoundFontMCP_VST3
```

生成先は `build/SoundFontMCP_artefacts/Release/VST3/SoundFont MCP.vst3`。バンドル内のFluidSynth用DLLも配置に必要となる。

## ライセンス

本プロジェクトは [GNU Affero General Public License v3.0 only](LICENSE) で提供する。SoundFontは利用者が用意し、各ファイルのライセンスに従う。

| 依存ライブラリ | 採用版とライセンス |
| --- | --- |
| JUCE | 8.0.12。AGPLv3を選択。[JUCEのライセンス](https://github.com/juce-framework/JUCE/blob/8.0.12/LICENSE.md) |
| VST3 SDK | JUCE 8.0.12同梱版。MIT。[SDKのライセンス](https://github.com/juce-framework/JUCE/blob/8.0.12/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt) |
| FluidSynth | 2.4.8のWindows x64公式DLL。LGPL-2.1-or-later。[対応ソースとライセンス](https://github.com/FluidSynth/fluidsynth/tree/v2.4.8) |

FluidSynthは動的リンクし、VST3バンドル内のDLLを互換版に交換できる。バイナリを再配布する場合は、本プロジェクトの対応ソースと、同梱するランタイム（FluidSynth、GLib、libinstpatch、GNU gettext、SDL、libsndfileおよびそれらに組み込まれた依存物）のライセンス通知・対応ソースを、採用版の配布条件に従って提供する。[FluidSynth 2.4.8の公式配布物](https://github.com/FluidSynth/fluidsynth/releases/tag/v2.4.8)

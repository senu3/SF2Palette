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

## MCPから音色を操作する

WindowsでPython 3.11以上を使う。ソースのルートで依存を準備する。

```powershell
uv sync --project mcp-server --locked
```

MCPクライアントにstdioサーバーを登録する。例中のパスは実際のチェックアウト先に置き換える。

```json
{
  "mcpServers": {
    "soundfont": {
      "command": "C:/path/to/soundfont-VSTi/mcp-server/.venv/Scripts/python.exe",
      "args": ["C:/path/to/soundfont-VSTi/mcp-server/server.py"]
    }
  }
}
```

1. REAPERのトラックにSoundFont MCPを追加する。
2. `list_instances` で対象のIDを確認する。プラグインの **Copy ID** からも取得できる。
3. `get_presets` で音色を確認し、`select_preset` にIDとBank / Programを渡す。

`preset_applied` は音声処理が音色変更を反映すると `true` になる。停止中のDAWは次の再生まで処理を保留することがある。`load_soundfont` は読み込みを受け付けた時点で応答する。`get_current_state` の `loading` と `error` で結果を確認できる。

GUIの **MCP: Available** はローカル操作を受け付ける状態、**MCP: Active** は直近5秒以内にリクエストを受けた状態を示す。VST3は同じWindowsユーザーからのローカル接続を受け付ける。名前付きパイプはインスタンスの終了とともに閉じ、IDは起動ごとに変わる。

## 演奏補正を使う

右側の **Auto feel** で演奏補正を調節する。0%では値欄にOffと表示し、Auto feel previewのグラフが灰色になる（初期値）。**Brightness** はフィルターの明るさ、**Release** は消音後の減衰時間、**Volume** は出力音量を調整する。この3つはAuto feelが0でも有効。各ノブはダブルクリックで初期値に戻る。補正は再生時に適用され、REAPERのMIDIアイテムは書き換えない。Brightness・Release・VolumeはSoundFontのフルパス、Bank、Programの組み合わせごとにプロジェクト内で記憶する。初めて選ぶ音色は原音・0 dB。Auto feelはインスタンス全体で共通。

| 音色 | 補正 |
| --- | --- |
| ピアノ | 打鍵の強さを保ち、同時打鍵の和音にペダルを補う。次の打鍵で踏み替え、離鍵後の保持時間はAuto feelに応じて最大300 ms |
| 弦楽器 | 音が重なるか間隔が短いとき、近い音程への移行のアタックを弱める |
| 管楽器 | 休符後の入りを強め、短い間隔の近い音程への移行を弱める |
| ギター | 同時打鍵の和音を最大14 msずらす。通常は上下交互。離鍵から0.5秒を超える休止後は低音から始める |

弦・管は同時打鍵の和音に単音用の補正をかけない。

音色名とGMのBank 0 / Programから補正を選ぶ。分類できない音色は元の演奏で鳴る。ピアノではCC64を受けたチャンネルを手動優先に切り替え、エンジンのリセットまで自動ペダルを止める。フレーズは直前の演奏から判断するため先読みは不要。

## ソースからビルドする

Visual Studioの **C++によるデスクトップ開発** ワークロード（MSVC x64、Windows SDK、CMake）とCMake 3.24以上を使用する。初回構成時に固定版の依存ライブラリをGitHubから取得する。

Visual Studioの **x64 Native Tools Command Prompt** で次を実行する。

```cmd
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target SoundFontMCP_VST3
```

生成先は `build/SoundFontMCP_artefacts/Release/VST3/SoundFont MCP.vst3`。バンドル内のFluidSynth用DLLも配置に必要となる。

演奏補正の単体テストは `cmake --build build --target PerformanceShaperTests` の後に `ctest --test-dir build --output-on-failure` で実行できる。

## ライセンス

本プロジェクトは [GNU Affero General Public License v3.0 only](LICENSE) で提供する。SoundFontは利用者が用意し、各ファイルのライセンスに従う。

| 依存ライブラリ | 採用版とライセンス |
| --- | --- |
| JUCE | 8.0.12。AGPLv3を選択。[JUCEのライセンス](https://github.com/juce-framework/JUCE/blob/8.0.12/LICENSE.md) |
| VST3 SDK | JUCE 8.0.12同梱版。MIT。[SDKのライセンス](https://github.com/juce-framework/JUCE/blob/8.0.12/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt) |
| FluidSynth | 2.4.8のWindows x64公式DLL。LGPL-2.1-or-later。[対応ソースとライセンス](https://github.com/FluidSynth/fluidsynth/tree/v2.4.8) |
| MCP Python SDK | 1.29.1。MIT。[ソースとライセンス](https://github.com/modelcontextprotocol/python-sdk/tree/v1.29.1) |
| pywin32 | 311。PSF。[ソースとライセンス](https://github.com/mhammond/pywin32/tree/b311) |

FluidSynthは動的リンクし、VST3バンドル内のDLLを互換版に交換できる。バイナリを再配布する場合は、本プロジェクトの対応ソースと、同梱するランタイム（FluidSynth、GLib、libinstpatch、GNU gettext、SDL、libsndfileおよびそれらに組み込まれた依存物）のライセンス通知・対応ソースを、採用版の配布条件に従って提供する。[FluidSynth 2.4.8の公式配布物](https://github.com/FluidSynth/fluidsynth/releases/tag/v2.4.8)

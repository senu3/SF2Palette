# SoundFont MCP

SoundFont MCP は SoundFont（SF2 / SF3）を読み込んで MIDI で演奏できるオープンソースの VST3 音源。JUCE で開発している。

## 主な機能

- SoundFont に収録された音色を名前や Bank / Program で検索し、試聴できる。
- 音色ごとに明るさ、音量、エンベロープを調整できる。SoundFont のパスと音色設定は DAW のプロジェクトに保存される。
- 演奏補正はピアノのペダル補助などを再生時に加える。初期値はオフで、有効にしても元の MIDI データはそのまま残る。

## 動作環境

Windows x64 と VST3 音源を読み込める DAW が必要。演奏に使う SoundFont（`.sf2` または `.sf3`）は別途用意する。

## ダウンロード

ダウンロードページで ZIP 形式の配布物を公開予定。

## インストール

1. 配布 ZIP を展開する。
2. `SoundFont MCP.vst3` フォルダーを丸ごと `C:\Program Files\Common Files\VST3` にコピーする。
3. DAW で VST プラグインを再スキャンする。

## REAPER で音を鳴らす

1. MIDI アイテムのあるトラックの FX 一覧で「SoundFont MCP」を検索し、VST3i を追加する。
2. プラグインの「Browse...」で SoundFont を開く。
3. 音色の一覧が表示されたら MIDI アイテムを再生する。

保存済みのプロジェクトを開いたときに SoundFont が見つからない場合は「Locate...」でファイルを選び直し、プロジェクトを保存する。

## 関連文書

- MCP サーバーの登録と音色の操作は [AI エージェント向け簡易説明書](docs/AI_AGENT_GUIDE.md) を参照。
- ソースからのビルドとテストは [開発者向けビルド手順](docs/BUILDING.md) を参照。

## ライセンス

本プロジェクトは [GNU Affero General Public License v3.0 only](LICENSE) で提供する。SoundFont の利用条件は各ファイルのライセンスを参照。

# SF2Palette

SF2Palette は SoundFont（SF2 / SF3）を読み込んで MIDI で演奏できるオープンソースの VST3 音源です。

## 主な機能

- SoundFont に収録された音色を検索
- ADSRエンベロープの調整
- ピアノ・弦楽器・管楽器・ギターの自動演奏補正機能つき

MCPサーバーを公開しているため、AIエージェントに操作を任せられます。


## ダウンロード

ダウンロードページで ZIP 形式の配布物を公開予定。

## インストール

配布 ZIP を展開して、`SF2Palette.vst3` フォルダーを丸ごと `C:\Program Files\Common Files\VST3` にコピーしてください。

REAPER等の主要DAWで、トラックのFX一覧から「SF2Palette」を選択してください。

## 関連文書

- MCP サーバーの登録と音色の操作は [AI エージェント向け簡易説明書](docs/AI_AGENT_GUIDE.md) を参照。
- ソースからのビルドとテストは [開発者向けビルド手順](docs/BUILDING.md) を参照。
- 配布版に対応するソースのビルドと同梱ライセンスは [Windows x64 配布用ビルド](docs/RELEASING.md) を参照。

## ライセンス

本プロジェクトは [GNU Affero General Public License v3.0 only](LICENSE) で提供します。SoundFont の利用条件は各ファイルのライセンスを参照。

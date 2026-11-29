# SF2Palette

SF2Palette は SoundFont（SF2 / SF3）を読み込んで MIDI で演奏できるオープンソースの VST3 音源です。

## 主な機能

- SoundFont 読み込み（RIFFサイズ不一致時も補正して読み込み）
- AIエージェントによる操作（ローカルAPI、MCPサーバー対応）
- ADSRエンベロープの調整
- ピアノ・弦楽器・管楽器・ギターの自動演奏補正機能つき


## ダウンロード

ダウンロードページで ZIP 形式の配布物を公開予定。

## インストール

配布 ZIP を展開して、`SF2Palette.vst3` フォルダーを丸ごと `C:\Program Files\Common Files\VST3` にコピーしてください。

REAPER等の主要DAWで、トラックのFX一覧から「SF2Palette」を選択してください。

## MCP サーバーを登録する

MCPを用いて操作する場合は、Python 3.11 以上と `uv` がある環境で、以下のコマンドをリポジトリのルートフォルダで実行してください。

```powershell
uv sync --project mcp-server --locked
```
[AI エージェント向け簡易説明書](docs/AI_AGENT_GUIDE.md) をAIに渡すとスムーズに進みます。

MCP未登録でもローカルAPIからある程度操作は可能です。

## ライセンス

本プロジェクトは [GNU Affero General Public License v3.0 only](LICENSE) で提供します。

- 配布版に対応するソースのビルドと同梱ライセンスは [Windows x64 配布用ビルド](docs/RELEASING.md) を参照。
- ソースからのビルドとテストは [開発者向けビルド手順](docs/BUILDING.md) を参照。

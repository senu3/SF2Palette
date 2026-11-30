# SF2Palette

SF2Palette は SoundFont（SF2 / SF3）を読み込んで MIDI で演奏できるオープンソースの VST3 音源です。

[![Download](https://img.shields.io/static/v1?label=Download&message=Latest&color=0078D4&style=for-the-badge&logo=github&logoColor=white)](https://github.com/senu3/SF2Palette/releases/tag/v0.1.0)

<img width="952" height="538" alt="image" src="https://github.com/user-attachments/assets/352fe315-0c0e-441a-a56c-6d2c0af12ca6" />
<img width="954" height="550" alt="image" src="https://github.com/user-attachments/assets/e49523c6-aceb-425c-a30b-f9998996c4b0" />

  
- SoundFont 読み込み（RIFFサイズ不一致時もエラー落ちしない）
- AIエージェントが操作可能
- ADSRエンベロープのドラッグ調整
- ベタ打ちMIDI向けピアノ・弦楽器・管楽器・ギターの演奏補正機能つき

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

## AIエージェントへの指示例
- トラック1を「Grand Pianos.sf2」の最初のピアノに変えて。トラック2は2番目のピアノにして。
- 今読み込んでいるSoundFontから Strings を含む音色を探して、候補を3つ教えて。
- 今の音色のReleaseを基準から+40%にして、一度試聴して。

## ライセンス

本プロジェクトは [GNU Affero General Public License v3.0 only](LICENSE) で提供します。

- 配布版に対応するソースのビルドと同梱ライセンスは [Windows x64 配布用ビルド](docs/RELEASING.md) を参照。
- ソースからのビルドとテストは [開発者向けビルド手順](docs/BUILDING.md) を参照。

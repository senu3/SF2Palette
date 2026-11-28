# SoundFont MCP の AI エージェント向け簡易説明書

MCP サーバーは DAW に読み込まれた SoundFont MCP を Windows の名前付きパイプ経由で操作する。DAW とサーバーは同じ PC で同じ Windows ユーザーとして実行する。プラグインの導入は [README](../README.md) を参照。

## MCP サーバーを登録する

Python 3.11 以上と `uv` を用意し、リポジトリのルートで実行する。

```powershell
uv sync --project mcp-server --locked
```

MCP クライアントに stdio サーバーとして登録する。次は `mcpServers` 形式の例。パスは実際のリポジトリの絶対パスに置き換える。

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

## 音色を選ぶ

1. `list_instances` を呼び、操作する `instance_id` を特定する。対象を絞れない場合は対象トラックのプラグインにある **Copy ID** の値を照合する。DAW がインスタンスを作り直すと ID が変わるため取り直す。
2. SoundFont の読み込みが必要なら `load_soundfont` に `instance_id` と SF2 / SF3 ファイルのローカルドライブ上の絶対パス `file_path` を渡す。受け付け後は `get_current_state` で `loading` が `false`、`error` が空、`soundfont` が目的のファイル名であることを確認する。
3. `get_presets` で候補を取得し、目的の音色の `bank` と `program` を `select_preset` に渡す。Bank / Program は返ってきた 0 始まりの値を使う。
4. `preset_applied: true` で音声処理への反映を確認する。DAW が停止中の場合は反映が次の再生まで保留されることがある。再生後に `get_current_state` で選んだ音色と `preset_applied` を確認する。

## 操作に使うツール

| 用途 | ツールと引数 |
| --- | --- |
| インスタンスの一覧 | `list_instances()` |
| 読み込み・選択・設定の確認 | `get_current_state(instance_id)` |
| 音色の検索 | `get_presets(instance_id)`。任意で `query`（名前の部分一致）、`bank`、`drum_kit` を指定 |
| SoundFont の読み込み | `load_soundfont(instance_id, file_path)` |
| 音色の選択 | `select_preset(instance_id, bank, program)` |
| 設定の変更 | `set_performance_settings(instance_id, selection_id, ...)`。変更する項目を 1 つ以上指定 |
| 選択中の音色を 1 回試聴 | `audition_preset(instance_id, selection_id)`。発音には DAW の音声処理が必要 |

設定変更と試聴には `get_current_state` または `select_preset` が返した対象音色の `selection_id` を使う。選択が変わったというエラーが返ったら状態を読み直し、意図した音色か確認してから再試行する。

| 設定 | 指定できる値 |
| --- | --- |
| 補正の強さ `auto_feel`（画面の **Assist Amount**） | 整数 0〜100。0 で補正オフ。インスタンス全体に適用 |
| 補正の種類 `profile` | `auto`、`none`（画面の **Assist: Off**）、`piano`、`strings`、`winds`、`guitar` |
| 音色とエンベロープの調整 `brightness`、`attack`、`decay`、`sustain`、`release` | 整数 −100〜100。0 が基準 |
| 出力音量 `volume_db` | 整数 −24〜+12 dB |

`auto_feel` 以外の設定は音色ごとに記憶される。変更後は `get_current_state` の `saved_settings` で保存値を確認する。再生時は DAW のオートメーションが優先されるため、実際に適用される値は `effective_settings` で確認する。

ツールの定義は [mcp-server/server.py](../mcp-server/server.py) を参照。

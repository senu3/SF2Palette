# SF2Palette MCP Server の使い方

SF2Palette MCP Server は DAW に読み込まれた SF2Palette を Windows の名前付きパイプ経由で操作する。DAW とサーバーは同じ PC で同じ Windows ユーザーとして実行する。プラグインの導入は [README](../README.md) を参照。

## MCP サーバーを登録する

Python 3.11 以上と `uv` を用意し、リポジトリのルートで実行する。

```powershell
uv sync --project mcp-server --locked
```

MCP クライアントに stdio サーバーとして登録する。次は `mcpServers` 形式の例。パスは実際のリポジトリの絶対パスに置き換える。

```json
{
  "mcpServers": {
    "sf2palette": {
      "command": "C:/path/to/SF2Palette/mcp-server/.venv/Scripts/python.exe",
      "args": ["C:/path/to/SF2Palette/mcp-server/server.py"]
    }
  }
}
```

登録後はクライアントを再接続し、AIから `sf2palette` の `list_instances` を呼べることを確認する。DAWでSF2Paletteを開くと応答の `instances` に対象が現れる。ツール自体が見つからない場合は登録内容とサーバーの起動ログを確認する。

## 音色を選ぶ

DAWでSF2Paletteを検出したら、SoundFontと音色の操作には専用の `sf2palette` ツールを使う。読み込み結果は応答で確認できる。

1. REAPER では対象トラックの FX を選び、下記のヘルパーでその FX の instance_id を取得する。同一トラックに複数ある場合は FX スロットまたは FX GUID で区別する。対象 FX を特定できない場合だけ操作前に確認する。他の DAW や旧版では対象 FX の **Copy ID** を使う。
2. `load_soundfont(instance_id, file_path)` にローカルドライブの絶対パスを渡す。既定で最大5秒を目安に待機し、`load_status` が `ready` なら応答の `file_path` と `preset` で結果を確認できる。`loading` の場合は再送せず `get_current_state` で同じ `load_id` の `loading` が false になったら `error` と `file_path` を確認する。`failed` は失敗、`superseded` は別の読み込みへの置き換えを表す。待機時間は `timeout_seconds`（0〜30秒）で変更でき、`wait=false` なら受付時に戻る。
3. `get_presets` で候補を取得し、目的の音色の `bank` と `program` を `select_preset` に渡す。Bank / Program は返ってきた 0 始まりの値を使う。
4. `preset_applied: true` で音声処理への反映を確認する。DAW が停止中の場合は反映が次の再生まで保留されることがある。再生後に `get_current_state` で選んだ音色と `preset_applied` を確認する。

### REAPER のトラックと FX を指定する

ReaScript を実行できる連携では、次の Lua で現在のプロジェクトのトラック1・先頭 FX の ID を取得できる。パスは登録時のサーバーフォルダーに合わせる。[照合用ヘルパー](../mcp-server/reaper_instance_id.lua)

```lua
local resolve = dofile([[C:/path/to/SF2Palette/mcp-server/reaper_instance_id.lua]])
local track = reaper.GetTrack(0, 0) -- トラック1
local instance_id = assert(resolve(track, 0)) -- FXスロット1
return instance_id
```

取得した ID をそのまま MCP の操作に渡す。トラック名・音色名・列挙順で推測する必要はない。プロジェクトを開き直した場合や FX を作り直した場合は再取得する。ヘルパーはオンラインの FX から現在の状態を読み取る。保存済み RPP の ID は照合に使わない。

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
| 補正の種類 `profile` | `auto`、`none`（画面の **Assist: Off**）、`piano`、`strings`、`winds`、`guitar`、`synth_lead`（発音直後のフィルター変化） |
| 音色とエンベロープの調整 `brightness`、`attack`、`decay`、`sustain`、`release` | 整数 −100〜100。0 が基準 |
| 出力音量 `volume_db` | 整数 −24〜+12 dB |

`auto_feel` 以外の設定は音色ごとに記憶される。変更後は `get_current_state` の `saved_settings` で保存値を確認する。再生時は DAW のオートメーションが優先されるため、実際に適用される値は `effective_settings` で確認する。

ツールの定義は [mcp-server/server.py](../mcp-server/server.py) を参照。

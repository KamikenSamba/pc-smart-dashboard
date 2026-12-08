# Windowsショートカット

ファームウェアの `SHORTCUT` タブを開くと、1ページに4列×3行のボタンが表示されます。テーマ、明るさ、ナイトモード、既存のタッチ校正がこの画面にも適用されます。

## 設定と起動

リポジトリ直下でPowerShellを開き、[Windowsの監視セットアップ](../README.md#windowsで監視を始める)とUSB接続設定を済ませます。ローカルJSONを作成して、必要なボタンと割り当てを編集します。

```powershell
if (-not (Test-Path .\pc\shortcuts.local.json)) {
    Copy-Item .\pc\shortcuts.example.json .\pc\shortcuts.local.json
}
.\pc\Start-Dashboard.ps1 --shortcuts .\pc\shortcuts.local.json
```

接続設定は従来どおり `pc/dashboard.local.json` を使います。明示的に選ぶ場合は `--config` または `--port`、`--usb-serial`、`--usb-location` を併用できます。`--shortcuts` を省略すると通常のCPU・RAM監視で動作します。起動中のモニターを `Ctrl+C` で停止してから、設定を編集して起動し直します。COMポートはモニターが所有するので、シリアル端末は閉じておきます。

### HOMEの割り当てとページ名

`home` は左から最大4つのショートカットIDを並べる任意項目です。`pages` で定義済みのIDを指定し、空欄には `null` を使います。HOMEのボタンはSHORTCUTを開く前でも使えます。通信と設定の受信が完了するまでは操作できません。

`home` を省略すると、Discord設定例のIDを持つボタンが `Mic Mute`、`Deafen`、`Vol -`、`Vol +` の順で割り当てられます。該当するIDがない枠は空欄です。すでに保存した `home` を優先します。

`page_names` はページ順に名前を並べる任意項目です。`pages` と同じ数の要素を設定し、未命名のページには `null` を使います。名前は1〜16文字の半角英数字、空白、`. _ + & ( ) / ! -` に対応します。既存の `pages` だけのJSONも使用できます。

次は `pc/shortcuts.example.json` に追記できる設定例です。`pages` の配列はそのまま保持します。

```json
"home": ["mute", "volume_down", "volume_up", null],
"page_names": ["GENERAL", "MEDIA"]
```

HOMEのボタンに表示される `OK` は操作結果を示します。DiscordでミュートされたかはDiscordの画面で確認してください。

### JSONの項目

[設定例](../pc/shortcuts.example.json)の `pages` は1〜8ページで、各ページに最大12スロットを上段左から右への順に並べます。`null` を置くと空欄になります。

| キー | 内容 |
| --- | --- |
| `id` | 全ページで一意なID。1〜16文字の半角英数字、`_`、`-`。 |
| `label` | LCD用の1〜12文字。半角英数字、空白、`. _ + & ( ) / ! -`。 |
| `icon` | `app`、`web`、`key`、`volume`、`mute`、`play`、`next`、`previous`、`lock`。 |
| `color` | `#RRGGBB` のアクセント色。 |
| `action` | `type` と、下表で指定された場合の追加項目。 |

| `action.type` | 追加項目と動作 |
| --- | --- |
| `app` | `path` にローカルの絶対 `.exe` パス。`%WINDIR%` などの環境変数を使えます。 |
| `web` | `url` に `https://` または `http://` のURL。既定ブラウザーで開きます。 |
| `keys` | `keys` は `["CTRL", "SHIFT", "A"]` のように修飾キーの後に主キー1個を並べたJSON配列です。修飾キーは `CTRL`、`SHIFT`、`ALT`、`WIN`。主キーには英数字、F1〜F24、方向キー、`ENTER`、`ESC`、`TAB`、`SPACE`、`BACKSPACE`、`DELETE`、`HOME`、`END`、`PAGEUP`、`PAGEDOWN` が使えます。 |
| `volume_up`、`volume_down`、`mute` | 音量を増減、またはミュートします。 |
| `play_pause`、`next`、`previous` | 対応する再生アプリへメディアキーを送ります。 |
| `lock` | タップで `HOLD TO RUN` を表示し、約0.9秒の長押しでWindowsのロックを要求します。`WIN` + `L` の割り当ては `lock` を使います。 |

実行対象は設定済みのIDで引きます。ESP32が送るのはID、要求ID、接続識別子、長押しの有無です。アプリ起動は設定済みの実行ファイルを引数配列で直接起動します。キー操作は対話型デスクトップ上のフォーカス先に届き、対象アプリとWindowsの権限に依存します。キー操作やロックの `OK` は、Windowsが入力やロック要求を受理したことを示します。Discordなどの実行結果は、対象アプリの画面で確認してください。 キーボードショートカットは左側の修飾キーとスキャンコードを使用し、キーを順に押してから解放します。[SendInput](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput) · [LockWorkStation](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-lockworkstation)

## Discordの設定

[Discord専用ページの設定例](../pc/shortcuts.discord.example.json)をそのまま試す場合は、既存の監視を終了し、リポジトリ直下で実行します。

```powershell
.\pc\Start-Dashboard.ps1 --shortcuts .\pc\shortcuts.discord.example.json
```

既存のショートカットに追加する場合は、設定例の `pages` の先頭要素を、自分の設定の `pages` に新しい1ページとして追加します。ページ内のボタンIDは他のページと重複しないようにします。

`Discord` ボタンは、設定例の `%LOCALAPPDATA%\Discord\Discord.exe` を起動します。異なる場所にインストールした場合は、スタートメニューのショートカットから実行ファイルを確認し、手元のJSONの `action.path` に指定します。`Vol -` と `Vol +` はWindowsのシステム音量を操作します。

Discordデスクトップ版で、**ユーザー設定 → キー割り当て（キーバインド）**を開きます。アクションを1つずつ追加し、キーの記録欄で下の組み合わせを押します。登録後は設定画面を閉じます。 [Discordのカスタムキー設定](https://discord.com/blog/how-to-use-keyboard-shortcuts-on-discord-create-custom-keybinds) · [日本語のキーバインドヘルプ](https://support.discord.com/hc/ja/articles/217083547)

| LCDのボタン | Discordの設定項目 | キー |
| --- | --- | --- |
| `Mic Mute` | ミュート切り替え | `Ctrl + Alt + Shift + F7` |
| `Deafen` | スピーカーミュート切り替え | `Ctrl + Alt + Shift + F8` |
| `Disconnect` | ボイスチャンネルから切断 | `Ctrl + Alt + Shift + F9` |
| `Overlay` | オーバーレイ切り替え | `Ctrl + Alt + Shift + F10` |

`Deafen` は受信音とマイクの両方をミュートします。オーバーレイは、Discordでゲームオーバーレイを有効にした状態で対応ゲーム内から確認します。 [ゲームオーバーレイの設定](https://support.discord.com/hc/ja/articles/217659737)

## USBシリアル通信

115200 bpsの改行区切りJSONです。CPU・RAMのフレームは従来どおり `{"cpu":25,"ram":40}` です。ESP32の `shortcut_hello` を受けてからPCが接続識別子を含む `shortcut_offer` を送ります。ページデータは、要求されたページのボタンと完了通知を分けて送信します。`shortcut_press` の要求IDは `shortcut_result` に含まれます。操作は1件ずつ実行し、結果待ちでテレメトリーの送信を止めません。重複ID、未設定ID、古い接続の要求を拒否し、結果が届かなかった操作を自動再送しません。

## 実機確認

1. [書き込み手順](../README.md#ファームウェアのビルドと書き込み)に従い、候補コミットの `esp32dev_diagnostics` を対象機器へ書き込みます。保存済みの4点校正を使い、HOME、STATUS、SHORTCUT、SETTINGSを順に開きます。校正が必要な場合はHOMEを長押しします。
2. 先に `--shortcuts` を付けずに監視を起動し、HOMEが更新され、SHORTCUTが `SHORTCUTS OFFLINE` になることを確認します。監視を終了し、上記のコマンドでショートカットを有効にします。SHORTCUTを開く前にHOMEの割り当て済みボタンを試します。続いてページを移動し、カテゴリ名とボタンの内容がJSONと一致することを確認します。
3. アプリ、Web、キー入力、音量増減、ミュート、メディア再生・一時停止・次曲・前曲を各1回操作します。ボタンとフッターに結果が出て、Windows側で対象の操作が1回だけ起きることを確認します。ロックはタップで作動せず、長押しでWindowsがロックされることを確認します。
4. LCDに給電したまま監視を止め、SHORTCUTが無効になり、最後の正常受信から約5秒で `NO SIGNAL` になることを確認します。監視を再開し、別の試行で監視中にUSBを同じ端子へ挿し直します。切断前の操作が再実行されず、再接続後に新しいタップが機能することを確認します。
5. HOMEに戻り、GPUハイライトの追従と部分更新を確認します。STATUSで直近のHOMEのFPS、描画時間、ヒープを記録します。 [GPUメーターと診断の実機確認](GPU-HOME.md#実機確認)

`FAILED` の場合は `%LOCALAPPDATA%\PCSmartDashboard\monitor.log` と対象アプリを確認します。`NO REPLY` は約2.5秒以内に結果が届かなかった状態です。実行有無はWindows側で確認してください。

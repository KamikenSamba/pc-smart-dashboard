# PC Smart Dashboard

Windowsの使用率と温度をUSBシリアル経由でESP32へ送り、480×320のLCDに表示します。HOMEでは横長のGPUメーターとクイック操作を使えます。取得できるGPU・CPUセンサーはWindows環境に依存します。 [センサーの対応範囲と実機確認](docs/GPU-HOME.md)

## Windowsで監視を始める

リポジトリのルートでPowerShellを開きます。Python 3.12、ESP32のUSBシリアル用ドライバー、データ通信対応のUSBケーブルが必要です。

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r pc\requirements.txt
.\.venv\Scripts\python.exe -m serial.tools.list_ports -v
```

USBケーブルの抜き差し前後で一覧を比較し、対象のポートを確認します。固有の `SER` がある機器は `--usb-serial`、同じUSB端子で使う機器は `--usb-location` を選べます。`1234:5678`、`1-2.3`、`COM3` は指定例です。

```powershell
# 接続方法を1つ保存する。次の例ではUSB接続位置を使う。
.\pc\Start-Dashboard.ps1 --usb-location 1234:5678 1-2.3 --save-config
.\pc\Start-Dashboard.ps1
```

手動ポートを保存する場合は `--port COM3 --save-config`、固有シリアルを使う場合は `--usb-serial VID:PID SERIAL --save-config` を指定します。保存先の `pc/dashboard.local.json` はローカル設定です。引数で指定した接続方法が保存済み設定より優先され、`--save-config` を指定した場合に設定ファイルを書き込みます。

監視は `Ctrl+C` で終了します。失敗と再試行はコンソールに表示し、起動スクリプトは `%LOCALAPPDATA%\PCSmartDashboard\monitor.log` に接続、再試行、異常終了を記録します。詳細なCLI操作は [PC側の説明](pc/README.md) を参照してください。

ログイン時に標準権限でバックグラウンド起動する場合は、[Windows自動起動とLCD電源管理](docs/AUTOSTART.md) を参照してください。

## LCDの操作

初回はHOME画面の任意の場所を0.9秒ほど長押しし、校正画面を開きます。十字を左上、右上、右下、左下の順にタップし、押すたびに指を離します。校正中の長押し、または25秒間入力がない場合は元の画面へ戻ります。校正済みの場合は、HOMEのクイックボタン領域の外を長押ししてやり直せます。

| 画面 | 操作と表示 |
| --- | --- |
| **HOME** | GPU使用率と横長メーター、GPU温度・VRAM・CPU使用率・CPU温度・RAM使用率、通信状態、下部のクイック操作を表示します。取得できない値は `N/A` になります。 |
| **STATUS** | GPU・CPU・RAMの現在値とピーク、通信状態、最終正常受信からの時間、ファームウェアバージョンを表示します。`RESET PEAKS` で現在値を新しいピークの基準にします。診断版は描画時間やHOMEのFPSも表示します。 |
| **SHORTCUT** | JSONで設定したWindows操作を1ページ12ボタンで表示します。矢印でページを移動し、ページ名と結果を画面下部で確認できます。 |
| **SETTINGS** | `THEME` をタップしてSport、Racing、Classicを切り替えます。`LIGHT -/+` と `NIGHT MODE` は描画色の明るさを調整します。`STARTUP` は次回起動時に反映されます。`TOUCH CALIBRATION` で再校正し、`FACTORY RESET` の長押しで校正を含む設定を初期化します。 |

初期設定では、正常なテレメトリーが10秒間途絶えると消灯し、正常な受信で再点灯します。SETTINGSの `AUTO POWER OFF`、`AUTO WAKE`、`IDLE TIMEOUT` で変更できます。

設定変更が落ち着いてから約1.2秒後にNVSへ保存するため、電源を切る前に2秒程度待ってください。入力が利用できない機器では通常どおりHOMEを表示します。`LIGHT` とナイトモードはLCDに描く色を調整し、GPIO27の物理バックライト駆動は現行設定を使います。

## Windowsのショートカットを設定する

アプリ・Web・キー入力・音量・メディア・WindowsロックをLCDのSHORTCUTから操作できます。設定例をコピーして各ページのボタンを編集します。

```powershell
if (-not (Test-Path .\pc\shortcuts.local.json)) {
    Copy-Item .\pc\shortcuts.example.json .\pc\shortcuts.local.json
}
.\pc\Start-Dashboard.ps1 --shortcuts .\pc\shortcuts.local.json
```

JSONの `home` でHOMEの割り当てを、`page_names` でカテゴリ名を設定できます。ロックは長押しで実行します。通信が途絶するとボタン操作は無効になります。[JSONの項目と実機確認](docs/SHORTCUTS.md) · [Discordの設定例とキー割り当て](docs/SHORTCUTS.md#discordの設定)

## ファームウェアのビルドと書き込み

| PlatformIO環境 | 用途 |
| --- | --- |
| `esp32dev` | 横長GPUメーターとタッチ画面。既定の環境。 |
| `esp32dev_diagnostics` | 横長GPUメーターとLCD診断。STATUSに空きヒープ、最大連続ブロック、PSRAM、描画時間、HOMEのFPSを表示。 |
| `esp32dev_no_intro` | 起動演出を無効にした横長GPUメーター。 |
| `esp32dev_bars` | 従来のバーメーター。 |

```powershell
pio run -e esp32dev
pio run -e esp32dev -t upload --upload-port COM3
```

書き込み前に対象のCOM番号を確認し、監視スクリプトやシリアルモニターを終了します。ボード、LCDのSPI設定、115200 bpsの改行区切りJSONは各環境で共通です。[ハードウェア構成と確認範囲](docs/HARDWARE.md)

## トラブルシューティング

| 症状 | 確認すること |
| --- | --- |
| COMが見つからない | ケーブル、ドライバー、USB接続位置を確認します。別のUSB端子へ移した後は `--usb-location` の保存値を見直してください。 |
| 複数候補またはポート占有 | 固有の `SER`、確認済みの接続位置、または明示的なCOM番号を指定し、他のシリアルアプリを閉じます。 |
| LCDが `NO SIGNAL` | PCの監視ログ、COM番号、送信の有無を確認します。最後の正常受信から約5秒で表示され、正常な送信が再開すると復旧します。 |
| LCDが `DATA ERROR` | 送信が `{"cpu":25,"ram":40}` と改行の組み合わせで、両フィールドが0〜100の数値であることを確認します。 |
| タッチできない、位置がずれる | HOMEで長押しし、十字を順に校正します。反応がない場合はタッチICの型番とSPI配線を確認してください。HOMEとPCの監視は継続します。 |
| 設定が戻る | 変更後約2秒待ってから電源を切ります。`SAVE FAILED` が出る場合はNVSへ保存できていません。次回変更時に再試行します。 |

[ロードマップ](docs/ROADMAP.md) · [変更履歴](CHANGELOG.md) · [実機確認とリリース手順](docs/RELEASE.md)

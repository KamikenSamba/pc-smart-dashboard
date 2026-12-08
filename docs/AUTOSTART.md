# Windows自動起動とLCD電源管理

## 常設の準備と登録

通常のユーザー権限でPowerShellを開き、リポジトリ直下で実行します。Python 3.12が必要です。既存のショートカットJSONを指定し、USBのVID/PIDと接続位置は抜き差しして確認した値に置き換えます。接続設定JSONがある場合は `-ConnectionConfig` で指定できます。

```powershell
.\pc\Install-Autostart.ps1 -PrepareOnly -ShortcutsConfig .\pc\shortcuts.local.json -VidPid '1234:5678' -UsbLocation '1-2.3'
```

`-PrepareOnly` はアプリと設定を `%LOCALAPPDATA%\PCSmartDashboard` に準備し、タスク定義を表示します。登録するときは同じコマンドから `-PrepareOnly` を外します。

- 監視プログラムとPython仮想環境は同じフォルダ内の `app` に配置されます。タスクはこのコピーを実行します。
- タスクはログインしたユーザーのセッションで標準権限の `pythonw.exe` を実行します。接続位置とショートカットは `config` 内のローカルJSONを参照します。再インストール時は保存済みのJSONを使います。
- タスクの多重実行制御と、手動起動を含む同一ユーザー内のロックを使います。ログイン中は1分ごとにタスクの起動を試み、監視が終了していた場合に再起動します。稼働中の監視はそのまま継続します。通常のUSB抜き差しは監視プロセスが再接続します。一時的に監視を止める場合は、タスクを無効にしてから停止します。
- 従来のログは `%LOCALAPPDATA%\PCSmartDashboard\monitor.log` に出力します。

登録を解除するには `.\pc\Uninstall-Autostart.ps1` を実行します。解除後もアプリ、設定JSON、ログを保持します。

## 更新と切り戻し

候補のリポジトリ直下から `.\pc\Install-Autostart.ps1 -PrepareOnly` を実行し、既存のJSONで準備が通ることを確認します。常設環境はバージョンごとに別のフォルダへ配置されます。更新前に次の手順でタスク定義を保存し、現在の監視を停止します。

```powershell
$sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$taskName = "PC Smart Dashboard ($sid)"
$root = Join-Path $env:LOCALAPPDATA 'PCSmartDashboard'
$backup = Join-Path $root ("autostart-" + (Get-Date -Format 'yyyyMMdd-HHmmss') + ".xml")
Export-ScheduledTask -TaskName $taskName -TaskPath '\' |
    Set-Content -LiteralPath $backup -Encoding Unicode
Disable-ScheduledTask -TaskName $taskName -TaskPath '\' | Out-Null
Stop-ScheduledTask -TaskName $taskName -TaskPath '\'
Write-Host $backup
```

手動の検証用監視も終了してCOMポートを空けます。更新は `.\pc\Install-Autostart.ps1` を実行してから `Start-ScheduledTask -TaskName $taskName -TaskPath '\'` で確認します。永続配置の `monitor.log` でポート接続を確認し、LCDでテレメトリーとHOMEの操作を試します。

更新で接続や操作が復旧しない場合は、新タスクを無効にして停止した後、保存したXMLから旧タスク定義を復元します。個人用JSONと旧アプリの配置先は引き続き使えます。

```powershell
Disable-ScheduledTask -TaskName $taskName -TaskPath '\' | Out-Null
Stop-ScheduledTask -TaskName $taskName -TaskPath '\'
$xml = Get-Content -LiteralPath $backup -Raw
Register-ScheduledTask -TaskName $taskName -TaskPath '\' -Xml $xml -Force | Out-Null
Enable-ScheduledTask -TaskName $taskName -TaskPath '\' | Out-Null
Start-ScheduledTask -TaskName $taskName -TaskPath '\'
```

旧監視プログラムでもCPU・RAMとショートカットを使えます。新しいファームウェアではGPUなど旧監視から届かない項目が `N/A` になります。LCDも旧レイアウトに戻す必要があれば、従来運用で使っていたコミットの診断版を書き込みます。

## ESP32の電源設定

| 項目 | 動作 |
| --- | --- |
| `AUTO POWER OFF` | 正常なCPU・RAMフレームが最後に届いてから、設定した時間でバックライトを消灯します。初期値はONです。 |
| `AUTO WAKE` | 消灯中に正常なフレームを受信すると点灯します。初期値はONです。 |
| `IDLE TIMEOUT` | 5、10、30、60秒を選択します。初期値は10秒です。 |

消灯中もシリアル受信を続けます。消灯中の長押しは画面の復帰専用です。復帰後は指を離してから操作してください。起動演出は電源投入時に実行し、通信復旧での復帰では流れません。USB電源が切れた場合はESP32も停止します。

設定はNVSに保存し、旧バージョンで保存したテーマ、明るさ、起動演出、校正値を読み込みます。旧設定で電源管理を初めて使う場合は初期値になります。バーメータービルドでは10秒消灯と自動復帰を使います。

## ASRock B660 Pro RSのシャットダウン時のUSB給電

UEFIの `Advanced → Chipset Configuration → Deep Sleep` で `Enabled in S5` を選びます。休止状態（S4）でも給電停止が必要な場合は、表示される選択肢を確認してください。保存後は対象のUSB端子で、完全シャットダウン後に現物が無給電になるかを確認します。 [B660 Pro RSのマニュアル](https://download.asrock.com/Manual/B660%20Pro%20RS.pdf#page=86) · [ASRockのUSB給電FAQ](https://www.asrock.com/support/faq.jp.asp?id=444)

Windowsの高速スタートアップはS4を使う場合があります。S5の切り分けには、作業を保存してから `shutdown /s /t 0` を実行します。 [Windowsの電源状態](https://learn.microsoft.com/ja-jp/windows/win32/power/system-power-states) · [shutdownコマンド](https://learn.microsoft.com/ja-jp/windows-server/administration/windows-commands/shutdown)

## 常設運用の実機確認

1. テレメトリー送信を止め、USB給電を保ったまま `IDLE TIMEOUT` 後にLCDのバックライトが消えることを目視で確認します。送信を再開し、起動演出を挟まずに点灯することを確認します。
2. `AUTO WAKE` をOFFにし、正常受信だけでは消灯から復帰しないこと、長押しで点灯することを確認します。消灯中から押し続けた指を離してもショートカットが実行されないことを確認します。
3. タスクを登録した後、Windowsを再起動してログインします。タスクが実行中、コンソールが非表示、モニターが1つ、ログが更新される状態を確認します。手動で同じ監視をもう一度起動し、2つ目がCOMポートを開かず終了することを確認します。
4. スリープから復帰し、同じUSB端子への抜き差しも試します。再接続と点灯を確認し、通信途絶前の操作が再実行されず、新しい操作だけでDiscordが反応することを確認します。
5. タスクの異常終了後に再起動されることをスケジューラ履歴と監視ログで確認します。`S5` の完全シャットダウンでは、対象端子の給電停止と、次の起動時の演出を確認します。

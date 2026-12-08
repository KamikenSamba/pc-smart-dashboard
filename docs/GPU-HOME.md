# HOMEのGPUメーター

## Windowsの計測元

| 表示 | 取得方法 |
| --- | --- |
| GPU使用率・GPU温度・VRAM | NVIDIAドライバーの `nvidia-smi.exe` でGPU index 0を取得します。NVIDIA以外のGPU、複数GPUの選択、ドライバーが未公開の項目は対象外です。 |
| CPU使用率・RAM使用率 | 従来の `psutil` を使います。 |
| CPU温度 | LibreHardwareMonitorのローカルCSVからCPU PackageまたはAMDのTctl/Tdieを読みます。監視プログラムは標準権限で動作します。 |

センサーの取得は別スレッドで行います。取得失敗時は該当項目を `N/A` と表示し、CPU・RAMの計測とショートカット通信は続きます。 [NVIDIAの取得項目](https://nvidia.custhelp.com/app/answers/detail/a_id/3751/kw/possible%20resolutions)

GPUの取得結果は3秒、CPU温度は12秒で期限切れになります。Windowsがスリープまたは休止から復帰した際は、次の送信から復帰前の取得結果を除外し、新たな取得を待ちます。スリープをまたいで完了した計測も破棄します。 [Windowsの割り込み時刻](https://learn.microsoft.com/en-us/windows/win32/sysinfo/interrupt-time)

```powershell
nvidia-smi --id=0 --query-gpu=utilization.gpu,temperature.gpu,memory.used,memory.total --format=csv,noheader,nounits
```

LibreHardwareMonitorはポータブル版を `%LOCALAPPDATA%\PCSmartDashboard\lhm` に展開し、CPU温度の行が出ることを確認します。Optionsで **Log Sensors** を有効にし、ログ間隔を2秒、必要に応じてローテーションをDailyに設定します。CSVは実行ファイルと同じ場所に生成されます。別の場所に展開する場合は、監視の実行環境の `PCSD_LHM_LOG_DIR` にそのディレクトリを指定します。現行版で廃止されたWMIに依存せず、Remote Web Serverの有効化も不要です。 [LibreHardwareMonitor公式リリース](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/releases) · [WMIについての変更](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/issues/2143)

公式版0.9.6のWindows実行ファイルは管理者権限を要求します。このPCの標準権限セッションでは公式ライブラリのCPU Package温度も取得できませんでした。監視プログラムは標準権限のまま動作し、有効なCPU温度のCSVが届くまでは `N/A` を表示します。 [公式版の実行マニフェスト](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/blob/v0.9.6/LibreHardwareMonitor/Resources/app.manifest)

CPU温度収集だけを管理者権限に分離する常設構成では、実行ファイルと依存DLLを保護した上でCSVの出力先を分けます。 [CPU温度収集の保護配置](PROTECTED-CPU.md)

CSVはCPUに絞り、2秒間隔・Dailyで記録すると、今回の実測では約23 MiB/日、約158 MiB/7日が目安です。Windows用の `pc/cleanup_sensor_logs.py` は既定の `%LOCALAPPDATA%\PCSmartDashboard\lhm` 直下にある対象のCSVだけを整理します。更新から168時間を超えたファイルが対象で、当日分、使用中のファイル、別ファイルへのリンクは保持します。常設では標準権限の `pythonw.exe` から、ログオン時と毎日03:30に実行するタスクを使用します。

## テレメトリー

従来どおり `cpu` と `ram` は必須です。`gpu`、`gpu_temp`、`cpu_temp`、`vram_used`、`vram_total` を同じJSON行に追加できます。温度は摂氏、VRAMは整数のMiBで送信し、LCDではGiBに変換します。VRAMは使用量と総量の両方が必要です。取得できない項目は省略し、CPU・RAMが正常であれば受信を継続します。従来のCPU・RAMだけの送信も使えます。

## 実機確認

1. 対象のCOM番号を確認します。自動起動を設定済みの場合は、タスクスケジューラでPC Smart Dashboardのタスクを無効にしてから終了します。診断版をビルドして対象のESP32に書き込みます。

   ```powershell
   pio run -e esp32dev_diagnostics
   pio run -e esp32dev_diagnostics -t upload --upload-port COM3
   ```

2. リポジトリから監視を起動します。個人用設定は指定して読み込めます。新規の場合はDiscordの設定例に差し替えます。

   ```powershell
   .\pc\Start-Dashboard.ps1 --config "$env:LOCALAPPDATA\PCSmartDashboard\config\dashboard.local.json" --shortcuts "$env:LOCALAPPDATA\PCSmartDashboard\config\shortcuts.local.json"
   ```

3. USB給電を入れ直し、起動演出後に古い文字が残らず、GPU目盛り・数値、5つのサブ項目、通信状態、クイックボタンが重ならないことを確認します。GPU負荷を上げ下げしてハイライトを確認し、80%以上の赤色域と、100%から1桁に戻したときの描画も確認します。CPU温度取得元がない場合は `N/A` になります。
4. SPORT、RACING、CLASSICとナイトモードを切り替えます。STATUSでGPU・CPU・RAMのピーク、リセット、受信経過時間、ヒープ、描画時間、HOMEのFPSを確認します。
5. HOMEから `Mic Mute`、`Deafen`、`Vol -`、`Vol +` を試します。監視を停止し、通信途絶で操作が無効になり、設定時間後にバックライトが消えることを確認します。監視再開後は自動点灯し、前の操作を繰り返さずに新しいタップを受け付けます。
6. 確認が終わったら手動監視を終了し、元の運用に戻す場合は無効にしたタスクを再有効化します。常設の監視プログラムをこの候補に更新するときは [自動起動の手順](AUTOSTART.md) を使います。

スリープ復帰の確認では、GPUやCPU温度が表示されている状態からWindowsをスリープにし、復帰後の最初のテレメトリーを確認します。まだ取得できていない項目は `N/A` になり、復帰後に取得できた項目から表示されます。PC側では [ログとコンソールの使い方](../pc/README.md) を参照してください。

### 実際のGPU負荷を変えずに表示を確認する

他の監視を止め、リポジトリ直下のPowerShellで実行します。COM番号は実機に合わせます。GPUが0%、52%、100%、7%、取得不能の順になり、各値を3秒表示します。

```powershell
$test = @'
import json
import sys
import time
from pc.monitor import open_serial

with open_serial(sys.argv[1]) as port:
    for load in (0, 52, 100, 7, None):
        frame = {"cpu": 25, "ram": 45}
        if load is not None:
            frame.update(gpu=load, gpu_temp=45, cpu_temp=57, vram_used=2048, vram_total=8192)
        for _ in range(6):
            port.write((json.dumps(frame) + "\n").encode("ascii"))
            time.sleep(0.5)
'@
$test | .\.venv\Scripts\python.exe - COM3
```

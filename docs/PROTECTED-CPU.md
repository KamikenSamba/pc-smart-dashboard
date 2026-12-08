# WindowsでのCPU温度収集

CPU温度の読み取りは管理者権限の専用タスクに任せます。PC Smart DashboardのPython監視とCSV整理は、従来どおり現在のユーザーの標準権限で動作します。専用タスクはLibreHardwareMonitor公式ライブラリをCPUの読み取りに使用し、2秒間隔で日次CSVを更新します。ネットワーク待ち受けはありません。

## ビルドと保護配置

LibreHardwareMonitor公式の .NET 10 配布ZIPのSHA-256を確認してから、一般ユーザーの作業フォルダーで展開・ビルドします。成果物は `LibreHardwareMonitorLib.dll` と、公式ZIP内の依存DLLを使います。管理者セッションでの配置時に、ビルド成果物と依存ファイルのハッシュを確認します。 [公式配布元](https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/releases)

```powershell
$lhm = 'C:\path\to\verified-lhm'
dotnet publish .\pc\cpu_sensor_collector\CpuSensorCollector.csproj -c Release --no-self-contained "-p:LibreHardwareMonitorDirectory=$lhm"
zig c++ -target x86_64-windows-gnu -std=c++17 -O2 -static -municode '-Wl,--subsystem,windows' .\pc\cpu_sensor_collector\Launcher.cpp -lshell32 -lole32 -luuid -o CpuSensorLauncher.exe
```

| 用途 | 配置とアクセス |
| --- | --- |
| 収集プログラムと依存DLL | `%ProgramFiles%\PCSmartDashboard\CpuSensorCollector` に配置します。所有者と変更権限は管理者に限定し、SYSTEMにフルアクセスを付けます。標準権限からファイルの書き込みとディレクトリ内の作成を試み、拒否されることを確認します。 |
| CSV | `%ProgramData%\PCSmartDashboard\SensorLogs` を専用の出力先とします。標準ユーザーにはディレクトリの一覧・読み取り、CSVファイルの読み取り・削除を許可します。標準権限からのファイル作成や書き換えは拒否します。 |
| CPU収集タスク | `PC Smart Dashboard Protected CPU Sensor (<ユーザーSID>)` をログオン時に最高権限で起動します。タスクはAdministratorsが所有し、標準ユーザーには読み取り権限だけを付けます。アクションは保護済みのネイティブランチャーで、必要な環境変数だけを設定してからシステムの .NET ランタイムと収集プログラムを起動します。Windowsのジョブを使い、タスク停止時には収集プロセスも終了させます。 |

## 監視とCSV整理

`Install-Autostart.ps1 -PrepareOnly -UseProtectedSensorLogs` で標準権限側の更新先を準備します。候補が動作したら `Install-Autostart.ps1 -UseProtectedSensorLogs` で通常の監視タスクを登録します。個人用JSONは既存の配置を使います。

既存のCSV整理タスクは `cleanup_sensor_logs.py --protected-sensor-logs` を実行します。`hardware_sensors.py` も整理スクリプトと同じフォルダーに配置します。整理対象は保護されたCSVフォルダー直下にあり、更新後168時間を超えた対象CSVです。当日分と使用中のファイルは保持します。標準権限のままログオン時と毎日03:30に実行します。

## 動作確認と切り戻し

連続するCSV行の時刻が2秒間隔であること、標準権限の監視でCPU温度を読み取れること、COMポートへの自動接続が続くことを確認します。CPU収集タスクだけを停止し、最終記録から12秒を過ぎるとCPU温度が `N/A` になり、GPU監視とショートカットが継続することを確認します。CPU収集タスクの再開後は、新しい温度値に戻ります。

切り戻しが必要な場合は、管理者がCPU収集タスクを停止・無効化し、標準権限の監視とCSV整理のタスク定義をそれぞれ保存済みXMLから復元します。旧プログラムと個人用JSONは以前の配置を使います。 [監視タスクの更新と切り戻し](AUTOSTART.md#更新と切り戻し)

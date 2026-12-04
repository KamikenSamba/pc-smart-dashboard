# ESP32の受信データ検証と通信状態の確認

## 円形メーターと診断の実機確認

| PlatformIO環境 | 表示 |
| --- | --- |
| `esp32dev` | CPU・RAMの2連円形メーター。既定のビルド。 |
| `esp32dev_bars` | 既存のバーメーター。 |
| `esp32dev_diagnostics` | 円形メーターとSTATUSの診断表示。 |
| `esp32dev_no_intro` | 起動演出を無効にした円形メーター。 |

各構成でボード、ピン、LCDドライバ、SPI周波数、115200 bpsの改行区切りJSONを共用します。ポート一覧で対象機器を確認し、`COM3` は実機に合わせてください。ほかのシリアルアプリを閉じてから診断版を書き込みます。

```powershell
python -m serial.tools.list_ports -v
pio run -e esp32dev_diagnostics -t upload --upload-port COM3
```

1. 起動時に青のCPU・緑のRAM、0〜100%の目盛りと80〜100%の赤い弧、デジタル値、下部の `WAITING FOR DATA` を確認します。受信がなければ約5秒で `NO SIGNAL` になります。
2. 下の送信例で両端と中間値、加減速、100%から1桁への更新を観察します。デジタル値は正常受信後の次の描画枠で更新し、針は500 msかけて追従します。目盛りや数値の残像とちらつきも確認します。
3. HOMEで約7秒の交互送信を観察し、直後にSTATUSを開いて診断値を記録します。不正データで数値を保持し、最後の正常受信から約5秒で `NO SIGNAL`、正常な再受信で `CONNECTED` に戻ることを確認します。
4. 既存のバーメーターを確認する場合は `esp32dev_bars`、通常の円形表示に戻す場合は `esp32dev` を `-e` に指定します。

```powershell
@'
import json
import time
import serial

def send(port, cpu, ram, seconds):
    print(f"CPU {cpu}% / RAM {ram}%")
    port.write((json.dumps({"cpu": cpu, "ram": ram}) + "\n").encode("ascii"))
    time.sleep(seconds)

with serial.Serial("COM3", 115200, write_timeout=1) as port:
    time.sleep(2)
    for cpu, ram in [(0, 0), (20, 80), (80, 20), (100, 100), (5, 7)]:
        send(port, cpu, ram, 1.5)
    for step in range(24):
        cpu = 20 if step % 2 else 95
        send(port, cpu, 115 - cpu, 0.3)
    send(port, 65, 35, 1)
    print("Invalid frame, then pause: DATA ERROR -> NO SIGNAL")
    port.write(b'{"cpu":101,"ram":20}\n')
    time.sleep(6)
    send(port, 46, 25, 3)
'@ | python -u -
```

- `HEAP` と `MAX BLOCK` は、バイト単位でアクセスできる内部メモリの空き合計と最大連続確保可能サイズです。`PSRAM` はファームウェアが認識した容量です。単位はバイトで、`PSRAM 0` はこの構成で利用可能なPSRAMが認識されていないことを示します。
- `DRAW` はメーターの直近と起動後最大の描画時間（µs）で、診断行自体と通信状態の描画は計測外です。`HOME FPS` はHOMEの直近の完了した計測窓で実際に更新したフレーム数を毎秒換算した値です。目標は約30fpsで、静止や同じ描画結果が続く場合は下がるのが正常です。交互送信中の値と33,333 µsのフレーム間隔を照合します。
- `SPRITE` は129×108のRGB565 Sprite 1枚を共用する状態です。画素とライブラリの予備1画素で27,866 Bを確保します。確保に失敗すると `DIRECT` になり、針と数値を直接部分更新します。診断はLCDのSTATUSに表示し、USBシリアルへ書き出しません。

### 起動演出の確認

`esp32dev` または `esp32dev_diagnostics` を書き込み、送信側を起動せずにリセットします。`PC SMART DASHBOARD` が水色で表示され、CPU・RAMの針が0→100→0%と往復します。往復は約1.5秒です。正常受信がなければ針は0%で止まり、約5秒で `NO SIGNAL` になります。

受信と引き継ぎは、次のコマンドでCOMポートを開いたまま、送信中に実機のRESETまたはENボタンで起動演出を再開して確認します。デジタル値は正常データから更新され、異常フレームでは直前の値を維持します。両針は0%へ戻った後、最後に受信した正常値の40%・65%へ約0.5秒で移ります。送信が止まると `NO SIGNAL`、次の正常受信で `CONNECTED` に戻ります。演出を無効にした構成では、最初の正常フレームから通常の補間で追従します。

```powershell
@'
import time
import serial

with serial.Serial("COM3", 115200, write_timeout=1) as port:
    time.sleep(2)
    print("RESET the ESP32 now. Sending for 10 seconds.")
    for step in range(40):
        valid = step % 5 != 3
        port.write(b'{"cpu":40,"ram":65}\n' if valid else b'{"cpu":101,"ram":30}\n')
        time.sleep(0.25)
    print("Paused: expect NO SIGNAL")
    time.sleep(7)
    port.write(b'{"cpu":22,"ram":47}\n')
    print("Resumed: expect CONNECTED and 22% / 47%")
    time.sleep(3)
'@ | python -u -
```

## 自動テスト

Zig 0.15.2 をPATHから参照できるようにし、リポジトリ直下のPowerShellでPlatformIOとホストテストを実行します。

```powershell
pio run -e esp32dev
.\test\native\Run-Native.ps1 -Zig zig
```

モデル、受信処理、タッチと校正、画面遷移、設定保存、起動演出、円形とバーの描画を検証します。Sprite を確保できない場合の直接描画と、無通信時および復旧時の表示も対象です。

## バーメーターでの通信と表示の確認

作業ブランチのファームウェアを既存のPlatformIO環境で書き込みます。対象機器のCOM番号は抜き差し時の `python -m serial.tools.list_ports -v` の差分から特定します。例の `COM3` は実機に合わせてください。書き込みとテストの間は、他のシリアルモニターを閉じます。

```powershell
pio run -e esp32dev_bars -t upload --upload-port COM3
```

| 操作 | LCDで確認する結果 |
| --- | --- |
| 送信側を起動せずにボードを起動する | 下部に `WAITING FOR DATA` が出て、約5秒後に `NO SIGNAL` になる。 |
| `python -u pc/monitor.py --port COM3` で監視を開始する | `CONNECTED` になり、既存のCPU・RAMの数値とバーが更新される。 |
| ボードを通電したまま `Ctrl+C` でPC側の監視を止める | 最後の正常データから約5秒後に `NO SIGNAL` になり、数値とバーは直前の値を維持する。 |
| 同じコマンドで監視を再開する | 最初の正常なフレームで `CONNECTED` に戻り、数値とバーが更新される。 |

異常系はPC側の監視を止めてから、次のコマンドを実行します。Python環境には `pc/requirements.txt` の依存関係をインストールしておきます。

```powershell
@'
import time
import serial

with serial.Serial("COM3", 115200, write_timeout=1) as port:
    time.sleep(2)
    cases = [
        (b'{"cpu":25,"ram":46}', "CONNECTED / CPU 25%, RAM 46%", 1.5),
        (b'{"cpu":90}', "DATA ERROR / previous values", 1),
        (b'{"cpu":"90","ram":50}', "DATA ERROR / previous values", 1),
        (b'{"cpu":101,"ram":50}', "DATA ERROR / previous values", 1),
        (b'{"cpu":90,"ram":50', "DATA ERROR, then NO SIGNAL / previous values", 3),
        (b'{"cpu":100,"ram":0}', "CONNECTED / CPU 100%, RAM 0%", 2),
        (b'{"cpu":0,"ram":100}', "CONNECTED / CPU 0%, RAM 100%", 1),
        (b'{"cpu":5,"ram":7}', "CONNECTED / CPU 5%, RAM 7%", 1),
        (b'{"cpu":5,"ram":7}', "CONNECTED / same display", 1),
    ]
    for frame, expected, wait in cases:
        print(expected)
        port.write(frame + b"\n")
        time.sleep(wait)
'@ | python -u -
```

`DATA ERROR` は最後の正常受信から5秒未満の間に発生したエラーを示します。エラーが続いてもタイマーは更新されず、5秒で `NO SIGNAL` に切り替わります。受信はLFまたはCRLF区切りです。改行前が256バイトを超える行やNULを含む行は破棄され、次の改行で受信を再開します。

期待と異なる場合は、使用したCOM番号、ファームウェアのコミット、送信した行、LCDに表示された状態・数値を記録します。監視プログラムの送信ログも保存すると、最後の正常フレームからの経過時間を照合できます。

### 描画リファクタリングの確認

1. 書き込み前の画面と見比べ、見出し、CPU・RAM枠、数値、青・緑のバー、下部の通信状態の配置・色・文字サイズを確認します。
2. 上の送信例を使い、0%・中間値・100%を両パネルに送り、バーが増減しても枠や消えるはずの色が残らないことを確認します。100%から1桁の値に変え、古い文字が残らないことも確認します。
3. 同じ値を約1秒ごとに繰り返し送り、数値とバーが安定することを確認します。不正データ・送信停止・再開のときは、上の状態遷移と数値の保持・復旧を確認します。

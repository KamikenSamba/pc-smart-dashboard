# ESP32の受信データ検証と通信状態の確認

## GPUメーターと診断の実機確認

書き込み、0〜100%の試験フレーム、テーマ、起動演出、通信復旧の手順は [HOMEのGPUメーター](../../docs/GPU-HOME.md#実機確認) にあります。`esp32dev_diagnostics` では、HOMEで値を変化させた直後にSTATUSを開くと診断値を確認できます。

- `HEAP` は空き内部ヒープの合計、`MAX BLOCK` はその最大連続ブロックです。`PSRAM` は認識された容量です。単位はバイトです。
- `DRAW` はHOMEメーターの直近と起動後最大の描画時間（µs）です。診断行、通信表示、クイックボタンの描画は計測外です。`HOME FPS` は最後に完了した計測窓で実際に更新したフレーム数を毎秒換算した値です。約30fpsを上限とし、同じ値で静止している間は下がります。
- `SPRITE` は1枚の152×48 RGB565の領域を数値描画に再利用する状態です。確保に失敗した場合は `DIRECT` となり、数値を直接描き直します。メーターは両方の経路で差分のみを描画します。

## 自動テスト

Zig 0.15.2 をPATHから参照できるようにし、リポジトリ直下のPowerShellでPlatformIOとホストテストを実行します。

```powershell
pio run -e esp32dev
.\test\native\Run-Native.ps1 -Zig zig
```

モデル、受信処理、タッチと校正、画面遷移、設定保存、起動演出、横長GPUメーターと従来のバーの描画を検証します。Sprite を確保できない場合の直接描画と、無通信時および復旧時の表示も対象です。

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

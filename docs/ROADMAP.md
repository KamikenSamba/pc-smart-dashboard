# PC Smart Dashboard ロードマップ

## Ver.1.1.0の収録範囲

- WindowsからCPU・RAM使用率を115200 bpsの改行区切りJSONで送信し、ESP32の480×320 LCDで表示する。USB自動検出、再接続、不正データの拒否、最後の正常値の保持、通信途絶表示を備える。
- METER、STATUS、SHORTCUT、SETTINGSの4画面。円形メーター、起動演出、3テーマ、4点タッチ校正、NVS設定、旧バーメータービルドを提供する。
- SHORTCUTは1ページ12ボタンを複数ページに配置できる。Windows側はJSONから割り当てを読み込み、同じCOMポートでテレメトリーと要求・結果を扱う。Discordの設定例も提供する。

## 実機で確認された範囲

- USBシリアルの基本監視、受信検証と通信途絶、円形メーターの動作は、それぞれの開発時にユーザーが確認した。 [USB再接続](https://github.com/KamikenSamba/pc-smart-dashboard/pull/18) · [受信検証](https://github.com/KamikenSamba/pc-smart-dashboard/pull/24) · [円形メーター](https://github.com/KamikenSamba/pc-smart-dashboard/pull/30)
- Ver.1.0.0候補の実機動作では大きな問題が見つからなかったと報告があった。Ver.1.1.0のWindowsキー入力修正後は、LCD経由でDiscordを操作できたと報告があった。 [統合候補](https://github.com/KamikenSamba/pc-smart-dashboard/pull/36) · [Windowsキー入力修正](https://github.com/KamikenSamba/pc-smart-dashboard/pull/40)
- Discordの個別操作の結果、FPS、描画時間、実行時の空きヒープ、PSRAMの具体値は未報告。30fpsは設計目標として扱う。

## 基板とマイコンの確認状況

| 項目 | 確認結果 |
| --- | --- |
| MCUとFlash | ROMブートローダーから `ESP32-D0WD-V3`（rev v3.1）と4 MBのFlashを確認。 |
| CPUクロック | チップの機能表示と `esp32dev` のビルド設定は240 MHz。水晶発振器は40 MHz。実行中のCPUクロックは未測定。 |
| PSRAMと空きメモリ | 実装の有無と容量、空きヒープは未確認。診断版は認識したPSRAM、空きヒープ、最大連続ブロックを表示する。 |
| LCD | TFT_eSPIのST7796設定とSPI（書き込み40 MHz、読み取り20 MHz）を使用。パネルICの実チップは未確認。 |
| 基板型番 | 未確定。基板の型番とリビジョン、ESP32モジュールのシールド印字を現物で確認する。 |

## 残課題と今後の計画

1. **ハードウェアの確認**。タッチICの型番、バックライト回路、描画性能を現物で確認する。PWMで物理バックライトを変更するかは回路確認後に判断する。
2. **監視項目の拡張**。温度、クロック、GPU・VRAM、ストレージ、ネットワーク、消費電力の取得方法を調査する。
3. **常用運用の改善**。自動起動、バックグラウンド動作、タスクトレイ、設定GUI、配布形式を検討する。

[リリースと実機確認の手順](RELEASE.md) · [ハードウェアの詳細](HARDWARE.md)

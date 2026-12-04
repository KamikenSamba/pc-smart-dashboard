# PC Smart Dashboard ロードマップ

## 現在の開発状況

- PC側はWindows上のPythonでCPU・RAM使用率を取得し、115200 bpsのUSBシリアル通信で改行区切りJSONを送る。
- ESP32はArduinoJsonで受信値を解析し、TFT_eSPIで480×320のLCDにCPU・RAMの数値とメーターを描く。円形メーターが既定で、従来のバーメーターは別のビルド環境で選択できる。
- 基本監視の送信、LCD更新、Ctrl+C終了は実機確認済み。USB切断や未接続時に再試行する機能は、Windows・ESP32でユーザーが動作を確認し、[PR #18](https://github.com/KamikenSamba/pc-smart-dashboard/pull/18)で `main` に取り込んだ。[基本監視の実装記録](https://github.com/KamikenSamba/pc-smart-dashboard/pull/16)
- COMポートの自動検出と手動指定を `main` に取り込んだ。自動検出は利用者が確認したUSB識別情報で機器を選び、再接続時にCOM番号を解決し直す。ユーザーから実機動作に問題は見つからなかったと報告があった。[PR #22](https://github.com/KamikenSamba/pc-smart-dashboard/pull/22)
- ESP32側の受信検証、直前の正常値の保持、5秒での通信途絶表示、正常受信時の自動復旧を `main` に取り込んだ。ユーザーが起動待機、正常受信、不正データ、停止・再開を実機で確認した。[PR #24](https://github.com/KamikenSamba/pc-smart-dashboard/pull/24)
- LCD描画を通信ループから分離し、CPU・RAMの描画を共通化した。ユーザーが表示と動作を実機で確認し、問題は見つからなかったと報告した。[PR #28](https://github.com/KamikenSamba/pc-smart-dashboard/pull/28)
- 2連円形メーター、針の補間、レッドゾーン、LCD診断、旧バーのビルド選択を `main` に取り込んだ。ユーザーは診断版を実機で確認し、動作に問題は見つからなかったと報告した。FPS、描画時間、ヒープ、PSRAMなどの実測値は未報告。30fpsは設計上の目標として扱う。[PR #30](https://github.com/KamikenSamba/pc-smart-dashboard/pull/30)
- 起動タイトル、両針の往復、正常受信値への引き継ぎを実装した起動演出はレビュー対象。[PR #34](https://github.com/KamikenSamba/pc-smart-dashboard/pull/34)
- Ver.1.0.0候補の実機動作について、ユーザーから大きな問題は見つからなかったと報告があった。個別項目の結果と性能値は未報告。[PR #36](https://github.com/KamikenSamba/pc-smart-dashboard/pull/36)
- Ver.1.1.0候補で、JSONで設定できるWindowsショートカット、4画面と複数ページ、双方向シリアルの結果通知を追加する。Ver.1.0.0候補を土台に開発し、WindowsとESP32の統合実機確認を行う。[Issue #37](https://github.com/KamikenSamba/pc-smart-dashboard/issues/37)

## 基板とマイコンの確認状況

2026-12-04にCOM3からESP32のROMブートローダーへ接続し、`esptool --port COM3 --no-stub flash-id` でチップとFlashを照会した。照会の前後に再起動があり、最後は通常起動へ戻すハードリセットが実行された。

| 項目 | 確認結果 |
| --- | --- |
| MCUとFlash | 実機照会で `ESP32-D0WD-V3`（rev v3.1）と4 MBのFlashを確認。 |
| CPUクロック | チップの機能表示と `esp32dev` のビルド設定は240 MHz。水晶発振器は40 MHz。実行中のCPUクロックは未測定。 |
| PSRAM | 実装の有無、容量ともに未確認。現行 `platformio.ini` にPSRAMを有効にする明示設定はない。 |
| 利用可能メモリ | `esp32dev` のビルド上のRAM枠は320 KiB。実行中の空きヒープ容量と最大連続確保可能サイズは診断版で表示できる。実測値は未報告。 |
| LCD | 現行ファームウェアはTFT_eSPIのST7796ドライバ、SPI（書き込み40 MHz、読み取り20 MHz）、GPIO27のバックライト制御を使用する。パネルICの実チップは未確認。 |
| 基板型番 | **未確定。** 基板の前面・背面にある型番とリビジョン、ESP32モジュールのシールド印字を現物で確認する。 |

引き継ぎ資料にあるWT32-SC01 Plus / ESP32-S3と、過去の実機記録にあるESP32-WROOM-32Eは、基板・モジュールの現物照合に使う。CH340の識別情報はUSBシリアル変換器の情報として扱う。[過去の実機記録](https://github.com/KamikenSamba/pc-smart-dashboard/pull/4)

## 開発順序

1. **通信と運用の安定化**。機器の自動検出、手動指定、誤接続防止、JSON検証、LCDへの通信途絶表示まで取り込み済み。PC側設定の外部化は今後の候補とする。
2. **ファームウェアの整理**。シリアル受信・検証とLCD描画の分離、CPU・RAM描画の共通化、部分更新の整理まで取り込み済み。性能の評価には診断版での実測を使う。
3. **車載メーター風UI**。起動演出、タッチ切替、3テーマをVer.1.0.0候補で評価する。物理バックライトのPWMは回路確認後に判断する。
4. **Windowsショートカット**。Ver.1.1.0候補に統合し、画面操作・Windows実行・再接続とメーター描画を実機評価する。
5. **監視項目の拡張**。Windowsと対象ハードウェアで利用できる取得方法を調査し、温度、クロック、GPU・VRAM、ストレージ、ネットワーク、消費電力を順次検討する。
6. **配布と常用**。自動起動、バックグラウンド動作、タスクトレイ、設定GUI、実行ファイル化、GitHub Releases、導入手順とスクリーンショットを整備する。

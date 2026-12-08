# ハードウェア構成と確認範囲

| 項目 | 現在の構成と証拠 |
| --- | --- |
| MCUとFlash | `esptool flash-id` で ESP32-D0WD-V3 rev v3.1、Flash 4 MBを実機確認しました。基板・モジュールの市販型番は未確定です。[読み取り記録](https://github.com/KamikenSamba/pc-smart-dashboard/pull/27) |
| LCD | 480×320の横向き、TFT_eSPIの回転1、ST7796設定。LCD用SPIは書き込み40 MHz、読み取り20 MHzです。 |
| LCD配線 | MOSI 13、MISO 12、SCLK 14、CS 15、DC 2。バックライトの制御はGPIO27を使用し、点灯時はHIGH、待機時はLOWを出力します。 |
| タッチ設定 | `TOUCH_CS=33`、`SPI_TOUCH_FREQUENCY=2500000`。TFT_eSPIのXPT2046互換SPI抵抗膜式の生ADC読み取りを使います。実機のタッチIC型番とその応答は未確認です。[TFT_eSPIのタッチ処理](https://github.com/Bodmer/TFT_eSPI/blob/master/Extensions/Touch.cpp) |
| USB | WindowsでCH340のUSBシリアル変換器を確認済みです。115200 bpsの改行区切りJSONを使用します。 |
| メモリ | PSRAMの物理搭載は未確認です。既定の円形画面は129×108のRGB565 Spriteを1枚使い、確保に失敗した場合は直接部分描画へ切り替えます。 |

## タッチ互換性の調べ方

TFT_eSPIの `getTouch()` と `calibrateTouch()` は内部でサンプル待ちや `delay()` を使うため、このファームウェアは `getTouchRawZ()` と `getTouchRaw()` を約22 msごとに使います。圧力と座標の妥当性、押下と解放の安定、長押しの重複をチェックします。横向き画面の4点を使い、X/Yの交換と反転を推定します。仮に実機がI²C方式の静電容量式コントローラーを使っている場合は、その方式に対応するドライバーと配線情報が必要です。例えばWT32-SC01 Plusの公称タッチICはFT6336Uで、通信方式はI²Cです。[Wireless-Tagのデータシート](https://robu-prod-media.s3.ap-south-1.amazonaws.com/uploads/2024/05/WT32-SC01-PLUSZX3D50CE08S-USRC-4832Datasheet-V1.8-EN.pdf#page=10)

校正に反応しない場合は、基板の型番・REV、タッチICの刻印、LCD基板またはフレキの型番を現物で確認します。刻印と回路図でSPI/I²Cの種別とCS、MISOなどを照合してから、設定変更の要否を判断します。

## 明るさ制御の確認範囲

`LIGHT` とナイトモードはRGB565の描画色を調整します。GPIO27が直接LEDを駆動しているか、トランジスタや定電流ドライバーの入力につながっているか、PWM許容周波数と極性は未確認です。自動電源管理ではGPIO27のHIGH/LOWだけで切り替えます。物理バックライトの反応は現物で確認します。 [電源管理の確認手順](AUTOSTART.md)

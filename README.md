# TCT_WiFi 2.0 — 開発版

徳山高専の ESP32 向け Wi-Fi 接続・Web認証ライブラリ。学生がネットワークの処理を意識せず、センサー、ロボット、IoT の開発に集中できることを目指します。

> **開発中**: 学内認証サーバー、RADIUSのCA・サーバー名、各実機での通信、RAM/フラッシュ量は未確認です。学校の許可されたネットワークでのみ利用してください。旧版とのAPI互換性はありません。旧版は main ブランチに残しています。

## 特徴

- WPA2-Enterprise / PEAP と学内Web認証を統合
- DHCP（既定）と学校が許可した固定IPに対応
- ネットワーク処理を低優先度 FreeRTOS タスクに分離し、Arduino の loop() でHTTP/TLS通信を待たない
- 切断・認証切れの再接続、待機時間の増加、POST後15分の再送抑制
- Wi-Fi障害による ESP.restart() を廃止
- RADIUSのCA・サーバー名・有効期間、Web認証先のTLS証明書を検証
- Web認証URLを学校の特定HTTPSエンドポイントに限定し、POSTのリダイレクトを禁止
- HTTP本文の上限2 KiB、資格情報は64バイト以下の固定バッファ、URLエンコード
- 初期設定用APはオプションで、通常版ではWeb設定サーバーを起動しない
- 資格情報をNVSへ保存しない（ただしスケッチに書いた文字列はフラッシュに残る）

## 対応環境とインストール

Arduino ESP32 Core 3.3.12（ESP-IDF 5.5.5）をCIの対象に固定しています。Core 2.xおよびIDF 6系は対象外です。ESP32、S2、S3、C3、C6のビルドをCIで検証する構成です。実機対応は未確認です。

Arduino IDE: このブランチのZIPをダウンロードし、スケッチ → ライブラリをインクルード → ZIP形式のライブラリをインストール。旧版の同名ライブラリは先に退避してください。ファイル → スケッチ例 → TCT_WiFi → Basic。

PlatformIO: Arduino ESP32 Core 3.3.12相当を提供するプラットフォームを使用し、プロジェクトの `lib/TCT_WiFi/` にこのリポジトリの `library.properties` と `src/` を配置します。標準のPlatformIO Espressif32の古いArduino Coreでは動作しません。

## 最初に必要な情報

ネットワーク管理者から次の正規の情報を入手してください。

1. WPA2-EnterpriseのRADIUSサーバーを検証するCA証明書（PEM）と正規のサーバー名
2. 学内Web認証サーバーを検証するCA証明書（PEM）
3. HTTPS接続確認先（google.com）を検証するCA証明書（PEM）
4. 学内でDHCPが許可されているか、固定IPの割当が必要か

証明書検証を無効にするオプションはありません。取得元が検証できないCAを信用しないでください。学校の実際の証明書やRADIUSの名前を推測して設定してはいけません。

ESP32は電源投入後に正確な時刻を持たない場合があります。EAPとHTTPSの証明書検証前に信頼できるRTCやUSB接続したPCなどで時刻を設定してください。時計が未設定の場合、状態は waiting-clock となり、資格情報の送信を開始しません。時刻の下限チェックは妥当性の簡易チェックであり、時刻の正しさを保証するものではありません。

## 基本的な使用方法

`examples/Basic/secrets.example.h` を `secrets.h` にコピーし、実際のアカウント・信頼情報を入力します。secrets.h はGit管理対象外です。コードに埋め込む方式は書き込んだファームウェアから取り出される可能性があるため、共有端末には次節を推奨します。

```cpp
#include <TCT_WiFi.h>
#include "secrets.h"

void setup() {
    Serial.begin(115200);
    // 信頼できるRTCなどで時刻を設定してから開始。
    TCTConfig cfg;
    cfg.eapCA = TCT_EAP_CA;
    cfg.eapDomain = TCT_EAP_DOMAIN;
    cfg.portalCA = TCT_PORTAL_CA;
    cfg.probeCA = TCT_PROBE_CA;
    TCTWiFi.begin(TCT_USER, TCT_PASSWORD, cfg);
}

void loop() {
    if (TCTWiFi.connected()) {
        // ネットワークを使う処理
    }
    // モーターやセンサー等の処理を続ける
    delay(10);
}
```

`begin()` の戻り値はタスク起動の可否であり、接続成功ではありません。オンライン状態は `connected()` で確認します。`update()` は任意（何もしません）。接続の再検証は約120秒間隔であり、オンライン状態は瞬時のインターネット疎通を保証しません。Wi-Fi切断は connected() でも確認します。

Wi-Fiドライバをこのライブラリが専有します。開始後は他のコードで WiFi.begin()/mode()/disconnect() 等を呼ばないでください。開始・終了は同じアプリ側タスクから呼んでください。CA・サーバー名の文字列はグローバルまたはstatic等で、終了まで寿命を維持します。`end()` は停止要求であり、`running()` がfalseになるまで設定の破棄や再開始を待ってください。

### 固定IP

学校のネットワーク管理者から割り当てられた設定を使用してください。DHCPが使えない場合だけ明示的に指定します。

```cpp
cfg.dhcp = false;
cfg.ip = IPAddress(192, 168, 43, 50);  // 例。無断で使用しない
cfg.gateway = IPAddress(192, 168, 40, 1);
cfg.subnet = IPAddress(255, 255, 248, 0);
cfg.dns = IPAddress(192, 168, 6, 1);
```

## スマートフォンによる初期設定（任意）

`examples/PhoneSetup` ではPCのUSBシリアルモニタから信頼できる現在のUnix時刻（秒）を送信し、ESP32が一時的なWPA2アクセスポイントを起動します。表示されたランダムなAPパスワードでスマートフォンを接続し、ブラウザで `http://192.168.21.1/` を開いてください。

資格情報はRAMのみに置き、入力後またはタイムアウトでAPを閉じます。APは一度に1台の接続のみ、設定受付は既定120秒です。フォームにはランダムなCSRFトークンを使用し、HTTPのヘッダ・本文・読取時間を制限します。Wi-FiのWPA2暗号化を使用しますが、**設定ページ自体はHTTPSではありません**。信頼できる場所で、他人にAPパスワードを知らせずに利用してください。管理規程でHTTPによる入力が禁止されていれば利用せず、USB等の方法を選択してください。自動的にキャプティブポータル画面は開きません。

初期設定API:

```cpp
#include <TCT_Setup.h>
TCTCredentials credentials;
// apPasswordにはセッションごとに異なる十分な長さのランダムな文字列を指定
if (tctSetupAP(credentials, apSSID, apPassword)) {
    TCTWiFi.begin(credentials, cfg);
}
credentials.clear();
```

tctSetupAP() は初期設定時に限って同期的に待機します。制御が始まっている間は呼ばないでください。再起動後の自動認証情報復元は意図的に未実装です。NVS暗号化やフラッシュ暗号化はデバイスの別途設定が必要です。

## API

| API | 説明 |
|---|---|
| begin(user, password, cfg) | 認証ワーカーを起動 |
| begin(credentials, cfg) | 入力した資格情報で起動 |
| connected() | 最後のHTTPS確認が成功しWi-Fi接続中か |
| status()/statusText() | 状態を取得 |
| localIP() | IPアドレスを取得 |
| end() | 非同期停止要求 |
| running() | ワーカーの稼働状況 |
| tctSetupAP() | 任意の一時APによる設定 |

## 通信先と再試行

HTTPS確認: https://www.google.com/generate_204 （HTTP 204 を確認）。
未認証時の検出: http://www.msftconnecttest.com/connecttest.txt （資格情報なし）。
Web認証: https://captive4.tokuyama.ac.jp:1003/fgtauth? に続く16進トークンを検出した場合のみ、認証ページを取得してPOSTします。古い学校側の動作に合わせた実装ですが、これらの検出先が現在の学内環境で利用できるかは未確認です。

POST後にHTTPS接続が確認できなければ15分間再送しません。EAP接続は15〜300秒のバックオフを行います。再起動すればRAM内の状態が失われるため、アカウントロックを防ぐ保証はありません。エラーが続く場合は資格情報と管理者の指示を確認し、試行を停止してください。

## 軽量性とテスト

外部ライブラリは追加していません。HTTP本文の一括 String 生成を避け、制限付きバッファを使用しています。TLS接続は順番に開閉し、FreeRTOSのワーカーには12 KiBのスタックを割り当てます。TLS・Wi-Fiドライバの追加ヒープ、フラッシュサイズ、スタック余裕は実機で測定が必要です。従来より必ず省メモリになると保証するものではありません。

ネイティブのパーサーテスト:

```sh
g++ -std=c++11 -Wall -Wextra -Werror -fsanitize=address,undefined -Isrc tests/test_portal.cpp -o test-portal
./test-portal
```

Arduino CLIの例（Coreをインストールした後）:

```sh
arduino-cli compile --fqbn esp32:esp32:esp32 --library "$PWD" examples/Basic
```

CIで5種類のボードに対してBasicとPhoneSetupをコンパイルします。学内でのEAP/Web認証、証明書エラー、切断復旧、パスワード間違い時の停止、AP受付終了、長時間稼働、RAM使用量は現地検証が必要です。

## 旧版からの変更

接続関数の後に check_auth()/authenticate() を繰り返す必要はありません。認証・切断復旧をワーカーが行います。旧版のAPI、強制再起動、無検証TLS、手動で資格情報を埋め込む必要がある設定処理は引き継いでいません。

参照: https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/network/esp_wifi.html

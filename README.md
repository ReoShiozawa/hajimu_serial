# hajimu_serial

Serial I/O for Hajimu · [v0.3.0](https://github.com/ReoShiozawa/hajimu_serial/releases/tag/v0.3.0) · [API](#api) · [技術資料](docs/usage.md) · [変更履歴](CHANGELOG.md)

シリアル機器とUTF-8テキストまたはバイト配列を送受信します。

## 導入

[はじむ](https://github.com/ReoShiozawa/hajimu) v1.5.2 と最新の署名付き公式レジストリで確認しています。対象は macOS arm64、Ubuntu 24.04 x64、Windows x64 です。

```sh
# 新しいディレクトリでのみ初期化
hajimu pkg init
hajimu pkg add hajimu_serial
hajimu pkg audit
```

既存プロジェクトは初期化せず、更新時は `hajimu pkg update hajimu_serial` を実行します。名前が見つからない場合は[公式一覧の更新と実行環境の準備](https://github.com/ReoShiozawa/hajimu/blob/main/docs/PACKAGE_MANAGEMENT_V2.md)を確認してください。

追加のサードパーティーライブラリは不要です。Windowsでは公式本体に付属するランタイムを使用します。

## 最初のプログラム

ループバック専用の例です。接続先を確認し、実際のポート名に変更します。Windowsは COM3 など。短い読み書きでは残りを再試行してください。

[examples/quickstart.jp](examples/quickstart.jp) をプロジェクト直下で `hajimu quickstart.jp` として実行します。

```jp
取り込む "hajimu_serial" として P
変数 port = P["開く"]("/dev/ttyUSB0", 9600)
if is_null(port):
    throw P["エラー"]()
end
表示(P["バイト送信"](port,[0,128,255]))
表示(P["バイト受信"](port,2000))
P["閉じる"](port)
```

出力例：

```text
3
[0, 128, 255]
```

## API

日本語名と英語名は同じ関数です。引数の順序も共通です。

| 日本語 | 英語と引数 |
|---|---|
| `開く` | `open(path, baud)` |
| `送信` | `send(port, text)` |
| `受信` | `receive(port, timeoutMs)` |
| `閉じる` | `close(port)` |
| `バイト送信` | `send_bytes(port, bytes)` |
| `全バイト送信` | `send_all(port, data, timeoutMs[, offset])` |
| `バイト受信` | `receive_bytes(port, timeoutMs)` |
| `行受信` | `read_line(port, timeoutMs)` |
| `固定長受信` | `read_exact(port, n, timeoutMs)` |
| `受信可能数` | `available(port)` |
| `受信破棄` | `discard_input(port)` |
| `デバイス一覧` | `list_devices()` |
| `設定して開く` | `open_config(path, baud, parity, stops)` |
| `接続中` | `is_connected(port)` |
| `送信完了待機` | `wait_sent(port, timeoutMs)` |
| `エラー` | `last_error()` |

失敗時は次の操作の前に `P["エラー"]()` を確認してください。通常の戻り値が偽、空配列、0の場合と区別できます。制限とデータ形式は[技術資料](docs/usage.md)を参照してください。

## 開発とテスト

C++17、make、Python 3を使います。リポジトリ直下で実行してください。 macOSとLinuxの通信テストは疑似端末を使用します。

```sh
make
make test HAJIMU=/path/to/nihongo
```

修正PRには、変更前に失敗して変更後に成功する最小の例を添えてください。[不具合報告](https://github.com/ReoShiozawa/hajimu_serial/issues/new)にはOS、はじむとパッケージの版、期待結果、実際の出力を記載し、認証情報や個人データは除いてください。

## ライセンス
[MIT License](LICENSE) © 2026 Reo Shiozawa。
[第三者の権利表示と再配布条件](THIRD_PARTY_NOTICES.txt)も参照してください。

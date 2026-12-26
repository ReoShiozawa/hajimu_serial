# hajimu_serial の仕様と使用例

[READMEに戻る](../README.md)

シリアルポートの送受信。9600/115200 bps、8N1。open は COM3 または /dev/ttyUSB0 等。send(port,文字列) は送信バイト数、receive(port,待機ミリ秒) は最大4096バイトの文字列。部分送信に注意し、最後に close(port)。例は無効なデバイスでのエラー確認。

C++17 と make でビルド。失敗時は直後の `エラー()` / `last_error()` で確認してください。

```jp
取り込む "hajimu_serial" として P
変数 port = P["open"]("invalid",9600)
表示(P["last_error"]() != "")
```

検証: `python3 stress.py serial /path/to/nihongo`。

## バイナリ通信

バイト送信/send_bytes(port, [0, 128, 255]) は0～255の整数を1～1048576個受け取り、実際に送れたバイト数を返します。未送信分は呼び出し側で再送します。バイト受信/receive_bytes(port, 2000) は最大4096バイトの数値配列を返し、タイムアウトは空配列です。通信エラーはnullとlast_errorで判別します。1回の受信が1フレームとは限りません。

文字受信はUTF-8です。文字の途中で分割されたときは残りを待機し、期限内にそろわなければ空文字を返し、次回に持ち越します。NULなど文字列にできない並びはエラーになりますが、残ったバイトは `receive_bytes` で欠落なく取得できます。

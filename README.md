# hajimu_serial

シリアルポートの送受信。9600/115200 bps、8N1。open は COM3 または /dev/ttyUSB0 等。send(port,文字列) は送信バイト数、receive(port,待機ミリ秒) は最大4096バイトの文字列。部分送信に注意し、最後に close(port)。例は無効なデバイスでのエラー確認。

C++17 と make でビルド。失敗時は直後の `エラー()` / `last_error()` で確認してください。

```jp
取り込む "hajimu_serial" として P
変数 port = P["open"]("invalid",9600)
表示(P["last_error"]() != "")
```

検証: `python3 stress.py serial /path/to/nihongo`。

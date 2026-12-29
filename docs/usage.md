# hajimu_serial の仕様と使用例

`エラー情報 / error_info()` はエラーがなければ `[]`、あれば
`["hajimu_serial", 種別, コード, 説明]` を返します。種別は "operation"、個別コードのない場合は空文字列です。
通常のAPIを次に呼び出す前に取得してください。`last_error()` と同様、照会だけではエラーは消えません。

[READMEに戻る](../README.md)

## 全バイト送信 / Resumable writes

`全バイト送信` / `send_all(port, data, timeoutMs[, offset])`

UTF-8文字列または0～255の整数配列（最大1048576バイト）を、部分書き込み時も
残りから繰り返し送ります。offsetは先頭からのバイト位置（既定0、末尾も可）。
戻り値は今回の増分ではなく、次に送る位置です。空データは0を返します。
文字列の文字数ではなくUTF-8のバイト数と比較してください。

待機は書き込み全体で0～30000ms。0は1回だけ試行します（Windowsでは最小1ms）。
期限切れは途中の位置を返し、エラーは空です。同じデータと戻り値で再開します。
入力不正や進捗のない通信失敗はnull。途中で通信に失敗した場合は確認済みの位置を
返してエラーを設定するため、数値が返っても直後にエラーを確認してください。
通信失敗時は機器の状態を確認してから再送してください。

```jp
# port は開いたポート / an open port
変数 packetBytes = [0,128,255,10]
変数 pos = P["send_all"](port,packetBytes,100)
if P["last_error"]() != "":
    throw P["エラー"]()
end
if pos < len(packetBytes):
    pos = P["全バイト送信"](port,packetBytes,1000,pos)
    if P["last_error"]() != "":
        throw P["エラー"]()
    end
end
表示(pos == len(packetBytes))
```

Pass a UTF-8 string or byte array (0–1048576 bytes). The optional zero-based
offset defaults to 0. The return value is the absolute next byte offset, not
the number newly written. Compare against byte length, not character count.
One deadline covers all writes (0–30000 ms; zero attempts once, minimum 1 ms
on Windows). On timeout, last_error is empty: pass the unchanged data and
returned offset to resume. Invalid input or failure without progress returns
null. An I/O failure after progress returns the confirmed offset with a
nonempty last_error. Check it before any other operation. OS acceptance is
not delivery; use wait_sent separately to check the output queue.

回帰試験 / Regression: `make test HAJIMU=/path/to/nihongo` generates a fresh
`send_all.jp` on POSIX. Two PTYs separate control and data, forcing a partial
write and timeout before byte-for-byte verification of the resumed stream.

## 接続と通信設定 / Device configuration

| 日本語 | English | 戻り値・動作 / Result |
|---|---|---|
| `デバイス一覧` | `list_devices()` | 候補の配列 / candidate paths or COM names |
| `設定して開く` | `open_config(path, baud, parity, stops)` | 8ビット固定 / open with eight data bits |
| `接続中` | `is_connected(port)` | OSによる接続状態 / OS connection status |
| `送信完了待機` | `wait_sent(port, timeoutMs)` | 送信キューが空なら真 / true when output queue empties |

一覧は機器を開かずに取得します。macOSの /dev/cu.*・tty.*、Linuxの ttyUSB・ttyACM・ttyS・ttyAMA・ttyTHS・rfcomm 系、Windowsの COM1～999 が候補です。権限や実機の存在は保証しません。
従来の open は8N1です。パリティは none/なし、even/偶数、odd/奇数、停止ビットは1か2。通信中の形式変更には閉じて開き直してください。

送信完了待機は0～30000ms（0は即時）。期限切れは偽、切断検知・失敗はnull。送信済みバイト数も必ず確認してください。接続中はOSが切断を通知したとき偽、閉じたハンドルはエラーです。

Discovery lists common device names without opening them; availability is not guaranteed.
Use none/even/odd and 1 or 2 stop bits; open still defaults to 8N1.
wait_sent polls the driver queue for 0–30000 ms, returning false on timeout and null on error.
It does not confirm physical transmission or delivery. is_connected checks OS hangup/error
signals or Windows driver state, not remote device responsiveness. A cable unplug behind a USB adapter may go unnoticed.

```jp
取り込む "./hajimu_serial.hjp" として P
表示(P["デバイス一覧"]())
変数 port = P["open_config"]("/dev/ttyUSB0",9600,"even",1)
if is_null(port):
    throw P["エラー"]()
end
表示(P["接続中"](port))
表示(P["wait_sent"](port,1000))
P["close"](port)
```

検証 / Tests: `make test HAJIMU=/path/to/nihongo` (POSIX PTY; parity readback on macOS only).

## フレーム受信 / Framed reads

8N1: 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200 bps (driver support required).
待機は0～30000 ms、0は即時。長さは改行込みで最大4096バイト、固定長は1～4096。
期限切れは空文字または空配列。途中のデータと次の行は同じポートに保持します。
長すぎる行や不正なUTF-8はnull。バイト受信で回収するか、受信破棄で捨ててください。

All reads share one input buffer per port. A timeout (0–30000 ms, zero polls once)
returns an empty string or array without consuming a partial frame. The limit is
4096 bytes including LF; exact reads require 1–4096 bytes. Invalid or oversized
lines return null; recover with receive_bytes or discard_input. Check last_error
immediately on failure. Always close the port. Sends can be partial.

```jp
取り込む "./hajimu_serial.hjp" として P
変数 port = P["open"]("/dev/ttyUSB0", 57600)
if is_null(port):
    throw P["last_error"]()
end
表示(P["行受信"](port, 1000))
P["close"](port)
```

| 日本語 | English | 動作 / Result |
|---|---|---|
| `行受信` | `read_line(port, timeoutMs)` | LFを含むUTF-8行。CRも保持。 UTF-8 line including LF; preserves CR. |
| `固定長受信` | `read_exact(port, n, timeoutMs)` | 指定長のバイト配列。 Exactly n bytes as an array. |
| `受信可能数` | `available(port)` | 保留分とOS受信待ちバイト数の合計。 Snapshot of buffered plus OS-queued bytes. |
| `受信破棄` | `discard_input(port)` | 保留分とOSの未読入力を破棄。 Drop buffered and queued input, not output. |

## 基本操作 / Basics

シリアルポートの送受信。上記8種類の通信速度、8N1。open は COM3 または /dev/ttyUSB0 等。send(port,文字列) は送信バイト数、receive(port,待機ミリ秒) は最大4096バイトの文字列。部分送信に注意し、最後に close(port)。例は無効なデバイスでのエラー確認。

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

"""公開するプラグインを実際のはじむで検証する。"""
import pathlib, subprocess, sys, tempfile, zipfile, csv
import xml.etree.ElementTree as ET

def test_send_all(exe, base, folder):
    import contextlib, os, pty, select, time

    def read(fd, limit, deadline):
        remaining=deadline-time.monotonic()
        if remaining<=0 or not select.select([fd],[],[],remaining)[0]:
            raise TimeoutError("send_all peer")
        return os.read(fd, limit)

    # A separate control PTY lets us stop consuming data until BOTH calls
    # time out, without relying on process startup speed or stdout buffering.
    with contextlib.ExitStack() as stack:
        master,slave=pty.openpty()
        control,signal=pty.openpty()
        for fd in (master,slave,control,signal):
            stack.callback(os.close,fd)
        seed="A日b本c0123456789"
        payload=seed.encode()*16384
        grow="data = data + data\n"*14
        script=folder/"send_all.jp"
        script.write_text(f'''取り込む "{base.as_posix()}/hajimu_serial.hjp" として P
変数 port = P["open"]("{os.ttyname(slave)}",115200)
変数 ctl = P["open"]("{os.ttyname(signal)}",9600)
変数 data = "{seed}"
{grow}
P["send_all"](port,[65,256],10)
表示(P["last_error"]()!="")
P["send_all"](port,[65],10,2)
表示(P["last_error"]()!="")
P["send_all"](port,[65],30001)
表示(P["last_error"]()!="")
表示(P["send_all"](port,[],0))
P["send"](ctl,"S")
変数 pos = P["send_all"](port,data,150)
表示(pos)
表示(P["last_error"]()=="")
変数 again = P["全バイト送信"](port,data,0,pos)
表示(again)
P["send"](ctl,"T")
表示(P["receive"](ctl,3000))
変数 finalOffset = P["全バイト送信"](port,data,5000,again)
表示(finalOffset)
表示(P["send_all"](port,data,0,finalOffset))
表示(P["send_all"](port,[99,0,128,255],1000,1))
表示(P["close"](port))
P["close"](ctl)
''', encoding="utf-8")
        with subprocess.Popen([exe,script],cwd=folder,stdout=subprocess.PIPE,
                              encoding="utf-8") as proc:
            try:
                assert read(control,1,time.monotonic()+5)==b"S"
                started=time.monotonic()
                assert read(control,1,started+2)==b"T"
                elapsed=time.monotonic()-started
                assert .10<=elapsed<2,elapsed
                received=bytearray()
                while select.select([master],[],[],.05)[0]:
                    received.extend(os.read(master,8192))
                partial=len(received)
                assert 0<partial<len(payload) and received==payload[:partial],partial
                os.write(control,b"G")
                expected=payload+bytes([0,128,255])
                deadline=time.monotonic()+7
                while len(received)<len(expected):
                    received.extend(read(master,8192,deadline))
                output=proc.communicate(timeout=3)[0].splitlines()
                # 0ms は書き込み禁止ではなく即時に1回試す。Linux の PTY は
                # 最初のタイムアウト後に追加データを受け入れることがある。
                assert proc.returncode==0 and len(output)==12,output
                first=int(output[4])
                assert 0<first<=partial,output
                assert output==[
                    "真","真","真","0",str(first),"真",str(partial),"G",
                    str(len(payload)),str(len(payload)),"4","真"],output
                assert received==expected and not select.select([master],[],[],.05)[0]
                print(f"PASS send_all: {partial}/{len(payload)} at {elapsed:.3f}s, resumed exactly")
            finally:
                if proc.poll() is None:
                    proc.kill()

pkg=sys.argv[1]
exe=pathlib.Path(sys.argv[2]).resolve()
base=pathlib.Path.cwd()
src=base/pkg if (base/pkg/"example.jp").exists() else base
with tempfile.TemporaryDirectory(dir=base) as tmp:
    d=pathlib.Path(tmp)
    payload=bytes(range(256))*4096
    (d/"input.bin").write_bytes(payload)
    (d/"data.csv").write_bytes('id,label\r\n2,"a,b"\r\n1,"日\n本"\r\n'.encode())
    (d/"bad.csv").write_bytes(b'a,b\n"oops')
    code=(src/"example.jp").read_text(encoding="utf-8")
    import os, contextlib, threading, http.server, json
    resources=contextlib.ExitStack()
    if pkg=="serial" and os.name!="nt":
        import pty
        master,slave=pty.openpty()
        peer_file=resources.enter_context(os.fdopen(master,"rb",buffering=0))
        resources.callback(os.close,slave)
        code=code.replace('P["open"]("invalid",9600)',f'P["open"]("{os.ttyname(slave)}",9600)')
        code=code.replace('表示(P["last_error"]() != "")','表示(P["send"](port,"hello")==5)\n表示(P["receive"](port,2000))\nP["send_bytes"](port,[0,256])\n表示(P["last_error"]() != "")\n表示(P["バイト送信"](port,[0,128,255,10]))\n表示(P["receive_bytes"](port,2000))\n表示(len(P["バイト受信"](port,10)))\n表示(P["close"](port))')
        checks=[
            'P["send"](port,"S")',
            '表示(P["receive"](port,50)=="")',
            'P["send"](port,"T")',
            '表示(P["receive"](port,2000)=="日")',
            'P["send"](port,"B")',
            'P["receive"](port,2000)',
            '表示(P["last_error"]() != "")',
            '表示(P["receive_bytes"](port,0))',
            'P["送信"](port,"L")',
            '表示(P["行受信"](port,100)=="")',
            '表示(P["available"](port))',
            'P["send"](port,"M")',
            '表示(P["read_line"](port,2000)=="日本\\r\\n")',
            '表示(P["read_line"](port,2000)=="\\n")',
            '表示(len(P["固定長受信"](port,4,100)))',
            '表示(P["受信可能数"](port))',
            'P["send"](port,"N")',
            '表示(P["read_exact"](port,4,2000))',
            'P["read_line"](port,2000)',
            '表示(P["エラー"]()!="")',
            '表示(P["read_exact"](port,2,0))',
            'P["read_exact"](port,4097,0)',
            '表示(P["last_error"]()!="")',
            'P["send"](port,"D")',
            'P["read_exact"](port,4,100)',
            '表示(P["受信破棄"](port))',
            '表示(P["available"](port))',
            '表示(P["discard_input"](port))',
            'P["send"](port,"X")',
            'P["read_line"](port,2000)',
            '表示(P["last_error"]()!="")',
            '表示(len(P["read_exact"](port,4096,0)))',
            '表示(P["閉じる"](port))',
            'P["available"](port)',
            '表示(P["last_error"]()!="")',
            f'port = P["開く"]("{os.ttyname(slave)}",57600)',
            '表示(P["閉じる"](port))',
            '表示(len(P["デバイス一覧"]())>=0)',
            '表示(len(P["list_devices"]())>=0)',
            f'P["open_config"]("{os.ttyname(slave)}",9600,"bad",1)',
            '表示(P["エラー"]()!="")',
            f'P["設定して開く"]("{os.ttyname(slave)}",9600,"偶数",3)',
            '表示(P["last_error"]()!="")',
        ]
        # Linux PTYs generally reject or clear PARENB; Darwin preserves it.
        if sys.platform=="darwin":
            for parity,signal in [("偶数","E"),("odd","O")]:
                checks+=[
                    f'port = P["設定して開く"]("{os.ttyname(slave)}",9600,"{parity}",1)',
                    f'P["send"](port,"{signal}")',
                    '表示(P["receive"](port,2000))',
                    'P["閉じる"](port)',
                ]
        checks+=[
            f'port = P["open_config"]("{os.ttyname(slave)}",9600,"none",2)',
            '表示(P["接続中"](port))',
            'P["send"](port,"Q")',
            '表示(P["送信完了待機"](port,2000))',
            '表示(P["receive"](port,2000))',
            'P["send"](port,"Z")',
            'P["receive"](port,2000)',
            '表示(P["is_connected"](port))',
            'P["wait_sent"](port,0)',
            '表示(P["last_error"]()!="")',
        ]
        code=code.replace('表示(P["close"](port))','\n'.join(checks+['表示(P["close"](port))']))
        def peer():
            import select
            if select.select([master],[],[],5)[0] and os.read(master,5)==b"hello":
                os.write(master,b"world")
                if select.select([master],[],[],5)[0] and os.read(master,4)==bytes([0,128,255,10]):
                    os.write(master,bytes([255,0,128,13,10]))
                    for signal,chunk in [(b"S","日".encode()[:1]),(b"T","日".encode()[1:]),(b"B",bytes([255,0])),
                                         (b"L","日本".encode()[:4]),(b"M","日本\r\n\n".encode()[4:]+b"\0\xff"),
                                         (b"N",b"\x80\x01\xff\n"),(b"D",b"abc"),(b"X",b"x"*4096)]:
                        if not select.select([master],[],[],5)[0] or os.read(master,1)!=signal:
                            return
                        while chunk:
                            chunk=chunk[os.write(master,chunk):]
                    import termios
                    if sys.platform=="darwin":
                        for signal,odd in [(b"E",False),(b"O",True)]:
                            if not select.select([master],[],[],5)[0] or os.read(master,1)!=signal:
                                return
                            flags=termios.tcgetattr(slave)[2]
                            good=flags & termios.PARENB and bool(flags & termios.PARODD)==odd
                            os.write(master,signal if good and not flags & termios.CSTOPB else b"bad")
                    if select.select([master],[],[],5)[0] and os.read(master,1)==b"Q":
                        flags=termios.tcgetattr(slave)[2]
                        os.write(master,b"ok" if flags & termios.CSTOPB else b"bad")
                    if select.select([master],[],[],5)[0] and os.read(master,1)==b"Z":
                        peer_file.close()
        threading.Thread(target=peer,daemon=True).start()
    if pkg=="browser":
        requests=[]
        class Driver(http.server.BaseHTTPRequestHandler):
            def respond(self):
                body=self.rfile.read(int(self.headers.get("Content-Length",0)))
                requests.append((self.command,self.path,json.loads(body) if body else None))
                value={"/session":{"sessionId":"abc"},"/session/abc/title":"Bridge",
                    "/session/abc/element":{"element-6066-11e4-a52e-4f735466cecf":"a.1"},
                    "/session/abc/element/a.1/text":"Hajimu"}.get(self.path)
                if self.command=="GET" and self.path=="/session/abc/url":
                    value="https://example.org/"
                missing=body and requests[-1][2].get("value")=="#late" and requests.count(requests[-1])==1
                if missing: value={"error":"no such element"}
                self.send_response(404 if missing else 200)
                self.end_headers()
                self.wfile.write(json.dumps({"value":value}).encode())
            do_GET=do_POST=do_DELETE=respond
        server=resources.enter_context(http.server.HTTPServer(("127.0.0.1",0),Driver))
        threading.Thread(target=server.serve_forever,daemon=True).start()
        resources.callback(server.shutdown)
        code=code.replace("4444",str(server.server_port))
    file=d/"run.jp"
    file.write_text(code.replace("./hajimu_",base.as_posix()+"/hajimu_"),encoding="utf-8")
    with resources:
        r=subprocess.run([exe,file],cwd=d,timeout=90,capture_output=True,encoding="utf-8")
    expected=(src/"expected.txt").read_text(encoding="utf-8").splitlines()
    if pkg=="serial" and os.name!="nt":
        expected+=["world","真","4","[255, 0, 128, 13, 10]","0","真","真","真","[255, 0]",
                   "真","4","真","真","0","2","[0, 255, 128, 1]","真","[255, 10]",
                   "真","真","0","真","真","4096","真","真","真"]+["真"]*4
        if sys.platform=="darwin": expected+=["E","O"]
        expected+=["真","真","ok","偽","真","真"]
    if pkg=="browser":
        assert requests[1]==("POST","/session/abc/url",{"url":"https://example.org/"})
        assert requests[3]==("POST","/session/abc/element",{"using":"css selector","value":"#q"})
        assert requests[4]==("POST","/session/abc/element/a.1/value",{"text":"hello"})
        assert requests[6]==("POST","/session/abc/element/a.1/click",{})
        assert sum(body is not None and body.get("value")=="#late" for _,_,body in requests)==2
        assert ("POST","/session/abc/element/a.1/clear",{}) in requests
        assert requests[-1]==("DELETE","/session/abc",None)
    if pkg=="camera":
        assert (d/"shot.png").read_bytes().startswith(b"\x89PNG")
    if pkg=="pdf":
        data=(d/"report.pdf").read_bytes()
        assert data.startswith(b"%PDF") and b"%%EOF" in data
        assert not list(d.glob(".hjp-*"))
    if r.returncode or r.stdout.splitlines()!=expected:
        raise RuntimeError((r.returncode,r.stdout[:600],r.stderr[:900],expected))
    if pkg=="python":
        file.write_text(file.read_text(encoding="utf-8").splitlines()[0]+"\nP[\"version\"]()\n表示(P[\"last_error\"]() != \"\")\n",encoding="utf-8")
        bad=subprocess.run([exe,file],cwd=d,timeout=10,capture_output=True,encoding="utf-8",
                           env=dict(os.environ,HAJIMU_PYTHON_LIBRARY="missing"))
        assert bad.returncode==0 and bad.stdout.strip()=="真",bad
    if pkg=="zip":
        assert (d/"copy.bin").read_bytes()==payload
        with zipfile.ZipFile(d/"a.zip") as z:
            assert z.read("sub/file.bin")==payload and z.testzip() is None
    if pkg=="test":
        root=ET.parse(d/"result.xml").getroot()
        assert root.get("failures")=="1" and len(root.findall("testcase"))==5
    if pkg=="dataframe":
        with (d/"out.csv").open(encoding="utf-8",newline="") as f:
            assert list(csv.reader(f))==[["id","label"],["2","a,b"],["1","日\n本"]]
    if pkg=="plot":
        for file in ["bar","line","scatter","hist","series"]:
            assert ET.parse(d/(file+".svg")).getroot().tag.endswith("}svg")
        png=(d/"axes.png").read_bytes()
        assert png[:8]==bytes.fromhex("89504e470d0a1a0a") and png[16:24]==bytes.fromhex("00000398000001cc")
        assert "A &amp; B" in (d/"series.svg").read_text(encoding="utf-8")
    assert not list(d.glob(".hjp-*"))
    if pkg=="serial" and os.name!="nt":
        test_send_all(exe,base,d)
    print("PASS",pkg)

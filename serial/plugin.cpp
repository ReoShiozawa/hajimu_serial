#define PACKAGE_VERSION "0.2.1"
#include "common.hpp"
#include <chrono>
#ifdef _WIN32
struct Port {
    string pending;
    HANDLE handle=INVALID_HANDLE_VALUE;
    DCB old{};
    COMMTIMEOUTS timeouts{};
    bool configured=false;
    ~Port(){
        if(configured){
            SetCommState(handle,&old);
            SetCommTimeouts(handle,&timeouts);
        }
        if(handle!=INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
};
static Handles<shared_ptr<Port>> ports;
static Value openPort(int,Args a){
    string path=str(a[0]);
    int rate=integer(a[1]);
    check(rate==9600 || rate==115200,"9600/115200のみ対応");
    check(path.size()>=4 && path.size()<=6 && path.substr(0,3)=="COM" && path[3]!='0' &&
          path.find_first_not_of("0123456789",3)==string::npos,"COMポート名が不正です");
    auto port=make_shared<Port>();
    auto h=port->handle=CreateFileA(("\\\\.\\"+path).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
    port->old.DCBlength=sizeof(DCB);
    check(h!=INVALID_HANDLE_VALUE && GetCommState(h,&port->old) && GetCommTimeouts(h,&port->timeouts),"COMポートを開けません");
    auto config=port->old;
    config.BaudRate=rate;
    config.ByteSize=8;
    config.Parity=NOPARITY;
    config.StopBits=ONESTOPBIT;
    config.fBinary=TRUE;
    config.fParity=config.fOutxCtsFlow=config.fOutxDsrFlow=config.fInX=config.fOutX=FALSE;
    check(SetCommState(h,&config),"通信設定失敗");
    port->configured=true;
    COMMTIMEOUTS t{MAXDWORD,0,0,0,3000};
    check(SetCommTimeouts(h,&t),"タイムアウト設定失敗");
    return ports.add(port);
}
static Value sendRaw(Args a,const string& data){
    DWORD count=0;
    check(WriteFile(ports.get(a[0])->handle,data.data(),DWORD(data.size()),&count,nullptr),"送信失敗");
    return hajimu_number(count);
}
static string readPort(Port& port,int waitMs,size_t capacity){
    auto h=port.handle;
    DWORD wait=static_cast<DWORD>(waitMs);
    COMMTIMEOUTS t{MAXDWORD,wait?MAXDWORD:0,wait,0,3000};
    char data[4096];
    DWORD count=0;
    check(SetCommTimeouts(h,&t) && ReadFile(h,data,static_cast<DWORD>(capacity),&count,nullptr),"受信失敗");
    return string(data,count);
}
#else
#include <termios.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
struct Port {
    string pending;
    int fd=-1;
    termios old{};
    bool configured=false;
    ~Port(){
        if(configured) tcsetattr(fd,TCSANOW,&old);
        if(fd>=0) ::close(fd);
    }
};
static Handles<shared_ptr<Port>> ports;
static Value openPort(int,Args a){
    string path=str(a[0]);
    int rate=integer(a[1]);
    check(rate==9600 || rate==115200,"9600/115200のみ対応");
    check(path.rfind("/dev/",0)==0 && path.find("..")==string::npos,"デバイス名が不正です");
    auto port=make_shared<Port>();
    int fd=port->fd=open(path.c_str(),O_RDWR|O_NONBLOCK|O_NOCTTY|O_CLOEXEC);
    check(fd>=0 && tcgetattr(fd,&port->old)==0,"シリアルポートを開けません");
    auto config=port->old;
    cfmakeraw(&config);
    config.c_cflag|=CLOCAL|CREAD;
    config.c_cflag&=~CSTOPB;
    check(cfsetspeed(&config,rate==9600?B9600:B115200)==0 && tcsetattr(fd,TCSANOW,&config)==0,"通信設定失敗");
    port->configured=true;
    return ports.add(port);
}
static Value sendRaw(Args a,const string& data){
    auto n=write(ports.get(a[0])->fd,data.data(),data.size());
    check(n>=0,"送信失敗");
    return hajimu_number(n);
}
static string readPort(Port& port,int waitMs,size_t capacity){
    pollfd p{port.fd,POLLIN,0};
    int rc=poll(&p,1,waitMs);
    check(rc>=0,"待機失敗");
    if(!rc) return "";
    char buf[4096];
    auto n=read(p.fd,buf,capacity);
    check(n>0,"受信失敗");
    return string(buf,n);
}
#endif
static Value sendText(int,Args a){return sendRaw(a,str(a[1]));}
enum class TextState { complete, incomplete, invalid };
struct TextPrefix { size_t length; TextState tail; };

// シリアル受信には文字の境界がない。完全な文字のみを返し、残りは同じポートに保持。
static TextPrefix utf8Prefix(const string& data){
    for(size_t i=0;i<data.size();){
        const unsigned char lead=data[i];
        if(lead>0 && lead<0x80){++i; continue;}
        const size_t width=lead>=0xc2 && lead<=0xdf ? 2 : lead>=0xe0 && lead<=0xef ? 3 :
                           lead>=0xf0 && lead<=0xf4 ? 4 : 0;
        if(!width) return {i,TextState::invalid};
        for(size_t n=1;n<width;n++){
            if(i+n==data.size()) return {i,TextState::incomplete};
            const unsigned char c=data[i+n];
            if((c&0xc0)!=0x80 || (n==1 && ((lead==0xe0 && c<0xa0) ||
               (lead==0xed && c>0x9f) || (lead==0xf0 && c<0x90) || (lead==0xf4 && c>0x8f))))
                return {i,TextState::invalid};
        }
        i+=width;
    }
    return {data.size(),TextState::complete};
}

static Value receive(int,Args a){
    auto& port=*ports.get(a[0]);
    int wait=integer(a[1],0,30000);
    using namespace std::chrono;
    auto deadline=steady_clock::now()+milliseconds(wait);
    for(;;){
        auto prefix=utf8Prefix(port.pending);
        if(prefix.length){
            auto result=textValue(port.pending.substr(0,prefix.length));
            port.pending.erase(0,prefix.length);
            return result;
        }
        check(prefix.tail!=TextState::invalid,"文字列にできないバイトです。バイト受信で取得してください");
        auto chunk=readPort(port,wait,4096-port.pending.size());
        if(chunk.empty()) return textValue("");
        port.pending+=chunk;
        wait=int(max<milliseconds::rep>(0,ceil<milliseconds>(deadline-steady_clock::now()).count()));
        // 期限後もバッファを1回判定する。完成しなかった末尾は次回に持ち越す。
        if(!wait){
            auto afterRead=utf8Prefix(port.pending);
            if(afterRead.tail==TextState::incomplete && !afterRead.length) return textValue("");
        }
    }
}
static Value sendBytes(int,Args a){
    int n=len(a[1]);
    check(n>0 && n<=1048576,"送信長は1～1048576バイトです");
    string data;
    data.reserve(n);
    // 全要素を確認してから一度だけ書き込む。不正な値で途中送信しない。
    for(int i=0;i<n;i++) data.push_back(static_cast<char>(integer(at(a[1],i),0,255)));
    return sendRaw(a,data);
}
static Value receiveBytes(int,Args a){
    auto& port=*ports.get(a[0]);
    int wait=integer(a[1],0,30000);
    string data;
    if(port.pending.empty()) data=readPort(port,wait,4096);
    else data.swap(port.pending);
    auto out=hajimu_array();
    for(unsigned char byte:data) hajimu_array_push(&out,hajimu_number(byte));
    return out;
}
static Value closePort(int,Args a){return ports.close(a[0]);}
PLUGIN("hajimu_serial",API("バイト送信","send_bytes",sendBytes,2),API("バイト受信","receive_bytes",receiveBytes,2),API("開く","open",openPort,2),API("送信","send",sendText,2),API("受信","receive",receive,2),API("閉じる","close",closePort,1))

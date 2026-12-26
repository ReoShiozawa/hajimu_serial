#define PACKAGE_VERSION "0.2.0"
#include "common.hpp"
#ifdef _WIN32
struct Port {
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
static string receiveRaw(Args a){
    auto h=ports.get(a[0])->handle;
    DWORD wait=integer(a[1],0,30000);
    COMMTIMEOUTS t{MAXDWORD,wait?MAXDWORD:0,wait,0,3000};
    char data[4096];
    DWORD count=0;
    check(SetCommTimeouts(h,&t) && ReadFile(h,data,sizeof(data),&count,nullptr),"受信失敗");
    return string(data,count);
}
#else
#include <termios.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
struct Port {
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
static string receiveRaw(Args a){
    pollfd p{ports.get(a[0])->fd,POLLIN,0};
    int rc=poll(&p,1,integer(a[1],0,30000));
    check(rc>=0,"待機失敗");
    if(!rc) return "";
    char buf[4096];
    auto n=read(p.fd,buf,sizeof(buf));
    check(n>0,"受信失敗");
    return string(buf,n);
}
#endif
static Value sendText(int,Args a){return sendRaw(a,str(a[1]));}
static Value receive(int,Args a){return textValue(receiveRaw(a));}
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
    auto data=receiveRaw(a);
    auto out=hajimu_array();
    for(unsigned char byte:data) hajimu_array_push(&out,hajimu_number(byte));
    return out;
}
static Value closePort(int,Args a){return ports.close(a[0]);}
PLUGIN("hajimu_serial",API("バイト送信","send_bytes",sendBytes,2),API("バイト受信","receive_bytes",receiveBytes,2),API("開く","open",openPort,2),API("送信","send",sendText,2),API("受信","receive",receive,2),API("閉じる","close",closePort,1))

#define PACKAGE_VERSION "0.3.0"
#include "common.hpp"
#include <chrono>
#include <cerrno>
#include <filesystem>
#include <thread>
struct Format {
    string parity="none";
    int stops=1;
};
static int baud(const Value& value){
    int rate=integer(value);
    for(int allowed:{1200,2400,4800,9600,19200,38400,57600,115200})
        if(rate==allowed) return rate;
    throw runtime_error("非対応の通信速度です");
}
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
static Value openWith(Args a,Format fmt){
    string path=str(a[0]);
    int rate=baud(a[1]);
    check(path.size()>=4 && path.size()<=6 && path.substr(0,3)=="COM" && path[3]!='0' &&
          path.find_first_not_of("0123456789",3)==string::npos,"COMポート名が不正です");
    auto port=make_shared<Port>();
    auto h=port->handle=CreateFileA(("\\\\.\\"+path).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
    port->old.DCBlength=sizeof(DCB);
    check(h!=INVALID_HANDLE_VALUE && GetCommState(h,&port->old) && GetCommTimeouts(h,&port->timeouts),"COMポートを開けません");
    auto config=port->old;
    config.BaudRate=rate;
    config.ByteSize=8;
    config.Parity=fmt.parity=="none"?NOPARITY:fmt.parity=="even"?EVENPARITY:ODDPARITY;
    config.StopBits=fmt.stops==1?ONESTOPBIT:TWOSTOPBITS;
    config.fBinary=TRUE;
    config.fParity=fmt.parity!="none";
    config.fOutxCtsFlow=config.fOutxDsrFlow=config.fInX=config.fOutX=FALSE;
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
#include <sys/ioctl.h>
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
static Value openWith(Args a,Format fmt){
    string path=str(a[0]);
    static const map<int,speed_t> speeds={{1200,B1200},{2400,B2400},{4800,B4800},
        {9600,B9600},{19200,B19200},{38400,B38400},{57600,B57600},{115200,B115200}};
    auto speed=speeds.at(baud(a[1]));
    check(path.rfind("/dev/",0)==0 && path.find("..")==string::npos,"デバイス名が不正です");
    auto port=make_shared<Port>();
    int fd=port->fd=open(path.c_str(),O_RDWR|O_NONBLOCK|O_NOCTTY|O_CLOEXEC);
    check(fd>=0 && tcgetattr(fd,&port->old)==0,"シリアルポートを開けません");
    auto config=port->old;
    cfmakeraw(&config);
    config.c_cflag|=CLOCAL|CREAD;
    config.c_cflag&=~(CSTOPB|PARENB|PARODD);
#ifdef CMSPAR
    config.c_cflag&=~CMSPAR;
#endif
    if(fmt.stops==2) config.c_cflag|=CSTOPB;
    if(fmt.parity!="none") config.c_cflag|=PARENB;
    if(fmt.parity=="odd") config.c_cflag|=PARODD;
    check(cfsetspeed(&config,speed)==0 && tcsetattr(fd,TCSANOW,&config)==0,"通信設定失敗");
    port->configured=true;
    termios actual{};
    auto mask=PARENB|CSTOPB|(fmt.parity=="none"?0:PARODD);
    check(tcgetattr(fd,&actual)==0 && ((actual.c_cflag^config.c_cflag)&mask)==0,
          "デバイスが通信形式に対応していません");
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
static Value openPort(int,Args a){return openWith(a,{});}
static Value openConfig(int,Args a){
    auto parity=str(a[2]);
    if(parity=="なし") parity="none";
    if(parity=="偶数") parity="even";
    if(parity=="奇数") parity="odd";
    check(parity=="none" || parity=="even" || parity=="odd","パリティが不正です");
    return openWith(a,{parity,integer(a[3],1,2)});
}
static Value devices(int,Args){
    vector<string> names;
#ifdef _WIN32
    char target[4096];
    for(int i=1;i<=999;i++){
        auto name="COM"+to_string(i);
        if(QueryDosDeviceA(name.c_str(),target,sizeof(target))) names.push_back(name);
    }
#else
    for(const auto& entry:filesystem::directory_iterator("/dev")){
        auto name=entry.path().filename().string();
        for(auto prefix:{"cu.","tty.","ttyUSB","ttyACM","ttyS","ttyAMA","ttyTHS","rfcomm"}){
            if(name.rfind(prefix,0)!=0) continue;
            error_code ec;
            if(entry.is_character_file(ec)) names.push_back(entry.path().string());
            break;
        }
    }
    sort(names.begin(),names.end());
#endif
    auto result=hajimu_array();
    for(const auto& name:names) hajimu_array_push(&result,textValue(name));
    return result;
}
static bool connected(Port& port){
#ifdef _WIN32
    DCB current{};
    current.DCBlength=sizeof(current);
    if(GetCommState(port.handle,&current)) return true;
    auto e=GetLastError();
    if(e==ERROR_DEVICE_NOT_CONNECTED || e==ERROR_INVALID_HANDLE || e==ERROR_GEN_FAILURE) return false;
    throw runtime_error("接続状態取得失敗");
#else
    pollfd p{port.fd,POLLIN,0};
    check(poll(&p,1,0)>=0,"接続状態取得失敗");
    return !(p.revents&(POLLHUP|POLLERR|POLLNVAL));
#endif
}
static Value isConnected(int,Args a){return hajimu_bool(connected(*ports.get(a[0])));}
static Value waitSent(int,Args a){
    using namespace chrono;
    auto& port=*ports.get(a[0]);
    auto deadline=steady_clock::now()+milliseconds(integer(a[1],0,30000));
    for(;;){
        check(connected(port),"切断されました");
#ifdef _WIN32
        COMSTAT status{};
        DWORD errors;
        check(ClearCommError(port.handle,&errors,&status),"送信状態取得失敗");
        auto pending=status.cbOutQue;
#else
        int pending;
        check(ioctl(port.fd,TIOCOUTQ,&pending)==0,"送信状態取得失敗");
#endif
        if(!pending) return hajimu_bool(true);
        auto now=steady_clock::now();
        if(now>=deadline) return hajimu_bool(false);
        this_thread::sleep_until(min(deadline,now+milliseconds(5)));
    }
}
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
static string byteData(const Value& bytes,bool allowEmpty){
    int n=len(bytes);
    check(n>=int(!allowEmpty) && n<=1048576,"送信長が範囲外です");
    string data;
    data.reserve(n);
    // Validate the entire buffer before writing even the first byte.
    for(int i=0;i<n;i++) data.push_back(static_cast<char>(integer(at(bytes,i),0,255)));
    return data;
}
static Value sendBytes(int,Args a){
    return sendRaw(a,byteData(a[1],false));
}
static Value sendAll(int argc,Args a){
    using namespace chrono;
    auto& port=*ports.get(a[0]);
    int wait=integer(a[2],0,30000);
    auto data=a[1].type==VALUE_STRING?str(a[1]):byteData(a[1],true);
    check(data.size()<=1048576,"送信長は最大1048576バイトです");
    size_t start=argc==4?integer(a[3],0,int(data.size())):0;
    size_t pos=start;
    if(pos==data.size()) return hajimu_number(pos);
    auto deadline=steady_clock::now()+milliseconds(wait);
    auto failed=[&](){
        errorText="送信失敗";
        return pos==start?hajimu_null():hajimu_number(pos);
    };
#ifdef _WIN32
    COMMTIMEOUTS saved{};
    check(GetCommTimeouts(port.handle,&saved),"タイムアウト取得失敗");
    auto settings=saved;
    settings.WriteTotalTimeoutMultiplier=0;
    bool ok=true;
#endif
    do {
#ifdef _WIN32
        // A zero Windows write timeout means unlimited, not nonblocking.
        auto left=ceil<milliseconds>(deadline-steady_clock::now()).count();
        settings.WriteTotalTimeoutConstant=DWORD(max<milliseconds::rep>(1,left));
        DWORD count=0;
        if(!SetCommTimeouts(port.handle,&settings) ||
           !WriteFile(port.handle,data.data()+pos,DWORD(data.size()-pos),&count,nullptr)){
            ok=false;
            break;
        }
        pos+=count;
        if(!count) break;
#else
        auto n=write(port.fd,data.data()+pos,data.size()-pos);
        if(n>0) pos+=size_t(n);
        else if(n<0 && errno==EINTR) continue;
        else if(!n || errno==EAGAIN || errno==EWOULDBLOCK){
            auto left=ceil<milliseconds>(deadline-steady_clock::now()).count();
            if(left<=0) break;
            pollfd p{port.fd,POLLOUT,0};
            int rc=poll(&p,1,int(left));
            if(rc<0 && errno==EINTR) continue;
            if(rc<0 || (p.revents&(POLLHUP|POLLERR|POLLNVAL))) return failed();
            if(!rc) break;
        }else return failed();
#endif
    }while(pos<data.size() && steady_clock::now()<deadline);
#ifdef _WIN32
    if(!SetCommTimeouts(port.handle,&saved) || !ok) return failed();
#endif
    return hajimu_number(pos);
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
static Value available(int,Args a){
    auto& port=*ports.get(a[0]);
#ifdef _WIN32
    DWORD errors;
    COMSTAT status{};
    check(ClearCommError(port.handle,&errors,&status),"受信量取得失敗");
    auto n=status.cbInQue;
#else
    int n=0;
    check(ioctl(port.fd,FIONREAD,&n)==0 && n>=0,"受信量取得失敗");
#endif
    return hajimu_number(double(n)+port.pending.size());
}
static Value discardInput(int,Args a){
    auto& port=*ports.get(a[0]);
#ifdef _WIN32
    check(PurgeComm(port.handle,PURGE_RXCLEAR),"受信破棄失敗");
#else
    check(tcflush(port.fd,TCIFLUSH)==0,"受信破棄失敗");
#endif
    port.pending.clear();
    return hajimu_bool(true);
}

// Keep partial frames intact across timeouts and API changes.
static Value readFrame(Port& port,size_t count,int wait){
    using namespace chrono;
    auto deadline=steady_clock::now()+milliseconds(wait);
    bool first=true;
    for(;;){
        if(count && port.pending.size()>=count){
            auto out=hajimu_array();
            for(size_t i=0;i<count;i++)
                hajimu_array_push(&out,hajimu_number(static_cast<unsigned char>(port.pending[i])));
            port.pending.erase(0,count);
            return out;
        }
        if(!count){
            auto end=port.pending.find('\n');
            if(end!=string::npos){
                auto line=port.pending.substr(0,end+1);
                check(utf8Prefix(line).tail==TextState::complete,"不正な行です。バイト受信で取得してください");
                auto out=textValue(line);
                port.pending.erase(0,end+1);
                return out;
            }
            check(port.pending.size()<4096,"行長超過。バイト受信で取得してください");
        }
        if(!first && !wait) break;
        first=false;
        auto chunk=readPort(port,wait,(count?count:4096)-port.pending.size());
        if(chunk.empty()) break;
        port.pending+=chunk;
        wait=int(max<milliseconds::rep>(0,ceil<milliseconds>(deadline-steady_clock::now()).count()));
    }
    return count?hajimu_array():textValue("");
}
static Value readLine(int,Args a){
    return readFrame(*ports.get(a[0]),0,integer(a[1],0,30000));
}
static Value readExact(int,Args a){
    return readFrame(*ports.get(a[0]),integer(a[1],1,4096),integer(a[2],0,30000));
}
PLUGIN("hajimu_serial",API("バイト送信","send_bytes",sendBytes,2),API("バイト受信","receive_bytes",receiveBytes,2),API("開く","open",openPort,2),API("送信","send",sendText,2),API("受信","receive",receive,2),API("閉じる","close",closePort,1),
    API("行受信","read_line",readLine,2),
    API("固定長受信","read_exact",readExact,3),
    API("受信可能数","available",available,1),
    API("受信破棄","discard_input",discardInput,1),
    API("デバイス一覧","list_devices",devices,0),
    API("設定して開く","open_config",openConfig,4),
    API("接続中","is_connected",isConnected,1),
    API("送信完了待機","wait_sent",waitSent,2),
    {"全バイト送信",safe<sendAll>,3,4},{"send_all",safe<sendAll>,3,4})

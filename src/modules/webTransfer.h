#pragma once

// Передача VPK через браузер: небольшой HTTP-сервер в домашней сети.
// Работает, пока открыт экран передачи, идёт загрузка или страница открыта в браузере.

static const char *webTransferPage = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Horizon</title><style>
@font-face{font-family:"Open Sans";src:url(/font.ttf);font-weight:300 800;font-display:swap}
*{box-sizing:border-box}html{background:#0b0c10}body{margin:0;min-height:100vh;color:#f5f9fc;font:17px/1.45 "Open Sans",sans-serif}
body:before{content:"";position:fixed;inset:0;z-index:-1;background:linear-gradient(transparent,rgba(0,0,0,.4)),radial-gradient(ellipse 83% 95% at 72% 30%,#25283a,#0b0c10)}
main{max-width:560px;margin:0 auto;padding:40px 20px}h1{font-size:26px;line-height:1.25;margin:0 0 20px}p{margin:0 0 24px;color:#aab6c2}
label,button{display:block;width:100%;padding:16px;border:0;border-radius:10px;background:rgba(220,232,245,.16);color:#f5f9fc;font:600 17px/1.3 "Open Sans",sans-serif;text-align:center;cursor:pointer}
label:hover,button:hover:enabled{background:rgba(220,232,245,.24)}button:focus-visible{outline:3px solid #8fb8ff;outline-offset:3px}
#drop.over{outline:2px dashed #8fb8ff;outline-offset:6px;border-radius:10px}
#file{position:absolute;opacity:0;width:1px;height:1px}#file:focus+label{outline:3px solid #8fb8ff;outline-offset:3px}
.row{margin-top:16px;padding:14px 16px;background:rgba(0,0,0,.36);border-radius:10px;overflow-wrap:anywhere}
.row small{display:block;color:#aab6c2}.bar{height:5px;margin-top:10px;background:rgba(220,232,245,.14);border-radius:3px;overflow:hidden}.bar i{display:block;height:100%;width:0;background:#4191ff}
.bar.run i{width:30%;animation:run 1.4s ease-in-out infinite alternate}@keyframes run{to{margin-left:70%}}
@media(prefers-reduced-motion:reduce){.bar.run i{animation:none;width:100%;opacity:.5}}
#ftp{display:flex;align-items:center;gap:12px;margin:0 0 28px;padding:14px 16px;background:rgba(0,0,0,.36);border-radius:10px}
#ftp>i{flex:none;width:10px;height:10px;border-radius:50%;background:#5b6677}#ftp.on>i{background:#5fd08a}
#ftp div{flex:1;min-width:0;overflow-wrap:anywhere}#ftp small{display:block;color:#aab6c2}
#ftp button{width:auto;padding:10px 16px;font-size:15px}button:disabled{opacity:.6;cursor:default}
.task{display:flex;align-items:center;gap:14px}.task>div{flex:1;min-width:0}.task>em{flex:none;font-style:normal;font-size:15px;color:#aab6c2}.task>em:empty{display:none}.task>span{flex:none;width:52px;height:52px;border-radius:8px;background:rgba(220,232,245,.1) center/cover}
h2{font-size:19px;margin:32px 0 0}#title{margin:0 0 4px}footer{margin-top:32px;text-align:center;color:#aab6c2;font-size:15px}
.bad small{color:#ff9d9d}.good small{color:#8fe0a8}[hidden]{display:none!important}</style></head><body><main>
<h1 id="page"></h1>
<section id="ftp" hidden><i></i><div><b id="ftpState"></b><small id="ftpAddress"></small></div><button id="ftpOn" hidden></button></section>
<h2 id="title"></h2><p id="hint"></p>
<div id="drop"><input id="file" type="file" multiple><label for="file" id="pick"></label></div><div id="list" aria-live="polite"></div>
<h2 id="queueTitle"></h2><div id="queue"></div><footer id="about"></footer></main><script>
var ru=(navigator.language||'').slice(0,2)==='ru',$=function(i){return document.getElementById(i)};
var T=ru?{page:'Horizon - менеджер загрузок',title:'Отправить на PS Vita',hint:'Выберите файлы VPK или перетащите их сюда.',pick:'Выбрать файлы',wait:'В очереди',done:'Готово. Игра появилась в библиотеке Horizon.',
type:'Подходят только файлы VPK.',space:'На приставке не хватает места.',busy:'Приставка уже принимает другой файл. Попробуйте позже.',bad:'Файл повреждён или это не VPK для PS Vita.',io:'Приставка не смогла сохранить файл.',net:'Нет связи с приставкой. Откройте на ней «Передача через браузер» и повторите.',mb:' МБ',gb:' ГБ',of:' из ',
ftp:'FTP-сервер',on:'включён',off:'выключен',ftpHint:'Нужен для папок и больших наборов файлов',enable:'Включить',enabling:'Включаю…',lost:'Нет связи с приставкой',lostHint:'Откройте на ней «Передача через браузер»',
queue:'Загрузки и установки',empty:'Сейчас ничего не скачивается и не устанавливается.',free:'свободно',downloading:'Загрузка',installing:'Установка',unpacking:'Распаковка данных',waiting:'В очереди',paused:'На паузе',receiving:'Приём по FTP'}
:{page:'Horizon - download manager',title:'Send to PS Vita',hint:'Choose VPK files or drop them here.',pick:'Choose files',wait:'Queued',done:'Done. It is now in the Horizon library.',
type:'Only VPK files are supported.',space:'Not enough space on the console.',busy:'The console is receiving another file. Try again later.',bad:'The file is damaged or is not a PS Vita VPK.',io:'The console could not save the file.',net:'No connection to the console. Open Browser transfer there and try again.',mb:' MB',gb:' GB',of:' of ',
ftp:'FTP server',on:'on',off:'off',ftpHint:'Use it for folders and large sets of files',enable:'Turn on',enabling:'Turning on…',lost:'No connection to the console',lostHint:'Open Browser transfer on it',
queue:'Downloads and installs',empty:'Nothing is downloading or installing.',free:'free',downloading:'Downloading',installing:'Installing',unpacking:'Unpacking data',waiting:'Queued',paused:'Paused',receiving:'Receiving over FTP'};
document.title=$('page').textContent=T.page;$('title').textContent=T.title;$('hint').textContent=T.hint;$('pick').textContent=T.pick;
var queue=[],active=false;
function add(files){for(var i=0;i<files.length;i++){var r=document.createElement('div');r.className='row';r.innerHTML='<b></b><small></small><div class="bar"><i></i></div>';
r.firstChild.textContent=files[i].name;r.children[1].textContent=T.wait;$('list').appendChild(r);
if(!/\.vpk$/i.test(files[i].name))end(r,'type');else queue.push({f:files[i],r:r})}next()}
function end(r,s){r.className='row '+(s==='done'?'good':'bad');r.children[1].textContent=T[s]||T.net;r.children[2].hidden=true}
function call(path,q,body,ok,progress){var x=new XMLHttpRequest();x.open('POST',path);x.setRequestHeader('X-Name',encodeURIComponent(q.f.name));
x.setRequestHeader('X-Size',q.f.size);x.setRequestHeader('X-More',queue.length);if(progress)x.upload.onprogress=progress;
x.onload=function(){if(x.status===200)ok();else fail(q,x.responseText)};x.onerror=function(){fail(q,'net')};x.send(body)}
function fail(q,s){active=false;end(q.r,s);next()}
function next(){if(active||!queue.length)return;active=true;var q=queue.shift();call('/begin',q,null,function(){call('/upload',q,q.f,function(){active=false;end(q.r,'done');next()},
function(e){if(!e.lengthComputable)return;var m=1048576;q.r.children[1].textContent=(e.loaded/m).toFixed(1)+T.of+(e.total/m).toFixed(1)+T.mb;q.r.querySelector('i').style.width=100*e.loaded/e.total+'%'})})}
$('file').onchange=function(){add(this.files);this.value=''};
$('queueTitle').textContent=T.queue;
function size(n){var g=n>=1073741824;var s=(n/(g?1073741824:1048576)).toFixed(g||n<10485760?1:0);return(ru?s.replace('.',','):s)+(g?T.gb:T.mb)}
var ftpAsked=0,rows={};
function drawFtp(s){var on=s&&s.ftp.on,wait=!on&&Date.now()-ftpAsked<8000;$('ftp').hidden=false;$('ftp').className=on?'on':'';
$('ftpState').textContent=s?T.ftp:T.lost;$('ftp').setAttribute('aria-label',T.ftp+': '+(on?T.on:T.off));$('ftpOn').hidden=!s||on;$('ftpOn').disabled=wait;$('ftpOn').textContent=wait?T.enabling:T.enable;
$('ftpAddress').textContent=on?s.ftp.ip+':'+s.ftp.port:s?T.ftpHint:T.lostHint}
function left(s){var m=Math.ceil(s/60),h=Math.floor(m/60);if(s<60)return ru?'< 1 мин':'< 1 min';return'~'+(h?h+(ru?' ч ':' h '):'')+(m%60||!h?m%60+(ru?' мин':' min'):'')}
function drawQueue(list){var box=$('queue'),seen={};list.forEach(function(t){seen[t.id]=1;var r=rows[t.id];
if(!r){r=rows[t.id]=document.createElement('div');r.className='row task';r.innerHTML='<span></span><div><b></b><small></small><div class="bar"><i></i></div></div><em></em>'}
var p=r.firstChild;if(p.title!==t.icon){p.title=t.icon;p.style.backgroundImage=t.icon?'url("'+encodeURI(decodeURI(t.icon)).replace(/"/g,'%22')+'")':''}var c=r.children[1].children;c[0].textContent=t.title;var d=T[t.state];if(t.received)d+=' · '+size(t.received)+(t.total?T.of+size(t.total):'');if(t.speed)d+=' · '+size(t.speed)+(ru?'/с':'/s');c[1].textContent=d;
r.speed=t.state==='downloading'&&t.speed?(r.speed?r.speed*.8+t.speed*.2:t.speed):0;r.lastChild.textContent=r.speed&&t.total>t.received?left((t.total-t.received)/r.speed):'';
var known=t.state==='downloading'&&t.total,run=t.state==='installing'||t.state==='unpacking';c[2].hidden=!known&&!run;c[2].className=run?'bar run':'bar';
r.querySelector('i').style.width=known?Math.min(100,100*t.received/t.total)+'%':''});
for(var id in rows)if(!seen[id]){rows[id].remove();delete rows[id]}
list.forEach(function(t,i){if(box.children[i]!==rows[t.id])box.insertBefore(rows[t.id],box.children[i]||null)});
var e=$('empty');if(!list.length&&!e){e=document.createElement('p');e.id='empty';e.style.margin='10px 0 0';e.textContent=T.empty;box.appendChild(e)}else if(list.length&&e)e.remove()}
function poll(){var x=new XMLHttpRequest();x.open('GET','/status');x.timeout=4000;x.onloadend=function(){var s=null;try{if(x.status===200)s=JSON.parse(x.responseText)}catch(e){}
drawFtp(s);if(s){drawQueue(s.tasks);$('about').textContent='Horizon '+s.version+(s.free?' · '+T.free+' '+size(s.free)+(s.space?T.of+size(s.space):''):'')}setTimeout(poll,document.hidden?5000:s?1000:2500)};x.send()}poll();
$('ftpOn').onclick=function(){ftpAsked=Date.now();this.disabled=true;this.textContent=T.enabling;var x=new XMLHttpRequest();x.open('POST','/ftp');x.setRequestHeader('X-Name','ftp');x.send()};
document.ondragover=function(e){e.preventDefault();$('drop').className='over'};document.ondragleave=function(){$('drop').className=''};
document.ondrop=function(e){e.preventDefault();$('drop').className='';add(e.dataTransfer.files)};
</script></body></html>)HTML";

struct WebTransfer {
    struct Package {
        std::string path, name, title, titleId, version;
    };
    struct Progress {
        std::string name;
        uint64_t received = 0, total = 0;
        double bytesPerSecond = 0;
    };
    struct Request {
        std::string method, path, rest;
        std::map<std::string, std::string> headers;
        std::string header(const char *name) const {
            auto it = headers.find(name);
            return it == headers.end() ? "" : it->second;
        }
    };
    struct Client {
        WebTransfer *server;
        int fd;
    };
    static constexpr int maxClients = 6;
    // Минута без страницы и запас на редкий опрос из фоновой вкладки.
    static constexpr Uint32 clientTimeout = 65000;

    SDL_Thread *thread = nullptr;
    std::atomic<bool> stopping{false}, done{false}, running{false}, receiving{false}, ftpRequested{false};
    std::atomic<int> clients{0}, port{0};
    std::atomic<Uint32> clientSeenAt{0}; // Последний запрос страницы.
    std::atomic<Uint32> batchUntil{0}; // Между файлами одной отправки сервер не закрываем.
    std::mutex mutex;
    std::string ip;
    // Под mutex.
    Progress current;
    std::map<std::string, std::string> icons; // BMP по ID задания.
    std::string status; // JSON для страницы, его готовит главный поток.
    std::vector<Package> finished;
    // Только главный поток.
    Uint32 sampleAt = 0, retryAt = 0, statusAt = 0;
    uint64_t sampleBytes = 0;
    double speed = 0;

    static std::string directory() {
#ifdef __vita__
        return "ux0:vpk";
#else
        return "build/vpk";
#endif
    }
    // Адрес с указанным именем или IP. Обычный порт 80 браузер подставит сам.
    std::string address(const std::string &host) const {
        const int number = port.load();
        return "http://" + host + (number == 80 ? "" : ":" + std::to_string(number));
    }
    Progress progress() {
        std::lock_guard<std::mutex> lock(mutex);
        Progress copy = current;
        copy.bytesPerSecond = speed;
        return copy;
    }
    void publishStatus(std::string json) {
        std::lock_guard<std::mutex> lock(mutex);
        status = std::move(json);
    }
    void setIcon(const std::string &id, std::string image) {
        std::lock_guard<std::mutex> lock(mutex);
        icons[id] = std::move(image);
    }
    void keepIcons(const std::set<std::string> &ids) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto it = icons.begin(); it != icons.end();)
            it = ids.count(it->first) ? std::next(it) : icons.erase(it);
    }
    static std::string quoted(const std::string &value) {
        std::string out = "\"";
        for (char c : value) {
            if (c == '"' || c == '\\')
                out.push_back('\\');
            out.push_back((unsigned char)c < 32 ? ' ' : c);
        }
        return out + '"';
    }
    std::vector<Package> takeFinished() {
        std::lock_guard<std::mutex> lock(mutex);
        return std::exchange(finished, {});
    }
    // Оставляет только безопасное имя файла внутри ux0:vpk.
    static std::string safeName(const std::string &encoded) {
        std::string name;
        for (size_t i = 0; i < encoded.size(); ++i) {
            int value = (unsigned char)encoded[i];
            if (value == '%' && i + 2 < encoded.size() &&
                std::isxdigit((unsigned char)encoded[i + 1]) &&
                std::isxdigit((unsigned char)encoded[i + 2])) {
                value = std::stoi(encoded.substr(i + 1, 2), nullptr, 16);
                i += 2;
            }
            name.push_back(value < 32 || value == 127 || std::strchr("/\\:*?\"<>|", value) ? '_'
                                                                                          : (char)value);
        }
        while (!name.empty() && (name[0] == '.' || name[0] == ' '))
            name.erase(0, 1);
        if (name.size() < 5)
            return {};
        std::string ext = name.substr(name.size() - 4);
        for (char &c : ext)
            c = (char)std::tolower((unsigned char)c);
        if (ext != ".vpk")
            return {};
        name.resize(name.size() - 4);
        if (name.size() > 120) {
            size_t end = 120;
            while (end && ((unsigned char)name[end] & 0xC0) == 0x80)
                --end; // Не режем букву UTF-8 пополам.
            name.resize(end);
        }
        return name + ".vpk";
    }
    bool waitFor(int fd, bool write, int milliseconds) const {
        const Uint32 until = SDL_GetTicks() + (Uint32)milliseconds;
        while (!stopping && !SDL_TICKS_PASSED(SDL_GetTicks(), until))
            if (socketReady(fd, write, 200))
                return true;
        return false;
    }
    bool sendAll(int fd, const std::string &data) const {
        for (size_t sent = 0; sent < data.size();) {
            if (!waitFor(fd, true, 10000))
                return false;
            const ssize_t count = ::send(fd, data.data() + sent, data.size() - sent, 0);
            if (count <= 0)
                return false;
            sent += (size_t)count;
        }
        return true;
    }
    bool reply(int fd, int status, const std::string &body, const char *type = "text/plain",
               const char *cache = "no-store") const {
        return sendAll(fd, "HTTP/1.1 " + std::to_string(status) + (status == 200 ? " OK" : " Error") +
                               "\r\nContent-Type: " + type +
                               (std::strncmp(type, "text", 4) ? "" : "; charset=utf-8") +
                               "\r\nContent-Length: " +
                               std::to_string(body.size()) +
                               "\r\nCache-Control: " + cache + "\r\nReferrer-Policy: no-referrer\r\n"
                               "X-Frame-Options: DENY\r\nConnection: close\r\n\r\n" + body);
    }
    bool readRequest(int fd, Request &request) const {
        std::string data;
        size_t end;
        const Uint32 until = SDL_GetTicks() + 10000;
        while ((end = data.find("\r\n\r\n")) == std::string::npos) {
            char buffer[2048];
            if (data.size() > 16384 || SDL_TICKS_PASSED(SDL_GetTicks(), until) ||
                !waitFor(fd, false, 10000))
                return false;
            const ssize_t count = recv(fd, buffer, sizeof buffer, 0);
            if (count <= 0)
                return false;
            data.append(buffer, (size_t)count);
        }
        request.rest = data.substr(end + 4);
        std::istringstream lines(data.substr(0, end));
        std::string line;
        std::getline(lines, line);
        std::istringstream(line) >> request.method >> request.path;
        request.path = request.path.substr(0, request.path.find('?'));
        while (std::getline(lines, line)) {
            const size_t colon = line.find(':');
            if (colon == std::string::npos)
                continue;
            std::string name = line.substr(0, colon), value = line.substr(colon + 1);
            for (char &c : name)
                c = (char)std::tolower((unsigned char)c);
            while (!value.empty() && std::isspace((unsigned char)value.back()))
                value.pop_back();
            value.erase(0, std::min(value.size(), value.find_first_not_of(" \t")));
            request.headers[name] = value;
        }
        return true;
    }
    // Возвращает пустую строку, если файл можно принять.
    static std::string refusal(const std::string &name, const std::string &size, uint64_t &bytes) {
        bytes = std::strtoull(size.c_str(), nullptr, 10);
        if (name.empty())
            return "type";
        if (!bytes)
            return "bad";
        const StorageInfo storage = readStorageInfo();
        if (storage.valid && storage.freeBytes < bytes + (32ull << 20))
            return "space";
        return {};
    }
    std::string receiveFile(int fd, const Request &request, const std::string &name, uint64_t total) {
        makeDirectories(directory());
        const std::string target = directory() + "/" + name, part = target + ".part";
        BigFile file;
        if (!file.open(part, BigFile::writing))
            return "io";
        std::vector<char> buffer(256 * 1024);
        uint64_t received = 0;
        size_t used = (size_t)std::min<uint64_t>(request.rest.size(), total);
        std::memcpy(buffer.data(), request.rest.data(), used);
        std::string problem;
        for (;;) {
            // Пишем крупными блоками: мелкие записи на карту памяти заметно медленнее.
            if (used == buffer.size() || received + used == total) {
                if (!file.write(buffer.data(), used)) {
                    problem = "io";
                    break;
                }
                received += used;
                used = 0;
                std::lock_guard<std::mutex> lock(mutex);
                current.received = received;
                if (received == total)
                    break;
            }
            if (!waitFor(fd, false, 20000)) {
                problem = "net";
                break;
            }
            const ssize_t count =
                recv(fd, buffer.data() + used,
                     (size_t)std::min<uint64_t>(buffer.size() - used, total - received - used), 0);
            if (count <= 0) {
                problem = "net";
                break;
            }
            used += (size_t)count;
        }
        if (!file.close() && problem.empty())
            problem = "io";
        Package package;
        if (problem.empty()) {
            std::vector<uint8_t> data;
            if (zipReadEntry(part, "sce_sys/param.sfo", data)) {
                auto meta = parseSfo(data);
                package.titleId = meta["TITLE_ID"];
                package.title = cleanTitle(meta["TITLE"]);
                package.version = meta["APP_VER"];
            }
            if (!validId(package.titleId))
                problem = "bad";
        }
        if (problem.empty()) {
            package.path = target;
            std::remove(target.c_str());
            // Прежний файл с этим именем может быть занят установкой.
            for (int i = 2; std::rename(part.c_str(), package.path.c_str()) != 0; ++i) {
                if (i > 9) {
                    problem = "io";
                    break;
                }
                package.path = target.substr(0, target.size() - 4) + " (" + std::to_string(i) + ").vpk";
            }
        }
        if (!problem.empty()) {
            std::remove(part.c_str());
            return problem;
        }
        package.name = name;
        if (package.title.empty())
            package.title = name.substr(0, name.size() - 4);
        std::lock_guard<std::mutex> lock(mutex);
        finished.push_back(std::move(package));
        return {};
    }
    void handle(int fd) {
        Request request;
        if (!readRequest(fd, request))
            return;
        clientSeenAt = std::max(1u, SDL_GetTicks());
        if (request.method == "GET") {
            if (request.path == "/")
                reply(fd, 200, webTransferPage, "text/html");
            else if (request.path == "/font.ttf") {
#ifdef __vita__
                const char *path = "app0:assets/fonts/OpenSans.ttf";
#else
                const char *path = "assets/fonts/OpenSans.ttf";
#endif
                BigFile file;
                std::string font;
                if (file.open(path, BigFile::reading)) {
                    font.resize((size_t)file.size());
                    if (!file.seek(0) || !file.read(&font[0], font.size()))
                        font.clear();
                }
                reply(fd, font.empty() ? 404 : 200, font, "font/ttf", "max-age=604800");
            } else if (request.path == "/status") {
                std::string json;
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    json = status;
                }
                reply(fd, json.empty() ? 503 : 200, json, "application/json");
            } else if (request.path.rfind("/icon/", 0) == 0) {
                std::string image;
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    auto it = icons.find(request.path.substr(6));
                    if (it != icons.end())
                        image = it->second;
                }
                reply(fd, image.empty() ? 404 : 200, image, "image/bmp");
            } else
                reply(fd, 404, "");
            return;
        }
        const bool upload = request.path == "/upload";
        if (request.method != "POST" || (!upload && request.path != "/begin" && request.path != "/ftp")) {
            reply(fd, 404, "");
            return;
        }
        // Свой заголовок обязателен: чужой сайт в браузере добавить его не сможет.
        if (request.header("x-name").empty()) {
            reply(fd, 403, "");
            return;
        }
        if (request.path == "/ftp") {
            ftpRequested = true;
            reply(fd, 200, "");
            return;
        }
        uint64_t total = 0;
        const std::string name = safeName(request.header("x-name"));
        std::string problem = refusal(name, request.header(upload ? "content-length" : "x-size"), total);
        if (!upload) {
            if (problem.empty() && receiving)
                problem = "busy";
            if (problem.empty())
                batchUntil = SDL_GetTicks() + 5000;
            reply(fd, problem.empty() ? 200 : 409, problem);
            return;
        }
        bool idle = false;
        if (problem.empty() && !receiving.compare_exchange_strong(idle, true))
            problem = "busy";
        else if (problem.empty()) {
            {
                std::lock_guard<std::mutex> lock(mutex);
                current = {name, 0, total, 0};
            }
            startupMark("web_transfer.receive.begin");
            if (request.header("expect").empty() || sendAll(fd, "HTTP/1.1 100 Continue\r\n\r\n"))
                problem = receiveFile(fd, request, name, total);
            else
                problem = "net";
            startupMark("web_transfer.receive.end", problem.empty() ? "ok" : problem.c_str());
            if (request.header("x-more") != "0" && !request.header("x-more").empty())
                batchUntil = SDL_GetTicks() + 5000;
            else
                batchUntil = SDL_GetTicks() + 500; // Время отдать ответ браузеру.
            receiving = false;
        }
        reply(fd, problem.empty() ? 200 : 409, problem);
    }
    static int runClient(void *raw) {
        std::unique_ptr<Client> client(static_cast<Client *>(raw));
        client->server->handle(client->fd);
        // Даем браузеру дочитать ответ, иначе он увидит обрыв связи.
        shutdown(client->fd, SHUT_WR);
        char rest[2048];
        const Uint32 until = SDL_GetTicks() + 1000;
        while (!SDL_TICKS_PASSED(SDL_GetTicks(), until) && client->server->waitFor(client->fd, false, 300))
            if (recv(client->fd, rest, sizeof rest, 0) <= 0)
                break;
        close(client->fd);
        client->server->clients.fetch_sub(1);
        return 0;
    }
    int listenOn(int number) const {
        const int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
            return -1;
        int on = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
        sockaddr_in local{};
        local.sin_family = AF_INET;
        local.sin_port = htons((uint16_t)number);
        local.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(fd, (sockaddr *)&local, sizeof local) < 0 || listen(fd, 8) < 0) {
            char detail[48];
            std::snprintf(detail, sizeof detail, "port=%d errno=%d", number, errno);
            startupMark("web_transfer.listen.failed", detail);
            close(fd);
            return -1;
        }
        return fd;
    }
    static int run(void *raw) {
        auto &self = *static_cast<WebTransfer *>(raw);
        int fd = -1;
        for (int number : {80, 8080, 8081}) {
            if ((fd = self.listenOn(number)) < 0)
                continue;
            self.port = number;
            break;
        }
        if (fd >= 0) {
            self.running = true;
            startupMark("web_transfer.started", std::to_string(self.port.load()).c_str());
            while (!self.stopping) {
                if (!socketReady(fd, false, 200))
                    continue;
                const int accepted = accept(fd, nullptr, nullptr);
                if (accepted < 0) {
                    startupMark("web_transfer.accept.failed");
                    break;
                }
#ifndef __vita__
                int on = 1;
                setsockopt(accepted, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
                if (self.clients.load() >= maxClients) {
                    close(accepted);
                    continue;
                }
                self.clients.fetch_add(1);
                auto *client = new Client{&self, accepted};
                SDL_Thread *worker = SDL_CreateThread(runClient, "web-client", client);
                if (worker)
                    SDL_DetachThread(worker);
                else {
                    delete client;
                    close(accepted);
                    self.clients.fetch_sub(1);
                }
            }
            close(fd);
        }
        self.stopping = true;
        self.running = false;
        while (self.clients.load() > 0)
            SDL_Delay(10);
        startupMark("web_transfer.stopped");
        self.done = true;
        return 0;
    }
    bool active() const {
        const Uint32 until = batchUntil.load(), seen = clientSeenAt.load();
        return receiving || (seen && SDL_GetTicks() - seen < clientTimeout) || (until && !SDL_TICKS_PASSED(SDL_GetTicks(), until));
    }
    // После паузы системы сервер вернётся, если страница в браузере ещё открыта.
    // Запускает сервер для открытого экрана и останавливает, когда он больше не нужен.
    // Остановка не задерживает кадр: поток завершается сам.
    void update(const DeviceStatus &status, bool open) {
        const bool online = status.network == 1 && !status.ip.empty() && status.ip != "0.0.0.0";
        const bool wanted = online && (open || active());
        if (thread && done)
            join();
        if (thread && (!wanted || ip != status.ip))
            stopping = true;
        if (!thread && wanted && (!retryAt || SDL_TICKS_PASSED(SDL_GetTicks(), retryAt))) {
            ip = status.ip;
            stopping = done = false;
            batchUntil = 0;
            retryAt = SDL_GetTicks() + 2000;
            thread = SDL_CreateThread(run, "web-transfer", this);
        }
        if (!open)
            retryAt = 0;
    }
    // Пересчитывает скорость. Возвращает true, когда экран нужно обновить.
    bool sample() {
        const Uint32 now = SDL_GetTicks();
        if (!receiving) {
            const bool changed = sampleAt != 0;
            sampleAt = 0;
            sampleBytes = 0;
            speed = 0;
            return changed;
        }
        if (sampleAt && now - sampleAt < 500)
            return false;
        std::lock_guard<std::mutex> lock(mutex);
        if (sampleAt && current.received >= sampleBytes)
            speed = (double)(current.received - sampleBytes) * 1000. / (now - sampleAt);
        sampleAt = now ? now : 1;
        sampleBytes = current.received;
        return true;
    }
    void join() {
        SDL_WaitThread(thread, nullptr);
        thread = nullptr;
    }
    void stop() {
        stopping = true;
        if (thread)
            join();
    }
    ~WebTransfer() { stop(); }
};

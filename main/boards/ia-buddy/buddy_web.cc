#include "buddy_web.h"

#include <cJSON.h>
#include <esp_app_desc.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#define TAG "BuddyWeb"

namespace {

const char kPage[] = R"HTML(<!DOCTYPE html>
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Valis</title><link rel="manifest" href="/manifest.json"><meta name="theme-color" content="#14202b">
<style>
body{font-family:system-ui,sans-serif;background:#14202b;color:#f3e2bd;margin:0;padding:16px;max-width:520px;margin:auto}
h1{font-size:1.6em;margin:.2em 0}h2{font-size:1.1em;margin:0 0 .6em;color:#ffb43c}
section{background:#1d2d3a;border-radius:12px;padding:14px;margin:12px 0}
input,button,select{font-size:1em;border-radius:8px;border:0;padding:9px}
input[type=text]{background:#f3e2bd;color:#14202b;width:100%;box-sizing:border-box}
input[type=number],input[type=time]{background:#f3e2bd;color:#14202b;width:5.5em}
input[type=range]{padding:0;width:60%;vertical-align:middle}input[type=checkbox]{transform:scale(1.3);margin:0 6px}
button{background:#c2466a;color:#fff;cursor:pointer;margin-top:8px}
.fila{display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin:6px 0}
.alarma{display:flex;justify-content:space-between;align-items:center;padding:6px 0;border-bottom:1px solid #2e4252;gap:8px}
.alarma button{margin:0;padding:6px 10px;background:#3e6e78}
.dias label{display:inline-block;margin:2px 4px 2px 0}
.nota{font-size:.85em;color:#9c927c}#msg{min-height:1.3em;color:#8ce0a0;position:sticky;top:0;background:#14202b;padding:4px 0}
progress{width:100%;height:14px}
.barra{background:#2e4252;border-radius:6px;height:10px;overflow:hidden;margin:2px 0 8px}.barra div{background:#ffb43c;height:100%}
</style></head><body>
<h1>Valis</h1><div id="msg"></div>
<section><h2>Estado</h2><div id="estado" class="nota">...</div>
<div class="nota" style="margin-top:6px"><a href="/control" style="color:#ffb43c">Control remoto para el celular</a> · <a href="https://xiaozhi.me" target="_blank" style="color:#ffb43c">Personalidad y voz (xiaozhi.me)</a></div></section>
<section><h2>Memoria</h2><div id="memoria"></div></section>
<section><h2>Clima</h2>
<div class="nota">Ciudad actual: <b id="ciudad">...</b></div>
<div class="fila"><input type="text" id="nueva" placeholder="Ej.: Rosario, Mar del Plata"><button onclick="ciudad()">Cambiar ciudad</button></div>
</section>
<section><h2>Pantalla</h2>
<div class="fila">Brillo normal <input type="range" id="brillo" min="5" max="100" onchange="brillo()"> <span id="brv"></span>%</div>
<div class="fila">Volver a la carita después de <input type="number" id="carita_seg" min="0" max="600" onchange="opc({carita_seg:+this.value})"> s</div>
<div class="nota">Con 0 no vuelve sola.</div>
</section>
<section><h2>Sonido</h2>
<div class="fila">Volumen <input type="range" id="volumen" min="0" max="100" onchange="volumen()"> <span id="vov"></span>%</div>
<div class="fila"><label><input type="checkbox" id="silenciado" onchange="post('/api/microfono',{silenciado:this.checked})">Micrófono silenciado</label></div>
<button onclick="post('/api/probar',{})">Probar la alarma</button>
</section>
<section><h2>Alarmas</h2><div id="lista"></div>
<div class="fila" style="margin-top:10px">Temporizador de <input type="number" id="min" min="1" max="1440" value="10"> min <button onclick="temp()">Poner</button></div>
<div class="fila">Alarma a las <input type="time" id="hhmm" value="07:30"></div>
<div class="dias" id="dias"></div>
<div class="nota">Sin días marcados suena una sola vez.</div>
<button onclick="alarma()">Poner alarma</button>
</section>
<section><h2>Modo noche</h2>
<div class="fila">Brillo de noche <input type="range" id="noche_brillo" min="1" max="40" onchange="opc({noche_brillo:+this.value})"> <span id="nbv"></span>%</div>
<div class="fila"><label><input type="checkbox" id="noche_auto" onchange="opc({noche_auto:this.checked})">Dormirse solo</label>
de <input type="time" id="noche_desde" onchange="opc({noche_desde:this.value})"> a <input type="time" id="noche_hasta" onchange="opc({noche_hasta:this.value})"></div>
<div class="nota">A la hora de despertar sale solo del modo noche. Siempre se puede despertar con la perilla.</div>
</section>
<section><h2>Voz en off</h2>
<div class="fila"><label><input type="checkbox" id="preguntas_pantalla" onchange="opc({preguntas_pantalla:this.checked})">Las preguntas por la hora, el clima o las alarmas cambian de pantalla</label></div>
<div class="fila"><label><input type="checkbox" id="seguir_escuchando" onchange="opc({seguir_escuchando:this.checked})">Seguir escuchando después de contestar</label></div>
</section>
<section><h2>Actualizar</h2>
<div class="fila"><b>Firmware</b> <input type="file" id="f_fw" accept=".bin"> <button onclick="subir('f_fw','/api/firmware')">Instalar</button></div>
<div class="nota">El archivo <i>4_firmware_0x20000.bin</i> que te pasa Claude. Si el nuevo no arranca bien, vuelve solo al anterior.</div>
<div class="fila"><b>Caritas y palabra</b> <input type="file" id="f_as" accept=".bin"> <button onclick="subir('f_as','/api/recursos')">Cargar</button></div>
<div class="nota">El archivo que va en 0x800000. Usá solo archivos armados para este Buddy.</div>
<progress id="prog" value="0" max="100" style="display:none"></progress>
</section>
<script>
const D=['L','M','X','J','V','S','D'],B=[1,2,3,4,5,6,0];
document.getElementById('dias').innerHTML=D.map((d,i)=>'<label><input type="checkbox" id="d'+B[i]+'">'+d+'</label>').join('');
let ocupado=false;
function $(i){return document.getElementById(i)}
function msg(t){$('msg').textContent=t;if(t)setTimeout(()=>{if($('msg').textContent==t)$('msg').textContent=''},6000)}
async function post(u,d){try{const r=await fetch(u,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(d)});const j=await r.json();msg(j.mensaje||'');cargar();return j}catch(e){msg('No responde el Buddy')}}
function opc(o){post('/api/opciones',o)}
function ciudad(){const c=$('nueva').value.trim();if(c){msg('Buscando...');post('/api/ciudad',{ciudad:c})}}
function brillo(){const b=+$('brillo').value;$('brv').textContent=b;post('/api/brillo',{brillo:b})}
function volumen(){const v=+$('volumen').value;$('vov').textContent=v;post('/api/volumen',{volumen:v})}
function temp(){post('/api/temporizador',{minutos:+$('min').value})}
function alarma(){const p=$('hhmm').value.split(':');let d=0;for(let k=0;k<7;k++)if($('d'+k).checked)d|=1<<k;post('/api/alarma',{hora:+p[0],minuto:+p[1],dias:d})}
function borrar(id){post('/api/borrar',{id:id})}
function tiempo(s){s=Math.max(0,Math.floor(s));const h=Math.floor(s/3600),m=Math.floor(s%3600/60);return h?h+' h '+m+' min':m+' min '+(s%60)+' s'}
function set(i,v){const e=$(i);if(document.activeElement===e)return;if(e.type=='checkbox')e.checked=!!v;else e.value=v}
async function cargar(){if(ocupado)return;let j;try{j=await (await fetch('/api/estado')).json()}catch(e){return}
$('ciudad').textContent=j.ciudad;
set('brillo',j.brillo);$('brv').textContent=j.brillo;set('volumen',j.volumen);$('vov').textContent=j.volumen;set('silenciado',j.silenciado);
const o=j.opciones;for(const k in o)if($(k))set(k,o[k]);$('nbv').textContent=o.noche_brillo;
const e=j.estado;$('estado').innerHTML=(j.noche?'<b>En modo noche</b> (usa el brillo de noche)<br>':'')+'Versión '+e.version+' ('+e.compilado+')<br>WiFi: '+e.ip+(e.wifi?' · señal '+e.wifi+' dBm':'')+'<br>Prendido hace '+tiempo(e.encendido_seg)+' · memoria libre '+e.memoria_kb+' KB';
const m=e.memoria;if(m){const mb=b=>(b/1048576).toFixed(1)+' MB',kb=b=>Math.round(b/1024)+' KB';
const fila=(t,u,tot,f)=>'<div class="nota">'+t+': '+f(u)+' de '+f(tot)+' ('+Math.round(u*100/Math.max(tot,1))+'%)</div><div class="barra"><div style="width:'+Math.min(100,u*100/Math.max(tot,1))+'%"></div></div>';
$('memoria').innerHTML='<div class="nota">Memoria flash total: '+mb(m.flash_total)+'</div>'+
fila('Firmware',m.firmware_usado,m.firmware_lugar,mb)+fila('Caritas y palabra',m.caritas_usado,m.caritas_lugar,mb)+
(m.ajustes_lugar?fila('Ajustes guardados (entradas)',m.ajustes_usado,m.ajustes_lugar,x=>x):'')+
fila('RAM interna en uso',m.ram_total-m.ram_libre,m.ram_total,kb)+fila('PSRAM en uso',m.psram_total-m.psram_libre,m.psram_total,mb)}
const l=$('lista');l.innerHTML=j.alarmas.length?'':'<div class="nota">No hay alarmas activas.</div>';
for(const a of j.alarmas){const d=document.createElement('div');d.className='alarma';
d.innerHTML='<span>'+(a.temporizador?'Temporizador':'Alarma')+' de las <b>'+a.hora+'</b>'+(a.repite?' · '+a.repite:'')+(a.falta_seg>=0?' (faltan '+tiempo(a.falta_seg)+')':'')+'</span>';
const x=document.createElement('button');x.textContent='Borrar';x.onclick=()=>borrar(a.id);d.appendChild(x);l.appendChild(d)}}
function subir(campo,url){const f=$(campo).files[0];if(!f){msg('Elegí un archivo');return}
if(!confirm('¿Cargar '+f.name+'? El Buddy se va a reiniciar.'))return;
ocupado=true;const p=$('prog');p.style.display='block';p.value=0;msg('Subiendo...');
const x=new XMLHttpRequest();x.open('POST',url);x.setRequestHeader('Content-Type','application/octet-stream');
x.upload.onprogress=e=>{if(e.lengthComputable)p.value=e.loaded*100/e.total};
x.onload=()=>{let j={};try{j=JSON.parse(x.responseText)}catch(e){}msg(j.mensaje||('Error '+x.status));
if(j.ok){msg('Listo. El Buddy se reinicia; esta página se recarga sola en 20 segundos.');setTimeout(()=>location.reload(),20000)}else{ocupado=false;p.style.display='none'}};
x.onerror=()=>{msg('Se cortó la conexión');ocupado=false;p.style.display='none'};x.send(f)}
cargar();setInterval(cargar,5000);
</script></body></html>)HTML";

const char kControl[] = R"HTML(<!DOCTYPE html>
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<meta name="apple-mobile-web-app-capable" content="yes"><meta name="mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-title" content="Valis"><meta name="theme-color" content="#14202b">
<link rel="manifest" href="/manifest.json">
<title>Valis</title>
<style>
body{font-family:system-ui,sans-serif;background:#14202b;color:#f3e2bd;margin:0;padding:14px;max-width:480px;margin:auto;-webkit-user-select:none;user-select:none}
h1{font-size:1.4em;margin:.1em 0 .2em}#est{color:#9c927c;font-size:.95em;min-height:1.3em}#msg{color:#8ce0a0;min-height:1.3em;font-size:.95em}
.g{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin:10px 0}.g3{grid-template-columns:1fr 1fr 1fr}.g4{grid-template-columns:1fr 1fr 1fr 1fr}
button{font-size:1.05em;border:0;border-radius:14px;padding:16px 8px;background:#1d2d3a;color:#f3e2bd;cursor:pointer}
button:active{transform:scale(.97);background:#2e4252}
.big{grid-column:1/-1;background:#c2466a;color:#fff;font-size:1.25em;padding:22px}
.on{background:#3e6e78}.alerta{grid-column:1/-1;background:#ffb43c;color:#14202b;font-weight:bold;font-size:1.25em;padding:22px}
h2{font-size:.95em;color:#ffb43c;margin:14px 0 0;font-weight:600}
.fila{display:flex;gap:10px;margin:10px 0}.fila input{flex:1;font-size:1.1em;border:0;border-radius:12px;padding:12px;background:#f3e2bd;color:#14202b}
a{color:#9c927c;font-size:.9em}
</style></head><body>
<h1>Valis</h1><div id="est">...</div><div id="msg"></div>
<div class="g">
<button class="alerta" id="b_apagar" style="display:none" onclick="ctl('apagar_alarma')">Apagar la alarma</button>
<button class="big" onclick="ctl('escuchar')">Hablarle a Valis</button>
<button id="b_mic" onclick="mic()">Micrófono</button>
<button id="b_noche" onclick="noche()">Modo noche</button>
</div>
<h2>Temporizador</h2>
<div class="g g4"><button onclick="temp(5)">5 min</button><button onclick="temp(10)">10 min</button><button onclick="temp(15)">15 min</button><button onclick="temp(30)">30 min</button></div>
<h2>Alarma</h2>
<div class="fila"><input type="time" id="hhmm" value="07:30"><button onclick="alarma()" style="padding:12px 18px">Poner</button></div>
<h2>Pantalla</h2>
<div class="g g4"><button onclick="pant('carita')">Carita</button><button onclick="pant('reloj')">Reloj</button><button onclick="pant('clima')">Clima</button><button onclick="pant('alarmas')">Alarmas</button></div>
<h2>Volumen <span id="vol"></span></h2>
<div class="g g3"><button onclick="vol(-10)">− Bajar</button><button onclick="vol(0,45)">Normal</button><button onclick="vol(10)">+ Subir</button></div>
<p style="text-align:center"><a href="/">Configuración completa</a></p>
<script>
let E={};function $(i){return document.getElementById(i)}
function msg(t){$('msg').textContent=t;setTimeout(()=>{if($('msg').textContent==t)$('msg').textContent=''},3000)}
async function post(u,d){try{const r=await fetch(u,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(d)});const j=await r.json();msg(j.mensaje||'');setTimeout(cargar,400)}catch(e){msg('No responde el Buddy')}}
function ctl(a,x){post('/api/control',Object.assign({accion:a},x||{}))}
function pant(p){ctl('pantalla',{pantalla:p})}
function temp(m){post('/api/temporizador',{minutos:m})}
function alarma(){const p=$('hhmm').value.split(':');post('/api/alarma',{hora:+p[0],minuto:+p[1],dias:0})}
function mic(){post('/api/microfono',{silenciado:!E.silenciado})}
function noche(){ctl(E.noche?'despertar':'noche')}
function vol(d,abs){let v=abs!==undefined?abs:Math.max(0,Math.min(100,(E.volumen||0)+d));post('/api/volumen',{volumen:v})}
async function cargar(){try{E=await (await fetch('/api/estado')).json()}catch(e){$('est').textContent='Sin conexión con el Buddy';return}
let t='Valis '+E.estado_valis;if(E.noche)t='Valis está durmiendo';
const a=E.alarmas.filter(x=>x.falta_seg>=0).sort((x,y)=>x.falta_seg-y.falta_seg)[0];
if(a){const s=a.falta_seg,h=Math.floor(s/3600),m=Math.floor(s%3600/60);t+=' · próxima alarma '+a.hora+' (en '+(h?h+' h ':'')+m+' min)'}
$('est').textContent=t;
$('b_mic').textContent=E.silenciado?'Micrófono: silenciado':'Micrófono: activo';$('b_mic').className=E.silenciado?'on':'';
$('b_noche').textContent=E.noche?'Despertar':'Modo noche';$('b_noche').className=E.noche?'on':'';
$('b_apagar').style.display=E.sonando?'block':'none';$('vol').textContent=E.volumen+'%'}
cargar();setInterval(cargar,3000);document.addEventListener('visibilitychange',()=>{if(!document.hidden)cargar()});
</script></body></html>)HTML";

const char kManifest[] = R"JSON({"name":"Valis","short_name":"Valis","start_url":"/control","display":"standalone","background_color":"#14202b","theme_color":"#14202b",
"icons":[{"src":"data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 96 96'%3E%3Crect width='96' height='96' rx='20' fill='%2314202b'/%3E%3Cellipse cx='48' cy='54' rx='24' ry='26' fill='%23bfe8dc'/%3E%3Crect x='26' y='20' width='44' height='10' rx='4' fill='%23c2466a'/%3E%3Crect x='34' y='10' width='28' height='14' rx='6' fill='%23c2466a'/%3E%3Ccircle cx='40' cy='50' r='5' fill='%2314202b'/%3E%3Ccircle cx='56' cy='50' r='5' fill='%2314202b'/%3E%3Cpath d='M40 64 l4 -4 l4 4 l4 -4 l4 4' stroke='%23ffb43c' stroke-width='3' fill='none'/%3E%3C/svg%3E","sizes":"any","type":"image/svg+xml"}]})JSON";

BuddyWeb* Self(httpd_req_t* req) { return static_cast<BuddyWeb*>(req->user_ctx); }

esp_err_t SendJson(httpd_req_t* req, bool ok, const std::string& message) {
    cJSON* root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "ok", ok);
    cJSON_AddStringToObject(root, "mensaje", message.c_str());
    char* text = cJSON_PrintUnformatted(root);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, text ? text : "{}");
    cJSON_free(text);
    cJSON_Delete(root);
    return ESP_OK;
}

int GetInt(cJSON* root, const char* key, int fallback) {
    cJSON* item = cJSON_GetObjectItem(root, key);
    return cJSON_IsNumber(item) ? item->valueint : fallback;
}

// Recibe un pedazo del archivo; reintenta si la red tarda. Devuelve los bytes leídos o -1.
int ReceiveChunk(httpd_req_t* req, char* buf, size_t len) {
    for (int retry = 0; retry < 5; retry++) {
        int r = httpd_req_recv(req, buf, len);
        if (r > 0) return r;
        if (r != HTTPD_SOCK_ERR_TIMEOUT) return -1;
    }
    return -1;
}

}  // namespace

bool BuddyWeb::Start() {
    if (server_ != nullptr) {
        return true;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.ctrl_port = 32769;  // distinto del portal de configuración del WiFi
    config.stack_size = 10240;  // cambiar la ciudad hace una consulta HTTPS desde acá
    config.max_uri_handlers = 8;
    config.max_open_sockets = 3;  // la placa tiene pocos sockets y XiaoZhi ya usa algunos
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 20;
    config.send_wait_timeout = 20;
    config.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&server_, &config) != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo iniciar la página web");
        server_ = nullptr;
        return false;
    }
    httpd_uri_t index = {.uri = "/", .method = HTTP_GET, .handler = HandleIndex, .user_ctx = this};
    httpd_uri_t status = {.uri = "/api/estado", .method = HTTP_GET, .handler = HandleStatus, .user_ctx = this};
    httpd_uri_t post = {.uri = "/api/*", .method = HTTP_POST, .handler = HandlePost, .user_ctx = this};
    httpd_register_uri_handler(server_, &index);
    httpd_register_uri_handler(server_, &status);
    httpd_register_uri_handler(server_, &post);
    httpd_uri_t control = {.uri = "/control", .method = HTTP_GET, .handler = HandleControl, .user_ctx = this};
    httpd_register_uri_handler(server_, &control);
    httpd_uri_t manifest = {.uri = "/manifest.json",
                            .method = HTTP_GET,
                            .handler = [](httpd_req_t* req) -> esp_err_t {
                                httpd_resp_set_type(req, "application/manifest+json");
                                return httpd_resp_send(req, kManifest, sizeof(kManifest) - 1);
                            },
                            .user_ctx = this};
    httpd_register_uri_handler(server_, &manifest);
    ESP_LOGI(TAG, "Página web lista en el puerto 80");
    return true;
}

void BuddyWeb::Stop() {
    if (server_ != nullptr && !updating_) {
        httpd_stop(server_);
        server_ = nullptr;
        ESP_LOGI(TAG, "Página web detenida");
    }
}

esp_err_t BuddyWeb::HandleIndex(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, kPage, sizeof(kPage) - 1);
}

esp_err_t BuddyWeb::HandleControl(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, kControl, sizeof(kControl) - 1);
}

esp_err_t BuddyWeb::HandleStatus(httpd_req_t* req) {
    std::string json = Self(req)->api_.status_json();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json.c_str(), json.size());
}

esp_err_t BuddyWeb::HandleFirmware(httpd_req_t* req) {
    const esp_partition_t* part = esp_ota_get_next_update_partition(nullptr);
    size_t total = req->content_len;
    if (part == nullptr || total < 1024 || total > part->size) {
        return SendJson(req, false, "Ese archivo no parece un firmware");
    }
    std::unique_ptr<char[]> buf(new (std::nothrow) char[4096]);
    if (!buf) {
        return SendJson(req, false, "Falta memoria");
    }
    int got = ReceiveChunk(req, buf.get(), 4096);
    if (got <= 0 || static_cast<uint8_t>(buf[0]) != 0xE9) {
        return SendJson(req, false, "Ese archivo no parece un firmware (¿es el 4_firmware_0x20000.bin?)");
    }
    updating_ = true;
    api_.update_begin("Actualizando el firmware...");
    esp_ota_handle_t ota = 0;
    if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) {
        updating_ = false;
        api_.update_end(false);
        return SendJson(req, false, "No se pudo empezar la actualización");
    }
    size_t done = 0;
    int last_pct = -1;
    bool ok = true;
    while (true) {
        if (esp_ota_write(ota, buf.get(), got) != ESP_OK) {
            ok = false;
            break;
        }
        done += got;
        int pct = static_cast<int>(done * 100 / total);
        if (pct / 10 != last_pct / 10) {
            last_pct = pct;
            char text[48];
            snprintf(text, sizeof(text), "Actualizando el firmware... %d%%", pct);
            api_.update_progress(text);
        }
        if (done >= total) break;
        got = ReceiveChunk(req, buf.get(), std::min<size_t>(4096, total - done));
        if (got <= 0) {
            ok = false;
            break;
        }
    }
    if (!ok) {
        esp_ota_abort(ota);
        updating_ = false;
        api_.update_end(false);
        return SendJson(req, false, "Se cortó la carga; el Buddy sigue con el firmware de antes");
    }
    if (esp_ota_end(ota) != ESP_OK) {
        updating_ = false;
        api_.update_end(false);
        return SendJson(req, false, "El archivo está dañado; el Buddy sigue con el firmware de antes");
    }
    esp_app_desc_t desc;
    if (esp_ota_get_partition_description(part, &desc) != ESP_OK ||
        strcmp(desc.project_name, "xiaozhi") != 0) {
        updating_ = false;
        api_.update_end(false);
        return SendJson(req, false, "Ese firmware no es para el Buddy");
    }
    if (esp_ota_set_boot_partition(part) != ESP_OK) {
        updating_ = false;
        api_.update_end(false);
        return SendJson(req, false, "No se pudo activar el firmware nuevo");
    }
    ESP_LOGI(TAG, "Firmware nuevo instalado en %s (%u bytes)", part->label, static_cast<unsigned>(total));
    SendJson(req, true, "Firmware instalado. Reiniciando...");
    api_.update_end(true);
    return ESP_OK;
}

esp_err_t BuddyWeb::HandleAssets(httpd_req_t* req) {
    const esp_partition_t* part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "assets");
    size_t total = req->content_len;
    if (part == nullptr || total < 4096 || total > part->size) {
        return SendJson(req, false, "Ese archivo no entra o es muy chico");
    }
    std::unique_ptr<char[]> buf(new (std::nothrow) char[4096]);
    if (!buf) {
        return SendJson(req, false, "Falta memoria");
    }
    int got = ReceiveChunk(req, buf.get(), 4096);
    if (got <= 0) {
        return SendJson(req, false, "No llegó el archivo");
    }
    // A partir de acá se borra lo que había: el Buddy se reinicia igual, salga bien o mal
    updating_ = true;
    api_.update_begin("Cargando caritas...");
    size_t done = 0, erased = 0;
    int last_pct = -1;
    bool ok = true;
    constexpr size_t kBlock = 64 * 1024;
    while (true) {
        while (done + got > erased) {
            if (esp_partition_erase_range(part, erased, kBlock) != ESP_OK) {
                ok = false;
                break;
            }
            erased += kBlock;
        }
        if (!ok || esp_partition_write(part, done, buf.get(), got) != ESP_OK) {
            ok = false;
            break;
        }
        done += got;
        int pct = static_cast<int>(done * 100 / total);
        if (pct / 10 != last_pct / 10) {
            last_pct = pct;
            char text[48];
            snprintf(text, sizeof(text), "Cargando caritas... %d%%", pct);
            api_.update_progress(text);
        }
        if (done >= total) break;
        got = ReceiveChunk(req, buf.get(), std::min<size_t>(4096, total - done));
        if (got <= 0) {
            ok = false;
            break;
        }
    }
    ESP_LOGI(TAG, "Caritas: %s (%u de %u bytes)", ok ? "cargadas" : "error", static_cast<unsigned>(done),
             static_cast<unsigned>(total));
    SendJson(req, ok, ok ? "Caritas cargadas. Reiniciando..."
                         : "Se cortó la carga. El Buddy se reinicia; volvé a cargar el archivo");
    api_.update_end(true);  // siempre reinicia: lo que había ya se borró
    return ESP_OK;
}

esp_err_t BuddyWeb::HandlePost(httpd_req_t* req) {
    auto self = Self(req);
    const char* uri = req->uri;
    if (self->updating_) {
        return SendJson(req, false, "Hay una actualización en curso");
    }
    if (strcmp(uri, "/api/firmware") == 0) {
        return self->HandleFirmware(req);
    }
    if (strcmp(uri, "/api/recursos") == 0) {
        return self->HandleAssets(req);
    }
    if (req->content_len > 1024) {
        return SendJson(req, false, "Pedido demasiado largo");
    }
    std::string body(req->content_len, '\0');
    size_t got = 0;
    while (got < body.size()) {
        int r = httpd_req_recv(req, &body[got], body.size() - got);
        if (r <= 0) {
            return SendJson(req, false, "No llegó el pedido completo");
        }
        got += r;
    }
    std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(cJSON_Parse(body.c_str()), cJSON_Delete);
    if (!root) {
        return SendJson(req, false, "Pedido inválido");
    }
    if (strcmp(uri, "/api/ciudad") == 0) {
        cJSON* city = cJSON_GetObjectItem(root.get(), "ciudad");
        std::string error;
        if (!cJSON_IsString(city) || !self->api_.set_city(city->valuestring, error)) {
            return SendJson(req, false, error.empty() ? "No pude cambiar la ciudad" : error);
        }
        return SendJson(req, true, "Ciudad cambiada");
    }
    if (strcmp(uri, "/api/brillo") == 0) {
        int b = GetInt(root.get(), "brillo", -1);
        if (b < 5 || b > 100) {
            return SendJson(req, false, "El brillo va de 5 a 100");
        }
        self->api_.set_brightness(b);
        return SendJson(req, true, "Brillo guardado");
    }
    if (strcmp(uri, "/api/volumen") == 0) {
        int v = GetInt(root.get(), "volumen", -1);
        if (v < 0 || v > 100) {
            return SendJson(req, false, "El volumen va de 0 a 100");
        }
        self->api_.set_volume(v);
        return SendJson(req, true, "Volumen guardado");
    }
    if (strcmp(uri, "/api/microfono") == 0) {
        bool muted = cJSON_IsTrue(cJSON_GetObjectItem(root.get(), "silenciado"));
        self->api_.set_muted(muted);
        return SendJson(req, true, muted ? "Micrófono silenciado" : "Micrófono activado");
    }
    if (strcmp(uri, "/api/probar") == 0) {
        self->api_.test_alarm();
        return SendJson(req, true, "Sonando: apretá la perilla para apagarla");
    }
    if (strcmp(uri, "/api/temporizador") == 0) {
        int m = GetInt(root.get(), "minutos", 0);
        if (m < 1 || m > 1440 || !self->api_.add_timer(m)) {
            return SendJson(req, false, "No pude poner el temporizador");
        }
        return SendJson(req, true, "Temporizador puesto");
    }
    if (strcmp(uri, "/api/alarma") == 0) {
        int h = GetInt(root.get(), "hora", -1), m = GetInt(root.get(), "minuto", -1);
        int d = GetInt(root.get(), "dias", 0);
        if (!self->api_.add_alarm(h, m, d)) {
            return SendJson(req, false, "No pude poner la alarma");
        }
        return SendJson(req, true, "Alarma puesta");
    }
    if (strcmp(uri, "/api/borrar") == 0) {
        if (!self->api_.delete_alarm(GetInt(root.get(), "id", 0))) {
            return SendJson(req, false, "No encontré esa alarma");
        }
        return SendJson(req, true, "Alarma borrada");
    }
    if (strcmp(uri, "/api/control") == 0) {
        cJSON* action = cJSON_GetObjectItem(root.get(), "accion");
        if (!cJSON_IsString(action)) {
            return SendJson(req, false, "Falta la acción");
        }
        return SendJson(req, true, self->api_.control(action->valuestring, root.get()));
    }
    if (strcmp(uri, "/api/opciones") == 0) {
        self->api_.set_options(root.get());
        return SendJson(req, true, "Guardado");
    }
    return SendJson(req, false, "No conozco ese pedido");
}

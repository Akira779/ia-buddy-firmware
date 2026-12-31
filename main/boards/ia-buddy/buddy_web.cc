#include "buddy_web.h"

#include <cJSON.h>
#include <esp_log.h>

#include <cstring>
#include <memory>

#define TAG "BuddyWeb"

namespace {

const char kPage[] = R"HTML(<!DOCTYPE html>
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Valis</title>
<style>
body{font-family:system-ui,sans-serif;background:#14202b;color:#f3e2bd;margin:0;padding:16px;max-width:480px;margin:auto}
h1{font-size:1.6em;margin:.2em 0}h2{font-size:1.1em;margin:0 0 .6em;color:#ffb43c}
section{background:#1d2d3a;border-radius:12px;padding:14px;margin:12px 0}
input,button{font-size:1em;border-radius:8px;border:0;padding:9px}
input{background:#f3e2bd;color:#14202b;width:100%;box-sizing:border-box}
input[type=number]{width:4.5em}input[type=range]{padding:0}
button{background:#c2466a;color:#fff;cursor:pointer;margin-top:8px}
.fila{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
.alarma{display:flex;justify-content:space-between;align-items:center;padding:6px 0;border-bottom:1px solid #2e4252}
.alarma button{margin:0;padding:6px 10px;background:#3e6e78}
.nota{font-size:.85em;color:#9c927c}#msg{min-height:1.3em;color:#8ce0a0}
</style></head><body>
<h1>Valis</h1><div id="msg"></div>
<section><h2>Clima</h2>
<div class="nota">Ciudad actual: <b id="ciudad">...</b></div>
<div class="fila"><input id="nueva" placeholder="Ej.: Rosario, Mar del Plata"><button onclick="ciudad()">Cambiar ciudad</button></div>
</section>
<section><h2>Brillo de la pantalla</h2>
<input type="range" id="brillo" min="5" max="100" onchange="brillo()"> <span id="brv"></span>%
</section>
<section><h2>Alarmas</h2><div id="lista"></div>
<div class="fila" style="margin-top:10px">Temporizador de <input type="number" id="min" min="1" max="1440" value="10"> min <button onclick="temp()">Poner</button></div>
<div class="fila">Alarma a las <input type="number" id="hh" min="0" max="23" value="7"> : <input type="number" id="mm" min="0" max="59" value="30"> <button onclick="alarma()">Poner</button></div>
<div class="nota">Las alarmas suenan una sola vez y se borran si se desenchufa el Buddy.</div>
</section>
<script>
function msg(t){document.getElementById('msg').textContent=t;setTimeout(()=>{document.getElementById('msg').textContent=''},4000)}
async function post(u,d){const r=await fetch(u,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(d)});const j=await r.json();msg(j.mensaje||'');cargar();return j}
function ciudad(){const c=document.getElementById('nueva').value.trim();if(c){msg('Buscando...');post('/api/ciudad',{ciudad:c})}}
function brillo(){const b=+document.getElementById('brillo').value;document.getElementById('brv').textContent=b;post('/api/brillo',{brillo:b})}
function temp(){post('/api/temporizador',{minutos:+document.getElementById('min').value})}
function alarma(){post('/api/alarma',{hora:+document.getElementById('hh').value,minuto:+document.getElementById('mm').value})}
function borrar(id){post('/api/borrar',{id:id})}
async function cargar(){const j=await (await fetch('/api/estado')).json();
document.getElementById('ciudad').textContent=j.ciudad;
const b=document.getElementById('brillo');if(document.activeElement!==b){b.value=j.brillo;document.getElementById('brv').textContent=j.brillo}
const l=document.getElementById('lista');l.innerHTML=j.alarmas.length?'':'<div class="nota">No hay alarmas activas.</div>';
for(const a of j.alarmas){const d=document.createElement('div');d.className='alarma';
const f=a.falta_seg;const t=f>=3600?Math.floor(f/3600)+' h '+Math.floor(f%3600/60)+' min':Math.floor(f/60)+' min '+(f%60)+' s';
d.innerHTML='<span>'+(a.temporizador?'Temporizador':'Alarma')+' de las <b>'+a.hora+'</b> (faltan '+t+')</span>';
const x=document.createElement('button');x.textContent='Borrar';x.onclick=()=>borrar(a.id);d.appendChild(x);l.appendChild(d)}}
cargar();setInterval(cargar,5000);
</script></body></html>)HTML";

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
    ESP_LOGI(TAG, "Página web lista en el puerto 80");
    return true;
}

void BuddyWeb::Stop() {
    if (server_ != nullptr) {
        httpd_stop(server_);
        server_ = nullptr;
        ESP_LOGI(TAG, "Página web detenida");
    }
}

esp_err_t BuddyWeb::HandleIndex(httpd_req_t* req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, kPage, sizeof(kPage) - 1);
}

esp_err_t BuddyWeb::HandleStatus(httpd_req_t* req) {
    std::string json = Self(req)->api_.status_json();
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json.c_str(), json.size());
}

esp_err_t BuddyWeb::HandlePost(httpd_req_t* req) {
    auto self = Self(req);
    if (req->content_len > 512) {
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
    const char* uri = req->uri;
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
    if (strcmp(uri, "/api/temporizador") == 0) {
        int m = GetInt(root.get(), "minutos", 0);
        if (m < 1 || m > 1440 || !self->api_.add_timer(m)) {
            return SendJson(req, false, "No pude poner el temporizador");
        }
        return SendJson(req, true, "Temporizador puesto");
    }
    if (strcmp(uri, "/api/alarma") == 0) {
        int h = GetInt(root.get(), "hora", -1), m = GetInt(root.get(), "minuto", -1);
        if (!self->api_.add_alarm(h, m)) {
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
    return SendJson(req, false, "No conozco ese pedido");
}

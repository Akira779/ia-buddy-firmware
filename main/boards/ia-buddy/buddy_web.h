#ifndef BUDDY_WEB_H
#define BUDDY_WEB_H

#include <cJSON.h>
#include <esp_http_server.h>

#include <functional>
#include <string>

// Página web de configuración (sin contraseña, solo en la red de la casa).
struct BuddyWebApi {
    std::function<std::string()> status_json;                                   // estado en JSON
    std::function<bool(const std::string& city, std::string& error)> set_city;  // bloquea
    std::function<void(int brightness)> set_brightness;
    std::function<void(int volume)> set_volume;
    std::function<void(bool muted)> set_muted;
    std::function<void()> test_alarm;
    std::function<bool(int minutes)> add_timer;
    std::function<bool(int hour, int minute, int days)> add_alarm;
    std::function<bool(int id)> delete_alarm;
    std::function<void(cJSON* options)> set_options;  // cualquier subconjunto de opciones
    std::function<std::string(const std::string& action, cJSON* args)> control;  // botones de /control
    // Actualización desde la página: antes de escribir, durante y al terminar
    std::function<void(const char* text)> update_begin;
    std::function<void(const char* text)> update_progress;
    std::function<void(bool ok)> update_end;  // ok: se reinicia
};

class BuddyWeb {
public:
    explicit BuddyWeb(BuddyWebApi api) : api_(std::move(api)) {}
    bool Start();
    void Stop();  // libera el puerto 80 (lo usa el portal de configuración del WiFi)
    bool IsRunning() const { return server_ != nullptr; }

private:
    BuddyWebApi api_;
    httpd_handle_t server_ = nullptr;
    bool updating_ = false;

    static esp_err_t HandleIndex(httpd_req_t* req);
    static esp_err_t HandleControl(httpd_req_t* req);
    static esp_err_t HandleStatus(httpd_req_t* req);
    static esp_err_t HandlePost(httpd_req_t* req);
    esp_err_t HandleFirmware(httpd_req_t* req);
    esp_err_t HandleAssets(httpd_req_t* req);
};

#endif  // BUDDY_WEB_H

#ifndef BUDDY_WEB_H
#define BUDDY_WEB_H

#include <esp_http_server.h>

#include <functional>
#include <string>

// Página web de configuración (sin contraseña, solo en la red de la casa).
struct BuddyWebApi {
    std::function<std::string()> status_json;                                   // estado en JSON
    std::function<bool(const std::string& city, std::string& error)> set_city;  // bloquea
    std::function<void(int brightness)> set_brightness;
    std::function<bool(int minutes)> add_timer;
    std::function<bool(int hour, int minute)> add_alarm;
    std::function<bool(int id)> delete_alarm;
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

    static esp_err_t HandleIndex(httpd_req_t* req);
    static esp_err_t HandleStatus(httpd_req_t* req);
    static esp_err_t HandlePost(httpd_req_t* req);
};

#endif  // BUDDY_WEB_H

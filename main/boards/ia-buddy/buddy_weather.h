#ifndef BUDDY_WEATHER_H
#define BUDDY_WEATHER_H

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <functional>
#include <mutex>
#include <string>

// Clima actual y del día, desde Open-Meteo (gratis, sin clave).
struct BuddyWeatherData {
    bool valid = false;
    float temperature = 0;
    float temp_max = 0;
    float temp_min = 0;
    int code = 0;        // código WMO
    bool is_day = true;
    std::string city;
};

enum class BuddyWeatherKind { Clear, PartlyCloudy, Cloudy, Fog, Rain, Storm, Snow };

class BuddyWeather {
public:
    BuddyWeather();
    void Start();
    // Pide una actualización ya (por ejemplo, al conectarse al WiFi o al cambiar la ciudad).
    void RequestUpdate();
    // Busca la ciudad y, si la encuentra, la guarda y actualiza el clima. Bloquea: llamar fuera
    // del hilo principal (la página web lo hace desde su propio hilo).
    bool SetCity(const std::string& name, std::string& error);
    BuddyWeatherData Get();
    std::string GetCity();
    void OnUpdated(std::function<void()> callback) { on_updated_ = std::move(callback); }

    static BuddyWeatherKind KindFromCode(int code);
    static const char* Describe(int code, bool is_day);

private:
    std::mutex mutex_;
    BuddyWeatherData data_;
    std::string city_;
    double lat_ = 0;
    double lon_ = 0;
    TaskHandle_t task_ = nullptr;
    std::function<void()> on_updated_;

    void Task();
    bool Fetch();
};

#endif  // BUDDY_WEATHER_H

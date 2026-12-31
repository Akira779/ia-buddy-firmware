#include "buddy_weather.h"

#include "board.h"
#include "config.h"
#include "settings.h"

#include <cJSON.h>
#include <esp_log.h>

#include <cmath>
#include <cstdio>

#define TAG "BuddyWeather"

namespace {
constexpr uint32_t kRefreshMs = 30 * 60 * 1000;   // cada 30 minutos
constexpr uint32_t kRetryMs = 60 * 1000;          // si falla, reintenta al minuto

std::string UrlEncode(const std::string& text) {
    std::string out;
    char buf[4];
    for (unsigned char c : text) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

bool HttpGet(const std::string& url, std::string& body) {
    auto network = Board::GetInstance().GetNetwork();
    if (network == nullptr) {
        return false;
    }
    auto http = network->CreateHttp(3);
    if (!http) {
        return false;
    }
    http->SetTimeout(10000);
    if (auto opened = http->Open("GET", url); !opened) {
        ESP_LOGW(TAG, "No se pudo abrir %s", url.c_str());
        return false;
    }
    auto status = http->GetStatusCode();
    if (!status || *status != 200) {
        ESP_LOGW(TAG, "HTTP %d en %s", status ? *status : -1, url.c_str());
        http->Close();
        return false;
    }
    body = http->ReadAll();
    http->Close();
    return !body.empty();
}
}  // namespace

BuddyWeather::BuddyWeather() {
    Settings settings("buddy", false);
    city_ = settings.GetString("city", BUDDY_DEFAULT_CITY);
    lat_ = settings.GetInt("lat_e4", static_cast<int32_t>(lround(BUDDY_DEFAULT_LAT * 10000))) / 10000.0;
    lon_ = settings.GetInt("lon_e4", static_cast<int32_t>(lround(BUDDY_DEFAULT_LON * 10000))) / 10000.0;
}

void BuddyWeather::Start() {
    if (task_ != nullptr) {
        return;
    }
    xTaskCreate([](void* arg) { static_cast<BuddyWeather*>(arg)->Task(); }, "buddy_weather", 10240,
                this, 2, &task_);
}

void BuddyWeather::RequestUpdate() {
    if (task_ != nullptr) {
        xTaskNotifyGive(task_);
    }
}

BuddyWeatherData BuddyWeather::Get() {
    std::lock_guard<std::mutex> lock(mutex_);
    return data_;
}

std::string BuddyWeather::GetCity() {
    std::lock_guard<std::mutex> lock(mutex_);
    return city_;
}

void BuddyWeather::Task() {
    // Esperar a que haya red: la primera actualización la pide la placa al conectarse.
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    while (true) {
        bool ok = Fetch();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ok ? kRefreshMs : kRetryMs));
    }
}

bool BuddyWeather::Fetch() {
    double lat, lon;
    std::string city;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        lat = lat_;
        lon = lon_;
        city = city_;
    }
    char url[320];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,weather_code,is_day"
             "&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1",
             lat, lon);
    std::string body;
    if (!HttpGet(url, body)) {
        return false;
    }
    cJSON* root = cJSON_Parse(body.c_str());
    if (root == nullptr) {
        return false;
    }
    BuddyWeatherData data;
    cJSON* current = cJSON_GetObjectItem(root, "current");
    cJSON* daily = cJSON_GetObjectItem(root, "daily");
    cJSON* temp = current ? cJSON_GetObjectItem(current, "temperature_2m") : nullptr;
    cJSON* code = current ? cJSON_GetObjectItem(current, "weather_code") : nullptr;
    cJSON* is_day = current ? cJSON_GetObjectItem(current, "is_day") : nullptr;
    cJSON* tmax = daily ? cJSON_GetArrayItem(cJSON_GetObjectItem(daily, "temperature_2m_max"), 0) : nullptr;
    cJSON* tmin = daily ? cJSON_GetArrayItem(cJSON_GetObjectItem(daily, "temperature_2m_min"), 0) : nullptr;
    if (cJSON_IsNumber(temp) && cJSON_IsNumber(code)) {
        data.valid = true;
        data.temperature = static_cast<float>(temp->valuedouble);
        data.code = code->valueint;
        data.is_day = !cJSON_IsNumber(is_day) || is_day->valueint != 0;
        data.temp_max = cJSON_IsNumber(tmax) ? static_cast<float>(tmax->valuedouble) : data.temperature;
        data.temp_min = cJSON_IsNumber(tmin) ? static_cast<float>(tmin->valuedouble) : data.temperature;
        data.city = city;
    }
    cJSON_Delete(root);
    if (!data.valid) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        data_ = data;
    }
    ESP_LOGI(TAG, "%s: %.1f C, codigo %d", city.c_str(), data.temperature, data.code);
    if (on_updated_) {
        on_updated_();
    }
    return true;
}

bool BuddyWeather::SetCity(const std::string& name, std::string& error) {
    if (name.empty() || name.size() > 60) {
        error = "Escribí el nombre de una ciudad";
        return false;
    }
    std::string url = "https://geocoding-api.open-meteo.com/v1/search?count=1&language=es&format=json&name=" +
                      UrlEncode(name);
    std::string body;
    if (!HttpGet(url, body)) {
        error = "No pude buscar la ciudad (¿hay internet?)";
        return false;
    }
    cJSON* root = cJSON_Parse(body.c_str());
    cJSON* first = root ? cJSON_GetArrayItem(cJSON_GetObjectItem(root, "results"), 0) : nullptr;
    cJSON* lat = first ? cJSON_GetObjectItem(first, "latitude") : nullptr;
    cJSON* lon = first ? cJSON_GetObjectItem(first, "longitude") : nullptr;
    cJSON* found = first ? cJSON_GetObjectItem(first, "name") : nullptr;
    bool ok = cJSON_IsNumber(lat) && cJSON_IsNumber(lon);
    std::string city_name = cJSON_IsString(found) ? found->valuestring : name;
    if (ok) {
        std::lock_guard<std::mutex> lock(mutex_);
        lat_ = lat->valuedouble;
        lon_ = lon->valuedouble;
        city_ = city_name;
        Settings settings("buddy", true);
        settings.SetString("city", city_);
        settings.SetInt("lat_e4", static_cast<int32_t>(lround(lat_ * 10000)));
        settings.SetInt("lon_e4", static_cast<int32_t>(lround(lon_ * 10000)));
    } else {
        error = "No encontré esa ciudad";
    }
    if (root) {
        cJSON_Delete(root);
    }
    if (ok) {
        RequestUpdate();
    }
    return ok;
}

BuddyWeatherKind BuddyWeather::KindFromCode(int code) {
    if (code <= 1) return BuddyWeatherKind::Clear;
    if (code == 2) return BuddyWeatherKind::PartlyCloudy;
    if (code == 3) return BuddyWeatherKind::Cloudy;
    if (code == 45 || code == 48) return BuddyWeatherKind::Fog;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return BuddyWeatherKind::Snow;
    if (code >= 95) return BuddyWeatherKind::Storm;
    return BuddyWeatherKind::Rain;  // llovizna, lluvia y chaparrones (51-67, 80-82)
}

const char* BuddyWeather::Describe(int code, bool is_day) {
    switch (code) {
        case 0: return is_day ? "Soleado" : "Despejado";
        case 1: return is_day ? "Mayormente soleado" : "Mayormente despejado";
        case 2: return "Parcialmente nublado";
        case 3: return "Nublado";
        case 45:
        case 48: return "Niebla";
        case 51:
        case 53:
        case 55:
        case 56:
        case 57: return "Llovizna";
        case 61:
        case 63:
        case 80:
        case 81: return "Lluvia";
        case 65:
        case 82: return "Lluvia fuerte";
        case 66:
        case 67: return "Lluvia helada";
        case 71:
        case 73:
        case 75:
        case 77:
        case 85:
        case 86: return "Nieve";
        case 95: return "Tormenta";
        case 96:
        case 99: return "Tormenta con granizo";
        default: return "Sin datos";
    }
}

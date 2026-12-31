#include "buddy_alarms.h"

#include "settings.h"

#include <cJSON.h>
#include <esp_log.h>

#include <algorithm>
#include <climits>

#define TAG "BuddyAlarms"

namespace {
constexpr time_t kMissedLimit = 120;  // una alarma de una vez con más de 2 min de atraso no suena
}

BuddyAlarms::BuddyAlarms(int utc_offset_seconds) : utc_offset_(utc_offset_seconds) {}

void BuddyAlarms::Load() {
    std::lock_guard<std::mutex> lock(mutex_);
    Settings settings("buddy", false);
    std::string text = settings.GetString("alarms", "[]");
    cJSON* root = cJSON_Parse(text.c_str());
    if (!cJSON_IsArray(root)) {
        cJSON_Delete(root);
        return;
    }
    cJSON* item = nullptr;
    cJSON_ArrayForEach(item, root) {
        if (alarms_.size() >= kMaxAlarms) {
            break;
        }
        BuddyAlarm a;
        cJSON* w = cJSON_GetObjectItem(item, "w");
        cJSON* t = cJSON_GetObjectItem(item, "t");
        cJSON* h = cJSON_GetObjectItem(item, "h");
        cJSON* m = cJSON_GetObjectItem(item, "m");
        cJSON* d = cJSON_GetObjectItem(item, "d");
        a.is_timer = cJSON_IsTrue(t);
        a.hour = cJSON_IsNumber(h) ? h->valueint : 0;
        a.minute = cJSON_IsNumber(m) ? m->valueint : 0;
        a.days = cJSON_IsNumber(d) ? static_cast<uint8_t>(d->valueint & kEveryDay) : 0;
        // Las que se repiten se recalculan cuando se sepa la hora; las de una vez guardan su momento
        a.when = (a.days == 0 && cJSON_IsNumber(w)) ? static_cast<time_t>(w->valuedouble) : 0;
        if (a.days == 0 && a.when == 0) {
            continue;
        }
        a.id = next_id_++;
        alarms_.push_back(a);
    }
    cJSON_Delete(root);
    SortLocked();
    ESP_LOGI(TAG, "%u alarmas guardadas", static_cast<unsigned>(alarms_.size()));
}

void BuddyAlarms::SaveLocked() {
    cJSON* root = cJSON_CreateArray();
    for (auto& a : alarms_) {
        cJSON* item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "w", static_cast<double>(a.when));
        cJSON_AddBoolToObject(item, "t", a.is_timer);
        cJSON_AddNumberToObject(item, "h", a.hour);
        cJSON_AddNumberToObject(item, "m", a.minute);
        cJSON_AddNumberToObject(item, "d", a.days);
        cJSON_AddItemToArray(root, item);
    }
    char* text = cJSON_PrintUnformatted(root);
    if (text != nullptr) {
        Settings settings("buddy", true);
        settings.SetString("alarms", text);
        cJSON_free(text);
    }
    cJSON_Delete(root);
}

void BuddyAlarms::SortLocked() {
    // Las que todavía no tienen hora calculada (when = 0) van al final
    std::sort(alarms_.begin(), alarms_.end(), [](const BuddyAlarm& a, const BuddyAlarm& b) {
        time_t wa = a.when == 0 ? LLONG_MAX : a.when;
        time_t wb = b.when == 0 ? LLONG_MAX : b.when;
        return wa < wb;
    });
}

time_t BuddyAlarms::NextOccurrence(int hour, int minute, uint8_t days, time_t now) const {
    // Trabajamos en "hora local como si fuera UTC" para no depender de la variable TZ
    time_t local_now = now + utc_offset_;
    struct tm tm_local;
    gmtime_r(&local_now, &tm_local);
    long seconds_today = tm_local.tm_hour * 3600L + tm_local.tm_min * 60L + tm_local.tm_sec;
    time_t today_target = now - seconds_today + hour * 3600L + minute * 60L;
    for (int i = 0; i < 8; i++) {
        time_t candidate = today_target + i * 86400L;
        if (candidate <= now) {
            continue;
        }
        int wday = (tm_local.tm_wday + i) % 7;
        if (days == 0 || (days & (1 << wday))) {
            return candidate;
        }
    }
    return today_target + 86400L;
}

int BuddyAlarms::AddLocked(BuddyAlarm alarm) {
    if (alarms_.size() >= kMaxAlarms) {
        return 0;
    }
    alarm.id = next_id_++;
    alarm.label = alarm.label.substr(0, 40);
    alarms_.push_back(alarm);
    SortLocked();
    SaveLocked();
    return alarm.id;
}

int BuddyAlarms::AddTimer(int seconds, const std::string& label) {
    if (seconds <= 0) {
        return 0;
    }
    BuddyAlarm a;
    a.is_timer = true;
    a.when = time(nullptr) + seconds;
    a.label = label;
    std::lock_guard<std::mutex> lock(mutex_);
    return AddLocked(a);
}

int BuddyAlarms::AddAt(int hour, int minute, uint8_t days, const std::string& label) {
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return 0;
    }
    BuddyAlarm a;
    a.hour = hour;
    a.minute = minute;
    a.days = days & kEveryDay;
    a.label = label;
    a.when = NextOccurrence(hour, minute, a.days, time(nullptr));
    std::lock_guard<std::mutex> lock(mutex_);
    return AddLocked(a);
}

bool BuddyAlarms::Remove(int id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(alarms_.begin(), alarms_.end(),
                           [id](const BuddyAlarm& a) { return a.id == id; });
    if (it == alarms_.end()) {
        return false;
    }
    alarms_.erase(it);
    SaveLocked();
    return true;
}

void BuddyAlarms::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    alarms_.clear();
    SaveLocked();
}

std::vector<BuddyAlarm> BuddyAlarms::List() {
    std::lock_guard<std::mutex> lock(mutex_);
    return alarms_;
}

bool BuddyAlarms::Next(BuddyAlarm& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (alarms_.empty() || alarms_.front().when == 0) {
        return false;
    }
    out = alarms_.front();
    return true;
}

size_t BuddyAlarms::Count() {
    std::lock_guard<std::mutex> lock(mutex_);
    return alarms_.size();
}

std::vector<BuddyAlarm> BuddyAlarms::TakeDue(time_t now) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<BuddyAlarm> due;
    bool changed = false;
    // Las recién cargadas que se repiten: calcular su próxima vez
    for (auto& a : alarms_) {
        if (a.when == 0 && a.days != 0) {
            a.when = NextOccurrence(a.hour, a.minute, a.days, now);
            changed = true;
        }
    }
    for (auto it = alarms_.begin(); it != alarms_.end();) {
        if (it->when == 0 || it->when > now) {
            ++it;
            continue;
        }
        bool missed = now - it->when > kMissedLimit;
        if (!missed) {
            due.push_back(*it);
        }
        changed = true;
        if (it->days != 0) {
            it->when = NextOccurrence(it->hour, it->minute, it->days, now);
            ++it;
        } else {
            if (missed) {
                ESP_LOGW(TAG, "Alarma perdida mientras estaba apagado, se descarta");
            }
            it = alarms_.erase(it);
        }
    }
    if (changed) {
        SortLocked();
        SaveLocked();
    }
    return due;
}

std::string BuddyAlarms::DaysText(uint8_t days) {
    days &= kEveryDay;
    if (days == 0) return "una vez";
    if (days == kEveryDay) return "todos los días";
    if (days == kWeekdays) return "de lunes a viernes";
    if (days == kWeekend) return "sábados y domingos";
    static const char* kShort[] = {"dom", "lun", "mar", "mié", "jue", "vie", "sáb"};
    std::string out;
    // de lunes a domingo
    for (int k = 1; k <= 7; k++) {
        int d = k % 7;
        if (days & (1 << d)) {
            if (!out.empty()) out += ", ";
            out += kShort[d];
        }
    }
    return out;
}

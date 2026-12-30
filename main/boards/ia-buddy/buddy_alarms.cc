#include "buddy_alarms.h"

#include <algorithm>

int BuddyAlarms::AddLocked(time_t when, bool is_timer, const std::string& label) {
    if (alarms_.size() >= kMaxAlarms) {
        return 0;
    }
    BuddyAlarm alarm;
    alarm.id = next_id_++;
    alarm.when = when;
    alarm.is_timer = is_timer;
    alarm.label = label.substr(0, 40);
    alarms_.push_back(alarm);
    std::sort(alarms_.begin(), alarms_.end(),
              [](const BuddyAlarm& a, const BuddyAlarm& b) { return a.when < b.when; });
    return alarm.id;
}

int BuddyAlarms::AddTimer(int seconds, const std::string& label) {
    if (seconds <= 0) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return AddLocked(time(nullptr) + seconds, true, label);
}

int BuddyAlarms::AddAt(int hour, int minute, const std::string& label, int utc_offset_seconds) {
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return 0;
    }
    time_t now = time(nullptr);
    // Trabajamos en "hora local como si fuera UTC" para no depender de la variable TZ.
    time_t local_now = now + utc_offset_seconds;
    struct tm tm_local;
    gmtime_r(&local_now, &tm_local);
    long seconds_today = tm_local.tm_hour * 3600L + tm_local.tm_min * 60L + tm_local.tm_sec;
    long target = hour * 3600L + minute * 60L;
    long delta = target - seconds_today;
    if (delta <= 0) {
        delta += 24 * 3600L;  // ya pasó hoy: mañana
    }
    std::lock_guard<std::mutex> lock(mutex_);
    return AddLocked(now + delta, false, label);
}

bool BuddyAlarms::Remove(int id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find_if(alarms_.begin(), alarms_.end(),
                           [id](const BuddyAlarm& a) { return a.id == id; });
    if (it == alarms_.end()) {
        return false;
    }
    alarms_.erase(it);
    return true;
}

void BuddyAlarms::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    alarms_.clear();
}

std::vector<BuddyAlarm> BuddyAlarms::List() {
    std::lock_guard<std::mutex> lock(mutex_);
    return alarms_;
}

bool BuddyAlarms::Next(BuddyAlarm& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (alarms_.empty()) {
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
    while (!alarms_.empty() && alarms_.front().when <= now) {
        due.push_back(alarms_.front());
        alarms_.erase(alarms_.begin());
    }
    return due;
}

#ifndef BUDDY_ALARMS_H
#define BUDDY_ALARMS_H

#include <ctime>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

// Alarmas y temporizadores de una sola vez. Se guardan solo en memoria: si se corta la luz,
// se borran (decisión del 30/12/2026).
struct BuddyAlarm {
    int id = 0;
    time_t when = 0;          // hora UTC en que suena
    bool is_timer = false;    // true: "en 10 minutos"; false: "a las 7:30"
    std::string label;
};

class BuddyAlarms {
public:
    static constexpr size_t kMaxAlarms = 10;

    // Agrega un temporizador que suena dentro de `seconds` segundos. Devuelve el id, o 0 si no entra.
    int AddTimer(int seconds, const std::string& label);
    // Agrega una alarma a la próxima vez que sea hour:minute en hora local. Devuelve el id o 0.
    int AddAt(int hour, int minute, const std::string& label, int utc_offset_seconds);
    bool Remove(int id);
    void Clear();
    std::vector<BuddyAlarm> List();
    // La próxima en sonar; false si no hay ninguna.
    bool Next(BuddyAlarm& out);
    size_t Count();
    // Saca y devuelve las que ya tendrían que haber sonado.
    std::vector<BuddyAlarm> TakeDue(time_t now);

private:
    std::mutex mutex_;
    std::vector<BuddyAlarm> alarms_;
    int next_id_ = 1;
    int AddLocked(time_t when, bool is_timer, const std::string& label);
};

#endif  // BUDDY_ALARMS_H

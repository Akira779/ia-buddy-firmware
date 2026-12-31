#ifndef BUDDY_ALARMS_H
#define BUDDY_ALARMS_H

#include <cstdint>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

// Alarmas y temporizadores. Pueden ser de una sola vez o repetirse ciertos días. Se guardan en la
// memoria del Buddy (NVS), así que sobreviven a un corte de luz. Una alarma de una sola vez que
// se perdió mientras estaba apagado (más de 2 minutos tarde) se descarta sin sonar.
struct BuddyAlarm {
    int id = 0;
    time_t when = 0;        // hora UTC en que suena; 0 = falta calcularla (recién cargada)
    bool is_timer = false;  // true: "en 10 minutos"; false: "a las 7:30"
    int hour = 0;           // hora local de la alarma (no se usa en los temporizadores)
    int minute = 0;
    uint8_t days = 0;       // días en que se repite: bit 0 = domingo ... bit 6 = sábado; 0 = una vez
    std::string label;
};

class BuddyAlarms {
public:
    static constexpr size_t kMaxAlarms = 10;
    static constexpr uint8_t kEveryDay = 0x7F;
    static constexpr uint8_t kWeekdays = 0x3E;  // lunes a viernes
    static constexpr uint8_t kWeekend = 0x41;   // sábado y domingo

    explicit BuddyAlarms(int utc_offset_seconds);

    // Lee las alarmas guardadas. Hay que llamarla una vez al arrancar.
    void Load();
    // Temporizador que suena dentro de `seconds` segundos. Devuelve el id, o 0 si no entra.
    int AddTimer(int seconds, const std::string& label);
    // Alarma a hour:minute en hora local, una vez (days = 0) o los días indicados. Devuelve el id o 0.
    int AddAt(int hour, int minute, uint8_t days, const std::string& label);
    bool Remove(int id);
    void Clear();
    std::vector<BuddyAlarm> List();
    // La próxima en sonar; false si no hay ninguna (o si todavía no se sabe la hora).
    bool Next(BuddyAlarm& out);
    size_t Count();
    // Llamar cada segundo con la hora ya en hora. Devuelve las que tienen que sonar ahora; las de
    // una vez se borran y las que se repiten pasan a su próxima vez.
    std::vector<BuddyAlarm> TakeDue(time_t now);

    // "lunes a viernes", "todos los días", "una vez", etc.
    static std::string DaysText(uint8_t days);

private:
    std::mutex mutex_;
    std::vector<BuddyAlarm> alarms_;
    int next_id_ = 1;
    int utc_offset_;

    int AddLocked(BuddyAlarm alarm);
    void SortLocked();
    void SaveLocked();
    time_t NextOccurrence(int hour, int minute, uint8_t days, time_t now) const;
};

#endif  // BUDDY_ALARMS_H

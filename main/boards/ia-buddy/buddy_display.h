#ifndef BUDDY_DISPLAY_H
#define BUDDY_DISPLAY_H

#include "device_state.h"
#include "display/lcd_display.h"

#include <ctime>
#include <functional>
#include <string>

#include "buddy_weather.h"

// Pantalla de IA Buddy: la de XiaoZhi (carita, subtítulos) más las pantallas propias
// (reloj, clima, alarmas), el modo noche y la alarma sonando.
enum BuddyPage { kPageFace = 0, kPageClock, kPageWeather, kPageAlarms, kPageCount };

class BuddyDisplay : public SpiLcdDisplay {
public:
    BuddyDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel, int width,
                 int height, int offset_x, int offset_y, bool mirror_x, bool mirror_y,
                 bool swap_xy);

    // XiaoZhi
    virtual void SetupUI() override;
    virtual void SetStatus(const char* status) override;
    virtual void SetChatMessage(const char* role, const char* content) override;
    virtual bool SetEmotion(const char* emotion) override;
    virtual void SetTheme(Theme* theme) override;
    // Avisos abajo, sobre el subtítulo (arriba no entran los largos)
    virtual void ShowNotification(const char* notification, int duration_ms = 3000) override;
    virtual void ShowNotification(const std::string& notification, int duration_ms = 3000) override;

    // Propias
    void OnDeviceState(DeviceState state);
    void ShowPage(BuddyPage page);
    BuddyPage page() const { return page_; }
    // true: la pantalla elegida queda aunque Valis esté hablando ("voz en off")
    void SetHoldPage(bool hold) { hold_page_ = hold; }
    void UpdateClock(const struct tm& local);
    void UpdateWeather(const BuddyWeatherData& data);
    // next_when == 0: no hay alarmas. now: hora UTC actual.
    void UpdateAlarms(time_t next_when, size_t count, time_t now, int utc_offset_seconds);
    void SetNight(bool on);
    void SetRinging(bool on);
    void SetMicMuted(bool muted);
    // Pantalla de "actualizando" que tapa todo (y deja quietas las caritas mientras se reescriben)
    void SetUpdating(bool on, const char* text);
    // Lo que dijo el usuario (no se muestra, pero la placa lo usa para el modo noche y las pantallas)
    void SetUserTextCallback(std::function<void(const std::string&)> callback) {
        on_user_text_ = std::move(callback);
    }

private:
    BuddyPage page_ = kPageFace;
    bool hold_page_ = false;
    DeviceState device_state_ = kDeviceStateUnknown;
    std::string last_emotion_ = "neutral";
    lv_color_t status_color_;
    bool showing_custom_gif_ = false;

    lv_obj_t* pages_[kPageCount] = {};
    lv_obj_t* clock_time_ = nullptr;
    lv_obj_t* clock_date_ = nullptr;
    lv_obj_t* weather_icon_ = nullptr;
    lv_obj_t* weather_temp_ = nullptr;
    lv_obj_t* weather_desc_ = nullptr;
    lv_obj_t* weather_range_ = nullptr;
    lv_obj_t* weather_city_ = nullptr;
    lv_obj_t* weather_valis_ = nullptr;
    lv_obj_t* alarm_title_ = nullptr;
    lv_obj_t* alarm_countdown_ = nullptr;
    lv_obj_t* alarm_detail_ = nullptr;
    lv_obj_t* night_ = nullptr;
    lv_obj_t* ringing_ = nullptr;
    lv_obj_t* ringing_valis_ = nullptr;
    lv_timer_t* ringing_timer_ = nullptr;
    lv_obj_t* mic_label_ = nullptr;
    lv_obj_t* zzz_[3] = {};
    lv_obj_t* update_ = nullptr;
    lv_obj_t* update_label_ = nullptr;
    bool updating_ = false;
    lv_obj_t* note_bar_ = nullptr;
    lv_obj_t* note_label_ = nullptr;
    lv_timer_t* note_timer_ = nullptr;
    std::function<void(const std::string&)> on_user_text_;
    int ringing_frame_ = 0;
    int line_height_ = 0;
    static void SubtitleAnim(void* obj, int32_t v);

    lv_obj_t* CreatePage();
    lv_obj_t* CreateLabel(lv_obj_t* parent, const lv_font_t* font, lv_color_t color);
    lv_obj_t* CreateImage(lv_obj_t* parent, const void* src);
    void ShowCustomGif(const void* dsc);
    void RefreshFace();
    bool SetEmotionInternal(const char* emotion);
    void SetNetworkColor(lv_color_t color);
};

#endif  // BUDDY_DISPLAY_H

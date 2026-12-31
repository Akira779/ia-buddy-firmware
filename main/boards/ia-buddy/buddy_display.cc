#include "buddy_display.h"

#include "application.h"
#include "assets/lang_config.h"
#include "display/lvgl_display/gif/lvgl_gif.h"
#include "display/lvgl_display/lvgl_theme.h"

#include <esp_log.h>
#include <material_symbols.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "buddy_assets.h"

#define TAG "BuddyDisplay"

LV_FONT_DECLARE(BUILTIN_TEXT_FONT);
LV_FONT_DECLARE(BUILTIN_ICON_FONT);
LV_FONT_DECLARE(lv_font_montserrat_40);
LV_FONT_DECLARE(lv_font_montserrat_48);

namespace {

// Colores de las pantallas propias (fondo negro, texto crema como las caritas de la válvula)
const lv_color_t kText = lv_color_hex(0xF3E2BD);
const lv_color_t kDim = lv_color_hex(0x9C927C);
const lv_color_t kAccent = lv_color_hex(0xFFB43C);

// Color del ícono del WiFi según el estado (decidido el 27/12/2026)
const lv_color_t kStatusIdle = lv_color_hex(0xFFFFFF);
const lv_color_t kStatusConnecting = lv_color_hex(0xFFD23C);
const lv_color_t kStatusListening = lv_color_hex(0x46D25A);
const lv_color_t kStatusSpeaking = lv_color_hex(0x46C8FF);

// Imagen PNG o GIF guardada dentro del firmware (LVGL la decodifica al mostrarla)
struct RawImage {
    lv_image_dsc_t dsc;
    RawImage(const uint8_t* data, size_t size) {
        memset(&dsc, 0, sizeof(dsc));
        dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        dsc.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
        dsc.data = data;
        dsc.data_size = size;
    }
};

#define BUDDY_IMG(name) static RawImage img_##name(buddy_##name, buddy_##name##_len)
BUDDY_IMG(valis_reloj_png);
BUDDY_IMG(valis_sol_png);
BUDDY_IMG(valis_nublado_png);
BUDDY_IMG(valis_lluvia_png);
BUDDY_IMG(valis_frio_png);
BUDDY_IMG(valis_luna_png);
BUDDY_IMG(valis_alarma_png);
BUDDY_IMG(valis_alarma_1_png);
BUDDY_IMG(valis_alarma_2_png);
BUDDY_IMG(valis_durmiendo_png);
BUDDY_IMG(clima_sol_png);
BUDDY_IMG(clima_luna_png);
BUDDY_IMG(clima_parcial_png);
BUDDY_IMG(clima_parcial_noche_png);
BUDDY_IMG(clima_nube_png);
BUDDY_IMG(clima_lluvia_png);
BUDDY_IMG(clima_tormenta_png);
BUDDY_IMG(clima_nieve_png);
BUDDY_IMG(clima_niebla_png);
BUDDY_IMG(escuchando_gif);
BUDDY_IMG(hablando_gif);

const char* kDias[] = {"Domingo", "Lunes", "Martes", "Miércoles", "Jueves", "Viernes", "Sábado"};
const char* kMeses[] = {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio",
                        "agosto", "septiembre", "octubre", "noviembre", "diciembre"};

bool IsClockText(const char* s) {
    return s != nullptr && strlen(s) == 5 && s[2] == ':' && isdigit((unsigned char)s[0]) &&
           isdigit((unsigned char)s[1]) && isdigit((unsigned char)s[3]) && isdigit((unsigned char)s[4]);
}

void ZzzAnim(void* obj, int32_t v) {
    // v va de 0 a 100: sube, se agranda y se desvanece
    auto label = static_cast<lv_obj_t*>(obj);
    lv_obj_set_style_translate_y(label, -v * 50 / 100, 0);
    lv_obj_set_style_translate_x(label, v * 22 / 100, 0);
    lv_opa_t opa = v < 70 ? (lv_opa_t)LV_OPA_COVER : (lv_opa_t)(255 - (v - 70) * 255 / 30);
    lv_obj_set_style_opa(label, opa, 0);
}

}  // namespace

BuddyDisplay::BuddyDisplay(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_handle_t panel,
                           int width, int height, int offset_x, int offset_y, bool mirror_x,
                           bool mirror_y, bool swap_xy)
    : SpiLcdDisplay(panel_io, panel, width, height, offset_x, offset_y, mirror_x, mirror_y,
                    swap_xy) {
    status_color_ = kStatusIdle;
}

lv_obj_t* BuddyDisplay::CreatePage() {
    lv_obj_t* page = lv_obj_create(lv_screen_active());
    lv_obj_set_size(page, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_pad_all(page, 0, 0);
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    lv_obj_set_scrollbar_mode(page, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(page, LV_OBJ_FLAG_HIDDEN);
    return page;
}

lv_obj_t* BuddyDisplay::CreateLabel(lv_obj_t* parent, const lv_font_t* font, lv_color_t color) {
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, "");
    return label;
}

lv_obj_t* BuddyDisplay::CreateImage(lv_obj_t* parent, const void* src) {
    lv_obj_t* img = lv_image_create(parent);
    lv_image_set_src(img, src);
    return img;
}

void BuddyDisplay::SetupUI() {
    SpiLcdDisplay::SetupUI();

    DisplayLockGuard lock(this);
    // Fuentes fijas del firmware, no las del tema: cuando se cargan las caritas de 0x800000,
    // XiaoZhi cambia la fuente del tema y borra la anterior. Una etiqueta que apuntara a esa
    // fuente borrada cuelga la placa (pasó en la primera prueba). Estas no se borran nunca y
    // además traen acentos, ñ, ¿, ¡ y °.
    const lv_font_t* text_font = &BUILTIN_TEXT_FONT;
    const lv_font_t* icon_font = &BUILTIN_ICON_FONT;

    // Avisos de arriba con la misma fuente fija (la de las caritas puede no tener acentos)
    if (status_label_ != nullptr) lv_obj_set_style_text_font(status_label_, text_font, 0);
    if (notification_label_ != nullptr) lv_obj_set_style_text_font(notification_label_, text_font, 0);

    // Subir el dibujo para que el texto de abajo no tape los zapatos
    if (emoji_box_ != nullptr) {
        lv_obj_align(emoji_box_, LV_ALIGN_CENTER, 0, -30);
    }
    // Subtítulo en dos líneas como máximo: la barra de abajo tiene alto fijo y, si la frase es
    // más larga, el texto sube de a poco (ver SetChatMessage)
    if (chat_message_label_ != nullptr && bottom_bar_ != nullptr) {
        line_height_ = text_font->line_height;
        lv_obj_set_style_text_font(chat_message_label_, text_font, 0);
        lv_label_set_long_mode(chat_message_label_, LV_LABEL_LONG_WRAP);
        lv_obj_set_height(chat_message_label_, LV_SIZE_CONTENT);
        lv_obj_align(chat_message_label_, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_pad_top(bottom_bar_, 4, 0);
        lv_obj_set_style_pad_bottom(bottom_bar_, 4, 0);
        lv_obj_set_height(bottom_bar_, line_height_ * 2 + 8);
        lv_obj_remove_flag(bottom_bar_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(bottom_bar_, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    // Ícono de micrófono silenciado, a la derecha de la barra de arriba
    if (battery_label_ != nullptr) {
        mic_label_ = lv_label_create(lv_obj_get_parent(battery_label_));
        lv_obj_set_style_text_font(mic_label_, icon_font, 0);
        lv_obj_set_style_text_color(mic_label_, lv_color_hex(0xFF5A46), 0);
        lv_label_set_text(mic_label_, "");
    }

    // ---- Reloj ----
    lv_obj_t* p = pages_[kPageClock] = CreatePage();
    clock_time_ = CreateLabel(p, &lv_font_montserrat_48, kText);
    lv_obj_align(clock_time_, LV_ALIGN_TOP_MID, 0, 44);
    clock_date_ = CreateLabel(p, text_font, kDim);
    lv_obj_set_width(clock_date_, LV_HOR_RES - 16);
    lv_label_set_long_mode(clock_date_, LV_LABEL_LONG_WRAP);
    lv_obj_align(clock_date_, LV_ALIGN_TOP_MID, 0, 102);
    lv_obj_align(CreateImage(p, &img_valis_reloj_png.dsc), LV_ALIGN_BOTTOM_MID, 0, -8);

    // ---- Clima ----
    p = pages_[kPageWeather] = CreatePage();
    lv_obj_t* row = lv_obj_create(p);
    lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 34);
    weather_icon_ = CreateImage(row, &img_clima_nube_png.dsc);
    weather_temp_ = CreateLabel(row, &lv_font_montserrat_48, kText);
    lv_label_set_text(weather_temp_, "--");
    weather_desc_ = CreateLabel(p, text_font, kText);
    lv_obj_set_width(weather_desc_, LV_HOR_RES - 12);
    lv_label_set_long_mode(weather_desc_, LV_LABEL_LONG_DOT);
    lv_obj_align(weather_desc_, LV_ALIGN_TOP_MID, 0, 92);
    lv_label_set_text(weather_desc_, "Buscando el clima...");
    weather_range_ = CreateLabel(p, text_font, kDim);
    lv_obj_align(weather_range_, LV_ALIGN_TOP_MID, 0, 118);
    weather_city_ = CreateLabel(p, text_font, kDim);
    lv_obj_set_size(weather_city_, 140, text_font->line_height);
    lv_label_set_long_mode(weather_city_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(weather_city_, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_align(weather_city_, LV_ALIGN_BOTTOM_LEFT, 8, -8);
    weather_valis_ = CreateImage(p, &img_valis_luna_png.dsc);
    lv_obj_align(weather_valis_, LV_ALIGN_BOTTOM_RIGHT, -10, -6);

    // ---- Alarmas ----
    p = pages_[kPageAlarms] = CreatePage();
    alarm_title_ = CreateLabel(p, text_font, kDim);
    lv_obj_align(alarm_title_, LV_ALIGN_TOP_MID, 0, 36);
    alarm_countdown_ = CreateLabel(p, &lv_font_montserrat_40, kText);
    lv_obj_align(alarm_countdown_, LV_ALIGN_TOP_MID, 0, 62);
    alarm_detail_ = CreateLabel(p, text_font, kDim);
    lv_obj_set_width(alarm_detail_, LV_HOR_RES - 16);
    lv_label_set_long_mode(alarm_detail_, LV_LABEL_LONG_WRAP);
    lv_obj_align(alarm_detail_, LV_ALIGN_TOP_MID, 0, 110);
    lv_obj_align(CreateImage(p, &img_valis_alarma_png.dsc), LV_ALIGN_BOTTOM_MID, 0, -8);
    lv_label_set_text(alarm_title_, "Sin alarmas");

    // Las barras de XiaoZhi (ícono de WiFi, avisos) quedan por encima de las pantallas
    if (top_bar_ != nullptr) lv_obj_move_foreground(top_bar_);
    if (status_bar_ != nullptr) lv_obj_move_foreground(status_bar_);

    // ---- Alarma sonando (tapa todo) ----
    ringing_ = CreatePage();
    lv_obj_t* title = CreateLabel(ringing_, text_font, kAccent);
    lv_label_set_text(title, "¡Alarma!");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 10);
    ringing_valis_ = CreateImage(ringing_, &img_valis_alarma_1_png.dsc);
    lv_obj_align(ringing_valis_, LV_ALIGN_CENTER, 0, 4);
    lv_obj_t* hint = CreateLabel(ringing_, text_font, kDim);
    lv_label_set_text(hint, "Apretá la perilla");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -8);
    ringing_timer_ = lv_timer_create(
        [](lv_timer_t* t) {
            auto self = static_cast<BuddyDisplay*>(lv_timer_get_user_data(t));
            self->ringing_frame_ ^= 1;
            lv_image_set_src(self->ringing_valis_, self->ringing_frame_ ? &img_valis_alarma_2_png.dsc
                                                                         : &img_valis_alarma_1_png.dsc);
        },
        180, this);
    lv_timer_pause(ringing_timer_);

    // ---- Modo noche (tapa todo) ----
    night_ = CreatePage();
    lv_obj_t* sleeper = CreateImage(night_, &img_valis_durmiendo_png.dsc);
    lv_obj_align(sleeper, LV_ALIGN_CENTER, -6, 14);
    for (int i = 0; i < 3; i++) {
        zzz_[i] = CreateLabel(night_, i == 2 ? &lv_font_montserrat_40 : text_font, kDim);
        lv_label_set_text(zzz_[i], "z");
        lv_obj_align(zzz_[i], LV_ALIGN_CENTER, 52, -58);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, zzz_[i]);
        lv_anim_set_exec_cb(&a, ZzzAnim);
        lv_anim_set_values(&a, 0, 100);
        lv_anim_set_duration(&a, 2400);
        lv_anim_set_delay(&a, i * 800);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    }

    // ---- Actualizando (tapa todo) ----
    update_ = CreatePage();
    update_label_ = CreateLabel(update_, text_font, kAccent);
    lv_obj_set_width(update_label_, LV_HOR_RES - 20);
    lv_label_set_long_mode(update_label_, LV_LABEL_LONG_WRAP);
    lv_obj_align(update_label_, LV_ALIGN_CENTER, 0, -14);
    lv_obj_t* update_hint = CreateLabel(update_, text_font, kDim);
    lv_obj_set_width(update_hint, LV_HOR_RES - 20);
    lv_label_set_long_mode(update_hint, LV_LABEL_LONG_WRAP);
    lv_label_set_text(update_hint, "No desenchufes el Buddy");
    lv_obj_align(update_hint, LV_ALIGN_CENTER, 0, 30);

    // ---- Avisos abajo (tapan el subtítulo un rato) ----
    note_bar_ = lv_obj_create(lv_screen_active());
    lv_obj_set_size(note_bar_, LV_HOR_RES, text_font->line_height * 2 + 8);
    lv_obj_set_style_radius(note_bar_, 0, 0);
    lv_obj_set_style_border_width(note_bar_, 0, 0);
    lv_obj_set_style_pad_all(note_bar_, 4, 0);
    lv_obj_set_style_bg_color(note_bar_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(note_bar_, LV_OPA_COVER, 0);
    lv_obj_set_scrollbar_mode(note_bar_, LV_SCROLLBAR_MODE_OFF);
    lv_obj_remove_flag(note_bar_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(note_bar_, LV_ALIGN_BOTTOM_MID, 0, 0);
    note_label_ = CreateLabel(note_bar_, text_font, kAccent);
    lv_obj_set_width(note_label_, LV_HOR_RES - 8);
    lv_label_set_long_mode(note_label_, LV_LABEL_LONG_WRAP);
    lv_obj_center(note_label_);
    lv_obj_add_flag(note_bar_, LV_OBJ_FLAG_HIDDEN);
}

void BuddyDisplay::SetUpdating(bool on, const char* text) {
    DisplayLockGuard lock(this);
    updating_ = on;
    if (update_ == nullptr) {
        return;
    }
    if (on) {
        lv_label_set_text(update_label_, text != nullptr ? text : "");
        lv_obj_remove_flag(update_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(update_);
        if (gif_controller_) gif_controller_->Pause();
    } else {
        lv_obj_add_flag(update_, LV_OBJ_FLAG_HIDDEN);
        if (gif_controller_ && page_ == kPageFace) gif_controller_->Start();
    }
}

void BuddyDisplay::ShowNotification(const std::string& notification, int duration_ms) {
    ShowNotification(notification.c_str(), duration_ms);
}

void BuddyDisplay::ShowNotification(const char* notification, int duration_ms) {
    if (notification == nullptr) {
        return;
    }
    DisplayLockGuard lock(this);
    if (note_bar_ == nullptr) {
        SpiLcdDisplay::ShowNotification(notification, duration_ms);
        return;
    }
    lv_label_set_text(note_label_, notification);
    lv_obj_center(note_label_);
    lv_obj_remove_flag(note_bar_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(note_bar_);
    if (note_timer_ != nullptr) {
        lv_timer_delete(note_timer_);
        note_timer_ = nullptr;
    }
    note_timer_ = lv_timer_create(
        [](lv_timer_t* t) {
            auto self = static_cast<BuddyDisplay*>(lv_timer_get_user_data(t));
            lv_obj_add_flag(self->note_bar_, LV_OBJ_FLAG_HIDDEN);
            self->note_timer_ = nullptr;
            lv_timer_delete(t);
        },
        duration_ms > 0 ? duration_ms : 3000, this);
}

void BuddyDisplay::SetNetworkColor(lv_color_t color) {
    status_color_ = color;
    if (network_label_ != nullptr) {
        lv_obj_set_style_text_color(network_label_, color, 0);
    }
}

void BuddyDisplay::SetStatus(const char* status) {
    if (status == nullptr) {
        return;
    }
    // Los estados de siempre no se escriben: se muestran pintando el ícono del WiFi.
    // El texto queda solo para avisos importantes (errores, configuración del WiFi, etc.).
    lv_color_t color;
    bool routine = true;
    if (strcmp(status, Lang::Strings::STANDBY) == 0 || IsClockText(status)) {
        color = kStatusIdle;
    } else if (strcmp(status, Lang::Strings::CONNECTING) == 0) {
        color = kStatusConnecting;
    } else if (strcmp(status, Lang::Strings::LISTENING) == 0) {
        color = kStatusListening;
    } else if (strcmp(status, Lang::Strings::SPEAKING) == 0) {
        color = kStatusSpeaking;
    } else {
        routine = false;
    }
    if (!routine) {
        SpiLcdDisplay::SetStatus(status);
        return;
    }
    DisplayLockGuard lock(this);
    SetNetworkColor(color);
    if (status_label_ != nullptr) {
        lv_label_set_text(status_label_, "");
    }
}

void BuddyDisplay::SetTheme(Theme* theme) {
    SpiLcdDisplay::SetTheme(theme);
    DisplayLockGuard lock(this);
    SetNetworkColor(status_color_);
}

void BuddyDisplay::SetChatMessage(const char* role, const char* content) {
    // No mostrar lo que dice el usuario: solo lo que dice Valis
    if (role != nullptr && strcmp(role, "user") == 0) {
        if (content != nullptr && content[0] != '\0' && on_user_text_) {
            on_user_text_(content);
        }
        return;
    }
    if (updating_) {
        return;
    }
    // El servidor a veces manda como texto el nombre de la herramienta que usa Valis
    // (por ejemplo "self.weather.get"): eso no es para mostrar
    if (content != nullptr && strstr(content, "self.") != nullptr) {
        return;
    }
    SpiLcdDisplay::SetChatMessage(role, content);

    DisplayLockGuard lock(this);
    if (chat_message_label_ == nullptr || line_height_ == 0) {
        return;
    }
    lv_anim_delete(chat_message_label_, SubtitleAnim);
    lv_obj_set_style_translate_y(chat_message_label_, 0, 0);
    lv_obj_update_layout(chat_message_label_);
    int extra = lv_obj_get_height(chat_message_label_) - line_height_ * 2;
    if (extra > 0) {
        // Esperar 2 s, subir el texto (unos 2,5 s por cada dos líneas extra) y volver a empezar
        int lines = (extra + line_height_ - 1) / line_height_;
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, chat_message_label_);
        lv_anim_set_exec_cb(&a, SubtitleAnim);
        lv_anim_set_values(&a, 0, -extra);
        lv_anim_set_duration(&a, 1250 * lines);
        lv_anim_set_delay(&a, 2000);
        lv_anim_set_repeat_delay(&a, 2500);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    }
}

void BuddyDisplay::SubtitleAnim(void* obj, int32_t v) {
    lv_obj_set_style_translate_y(static_cast<lv_obj_t*>(obj), v, 0);
}

void BuddyDisplay::ShowCustomGif(const void* dsc_ptr) {
    auto dsc = static_cast<const lv_image_dsc_t*>(dsc_ptr);
    DisplayLockGuard lock(this);
    if (emoji_image_ == nullptr) {
        return;
    }
    if (gif_controller_) {
        gif_controller_->Stop();
        gif_controller_.reset();
    }
    gif_controller_ = std::make_unique<LvglGif>(dsc);
    if (!gif_controller_->IsLoaded()) {
        ESP_LOGE(TAG, "No se pudo abrir la animación propia");
        gif_controller_.reset();
        showing_custom_gif_ = false;
        return;
    }
    gif_controller_->SetFrameCallback(
        [this]() { lv_image_set_src(emoji_image_, gif_controller_->image_dsc()); });
    lv_image_set_src(emoji_image_, gif_controller_->image_dsc());
    gif_controller_->Start();
    emotion_uses_image_ = true;
    showing_custom_gif_ = true;
    ShowEmotion();
}

bool BuddyDisplay::SetEmotion(const char* emotion) {
    if (updating_) {
        return true;  // las caritas se están reescribiendo: no tocarlas
    }
    bool shown = SetEmotionInternal(emotion);
    // Con otra pantalla encima, la animación de la carita no hace falta
    if (page_ != kPageFace) {
        DisplayLockGuard lock(this);
        if (gif_controller_) gif_controller_->Pause();
    }
    return shown;
}

bool BuddyDisplay::SetEmotionInternal(const char* emotion) {
    if (emotion != nullptr && emotion != last_emotion_.c_str()) {
        last_emotion_ = emotion;
    }
    auto state = Application::GetInstance().GetDeviceState();
    // Escuchando: Valis con la mano en la oreja
    if (state == kDeviceStateListening) {
        if (!showing_custom_gif_) {
            ShowCustomGif(&img_escuchando_gif.dsc);
        }
        return true;
    }
    // Hablando con cara neutral: mueve la boca y titila el filamento
    if (state == kDeviceStateSpeaking && last_emotion_ == "neutral") {
        ShowCustomGif(&img_hablando_gif.dsc);
        return true;
    }
    showing_custom_gif_ = false;
    return SpiLcdDisplay::SetEmotion(last_emotion_.c_str());
}

void BuddyDisplay::RefreshFace() {
    showing_custom_gif_ = false;
    SetEmotion(last_emotion_.c_str());
}

void BuddyDisplay::OnDeviceState(DeviceState state) {
    if (state == device_state_) {
        return;
    }
    device_state_ = state;
    if (state != kDeviceStateIdle && page_ != kPageFace && !hold_page_) {
        ShowPage(kPageFace);
    }
    if (state == kDeviceStateListening || state == kDeviceStateSpeaking ||
        state == kDeviceStateIdle) {
        RefreshFace();
    }
}

void BuddyDisplay::ShowPage(BuddyPage page) {
    DisplayLockGuard lock(this);
    page_ = page;
    for (int i = 1; i < kPageCount; i++) {
        if (pages_[i] == nullptr) {
            continue;
        }
        if (i == page) {
            lv_obj_remove_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(pages_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    // La animación de la carita no hace falta mientras está tapada
    if (gif_controller_ && !updating_) {
        if (page == kPageFace) {
            gif_controller_->Start();
        } else {
            gif_controller_->Pause();
        }
    }
}

void BuddyDisplay::UpdateClock(const struct tm& local) {
    DisplayLockGuard lock(this);
    if (clock_time_ == nullptr) {
        return;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "%02d:%02d", local.tm_hour, local.tm_min);
    lv_label_set_text(clock_time_, buf);
    snprintf(buf, sizeof(buf), "%s %d de %s", kDias[local.tm_wday % 7], local.tm_mday,
             kMeses[local.tm_mon % 12]);
    lv_label_set_text(clock_date_, buf);
}

void BuddyDisplay::UpdateWeather(const BuddyWeatherData& data) {
    DisplayLockGuard lock(this);
    if (weather_temp_ == nullptr) {
        return;
    }
    if (!data.valid) {
        lv_label_set_text(weather_temp_, "--");
        lv_label_set_text(weather_desc_, "Sin datos del clima");
        lv_label_set_text(weather_range_, "");
        return;
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "%d°", (int)lroundf(data.temperature));
    lv_label_set_text(weather_temp_, buf);
    lv_label_set_text(weather_desc_, BuddyWeather::Describe(data.code, data.is_day));
    snprintf(buf, sizeof(buf), "Máx %d°  ·  Mín %d°", (int)lroundf(data.temp_max),
             (int)lroundf(data.temp_min));
    lv_label_set_text(weather_range_, buf);
    lv_label_set_text(weather_city_, data.city.c_str());

    const void* icon = &img_clima_nube_png.dsc;
    const void* valis = &img_valis_nublado_png.dsc;
    switch (BuddyWeather::KindFromCode(data.code)) {
        case BuddyWeatherKind::Clear:
            icon = data.is_day ? (const void*)&img_clima_sol_png.dsc : (const void*)&img_clima_luna_png.dsc;
            valis = data.is_day ? (const void*)&img_valis_sol_png.dsc : (const void*)&img_valis_luna_png.dsc;
            break;
        case BuddyWeatherKind::PartlyCloudy:
            icon = data.is_day ? (const void*)&img_clima_parcial_png.dsc
                               : (const void*)&img_clima_parcial_noche_png.dsc;
            valis = data.is_day ? (const void*)&img_valis_sol_png.dsc : (const void*)&img_valis_nublado_png.dsc;
            break;
        case BuddyWeatherKind::Cloudy:
            icon = &img_clima_nube_png.dsc;
            break;
        case BuddyWeatherKind::Fog:
            icon = &img_clima_niebla_png.dsc;
            break;
        case BuddyWeatherKind::Rain:
            icon = &img_clima_lluvia_png.dsc;
            valis = &img_valis_lluvia_png.dsc;
            break;
        case BuddyWeatherKind::Storm:
            icon = &img_clima_tormenta_png.dsc;
            valis = &img_valis_lluvia_png.dsc;
            break;
        case BuddyWeatherKind::Snow:
            icon = &img_clima_nieve_png.dsc;
            valis = &img_valis_frio_png.dsc;
            break;
    }
    // Con frío (12 °C o menos) y sin lluvia, Valis se pone la bufanda
    if (data.temperature <= 12 && valis != (const void*)&img_valis_lluvia_png.dsc) {
        valis = &img_valis_frio_png.dsc;
    }
    lv_image_set_src(weather_icon_, icon);
    lv_image_set_src(weather_valis_, valis);
}

void BuddyDisplay::UpdateAlarms(time_t next_when, size_t count, time_t now, int utc_offset_seconds) {
    DisplayLockGuard lock(this);
    if (alarm_title_ == nullptr) {
        return;
    }
    if (next_when == 0 || count == 0) {
        lv_label_set_text(alarm_title_, "");
        lv_label_set_text(alarm_countdown_, "");
        lv_label_set_text(alarm_detail_, "Sin alarmas activas");
        lv_obj_align(alarm_detail_, LV_ALIGN_TOP_MID, 0, 70);
        return;
    }
    long left = static_cast<long>(next_when - now);
    if (left < 0) left = 0;
    char buf[64];
    lv_label_set_text(alarm_title_, "Próxima alarma en");
    if (left >= 3600) {
        snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", left / 3600, (left / 60) % 60, left % 60);
    } else {
        snprintf(buf, sizeof(buf), "%02ld:%02ld", left / 60, left % 60);
    }
    lv_label_set_text(alarm_countdown_, buf);
    time_t local = next_when + utc_offset_seconds;
    struct tm tm_local;
    gmtime_r(&local, &tm_local);
    if (count > 1) {
        snprintf(buf, sizeof(buf), "a las %02d:%02d  (+%u más)", tm_local.tm_hour, tm_local.tm_min,
                 (unsigned)(count - 1));
    } else {
        snprintf(buf, sizeof(buf), "a las %02d:%02d", tm_local.tm_hour, tm_local.tm_min);
    }
    lv_label_set_text(alarm_detail_, buf);
    lv_obj_align(alarm_detail_, LV_ALIGN_TOP_MID, 0, 110);
}

void BuddyDisplay::SetNight(bool on) {
    DisplayLockGuard lock(this);
    if (night_ == nullptr) {
        return;
    }
    if (on) {
        lv_obj_move_foreground(night_);
        lv_obj_remove_flag(night_, LV_OBJ_FLAG_HIDDEN);
        if (gif_controller_) gif_controller_->Pause();
    } else {
        lv_obj_add_flag(night_, LV_OBJ_FLAG_HIDDEN);
        if (gif_controller_ && page_ == kPageFace) gif_controller_->Start();
    }
}

void BuddyDisplay::SetRinging(bool on) {
    DisplayLockGuard lock(this);
    if (ringing_ == nullptr) {
        return;
    }
    if (on) {
        lv_obj_move_foreground(ringing_);
        lv_obj_remove_flag(ringing_, LV_OBJ_FLAG_HIDDEN);
        lv_timer_resume(ringing_timer_);
    } else {
        lv_obj_add_flag(ringing_, LV_OBJ_FLAG_HIDDEN);
        lv_timer_pause(ringing_timer_);
    }
}

void BuddyDisplay::SetMicMuted(bool muted) {
    DisplayLockGuard lock(this);
    if (mic_label_ != nullptr) {
        lv_label_set_text(mic_label_, muted ? MATERIAL_SYMBOLS_MIC_OFF : "");
    }
}

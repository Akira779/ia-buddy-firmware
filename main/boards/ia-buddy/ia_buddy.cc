// IA Buddy (Valis): placa propia basada en xingzhi-cube-1.54tft-wifi, sin batería,
// con perilla KY-040, pantallas de reloj, clima y alarmas, modo noche y página web.
#include "application.h"
#include "assets/lang_config.h"
#include "board.h"
#include "button.h"
#include "codecs/no_audio_codec.h"
#include "config.h"
#include "knob.h"
#include "led/led.h"
#include "mcp_server.h"
#include "settings.h"
#include "wifi_board.h"
#include "wifi_manager.h"

#include <cJSON.h>
#include <driver/spi_common.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_vendor.h>
#include <esp_log.h>
#include <esp_app_desc.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_image_format.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <nvs.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "buddy_alarms.h"
#include "buddy_assets.h"
#include "buddy_display.h"
#include "buddy_weather.h"
#include "buddy_web.h"

#define TAG "IaBuddy"

class IaBuddyBoard;

// XiaoZhi avisa cada cambio de estado a la "luz" de la placa. La usamos para enterarnos.
class BuddyStateHook : public Led {
public:
    explicit BuddyStateHook(IaBuddyBoard* board) : board_(board) {}
    void OnStateChanged() override;

private:
    IaBuddyBoard* board_;
};

class IaBuddyBoard : public WifiBoard {
private:
    Button boot_button_;
    Knob* knob_ = nullptr;
    BuddyDisplay* display_ = nullptr;
    BuddyStateHook state_hook_;
    BuddyAlarms alarms_{BUDDY_UTC_OFFSET_SECONDS};
    BuddyWeather weather_;
    BuddyWeb* web_ = nullptr;
    esp_lcd_panel_io_handle_t panel_io_ = nullptr;
    esp_lcd_panel_handle_t panel_ = nullptr;
    esp_timer_handle_t tick_timer_ = nullptr;
    esp_timer_handle_t chime_timer_ = nullptr;
    TaskHandle_t ui_task_ = nullptr;

    // Avisos para la tarea propia de la placa. Los temporizadores y la perilla corren en la tarea
    // de esp_timer, que tiene poca memoria y la comparten todos: ahí solo se avisa, y el trabajo
    // (pantalla, alarmas) se hace en ui_task_.
    static constexpr uint32_t kEvTick = 1 << 0;
    static constexpr uint32_t kEvRotateCw = 1 << 1;
    static constexpr uint32_t kEvRotateCcw = 1 << 2;
    static constexpr uint32_t kEvChime = 1 << 3;
    std::atomic<bool> chime_pending_{false};
    std::atomic<int> requested_page_{-1};  // pantalla pedida por voz, se muestra al terminar la charla
    std::atomic<bool> page_spoke_{false};  // Valis ya contestó el pedido de pantalla
    bool closing_ = false;                  // ya se pidió cerrar la charla (solo tarea principal)
    std::atomic<bool> ring_invoke_pending_{false};  // falta que Valis avise la alarma
    std::atomic<bool> close_on_listen_{false};      // cerrar la charla apenas vuelva a escuchar

    std::atomic<bool> night_{false};
    std::atomic<bool> night_pending_{false};
    std::atomic<bool> muted_{false};
    std::atomic<bool> ringing_{false};
    std::atomic<bool> ringing_spoke_{false};   // Valis ya habló después de que sonó la alarma
    std::atomic<bool> night_spoke_{false};     // Valis ya se despidió después de pedir modo noche
    int64_t last_input_us_ = 0;
    int64_t last_knob_us_ = 0;
    int64_t ringing_since_us_ = 0;
    std::atomic<int64_t> last_chime_us_{0};
    int last_clock_minute_ = -1;
    std::atomic<bool> network_ready_{false};
    std::atomic<bool> updating_{false};  // se está cargando un firmware o caritas desde la web

    // Opciones de la página web (se guardan en la memoria, espacio "buddy")
    std::atomic<int> face_secs_{45};       // volver a la carita; 0 = nunca
    std::atomic<int> night_brightness_{4};
    std::atomic<bool> night_auto_{false};
    std::atomic<int> night_from_{23 * 60};  // minutos desde la medianoche
    std::atomic<int> night_to_{7 * 60};
    std::atomic<bool> question_pages_{true};
    std::atomic<bool> keep_listening_{false};
    int last_auto_minute_ = -1;

    // ---------- hora local (UTC-3 fija) ----------
    static struct tm LocalNow() {
        time_t local = time(nullptr) + BUDDY_UTC_OFFSET_SECONDS;
        struct tm tm_local;
        gmtime_r(&local, &tm_local);
        return tm_local;
    }
    static bool TimeIsSet() { return time(nullptr) > 1735689600; }  // después del 1/1/2025

    // ---------- inicialización ----------
    void InitializeSpi() {
        spi_bus_config_t buscfg = {};
        buscfg.mosi_io_num = DISPLAY_SDA;
        buscfg.miso_io_num = GPIO_NUM_NC;
        buscfg.sclk_io_num = DISPLAY_SCL;
        buscfg.quadwp_io_num = GPIO_NUM_NC;
        buscfg.quadhd_io_num = GPIO_NUM_NC;
        buscfg.max_transfer_sz = DISPLAY_WIDTH * DISPLAY_HEIGHT * sizeof(uint16_t);
        ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &buscfg, SPI_DMA_CH_AUTO));
    }

    void InitializeDisplay() {
        esp_lcd_panel_io_spi_config_t io_config = {};
        io_config.cs_gpio_num = DISPLAY_CS;
        io_config.dc_gpio_num = DISPLAY_DC;
        io_config.spi_mode = 3;
        io_config.pclk_hz = 80 * 1000 * 1000;
        io_config.trans_queue_depth = 10;
        io_config.lcd_cmd_bits = 8;
        io_config.lcd_param_bits = 8;
        ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI3_HOST, &io_config, &panel_io_));

        esp_lcd_panel_dev_config_t panel_config = {};
        panel_config.reset_gpio_num = DISPLAY_RES;
        panel_config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        panel_config.bits_per_pixel = 16;
        ESP_ERROR_CHECK(esp_lcd_new_panel_st7789(panel_io_, &panel_config, &panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_init(panel_));
        ESP_ERROR_CHECK(esp_lcd_panel_swap_xy(panel_, DISPLAY_SWAP_XY));
        ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel_, DISPLAY_MIRROR_X, DISPLAY_MIRROR_Y));
        ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel_, true));

        display_ = new BuddyDisplay(panel_io_, panel_, DISPLAY_WIDTH, DISPLAY_HEIGHT,
                                    DISPLAY_OFFSET_X, DISPLAY_OFFSET_Y, DISPLAY_MIRROR_X,
                                    DISPLAY_MIRROR_Y, DISPLAY_SWAP_XY);
    }

    void InitializeInputs() {
        boot_button_.OnClick([this]() { OnClick(); });
        boot_button_.OnLongPress([this]() { OnLongPress(); });
        boot_button_.OnDoubleClick([this]() { ShowWebAddress(); });

        knob_ = new Knob(KNOB_GPIO_A, KNOB_GPIO_B);
        knob_->OnRotate([this](bool clockwise) {
            // La KY-040 a veces manda más de un paso por "clic": uno cada 150 ms como máximo
            int64_t now = esp_timer_get_time();
            if (now - last_knob_us_ < 150 * 1000) {
                return;
            }
            last_knob_us_ = now;
            ESP_LOGI(TAG, "Perilla: giro %s", clockwise ? "derecha" : "izquierda");
            Notify(clockwise ? kEvRotateCw : kEvRotateCcw);
        });
    }

    void Notify(uint32_t bits) {
        if (ui_task_ != nullptr) {
            xTaskNotify(ui_task_, bits, eSetBits);
        }
    }

    void UiTask() {
        ESP_LOGI(TAG, "Tarea buddy_ui en marcha");
        while (true) {
            uint32_t bits = 0;
            xTaskNotifyWait(0, UINT32_MAX, &bits, portMAX_DELAY);
            if (bits & kEvRotateCw) OnRotate(true);
            if (bits & kEvRotateCcw) OnRotate(false);
            if (bits & kEvTick) OnTick();
            if (bits & kEvChime) OnChimeTimer();
        }
    }

    void InitializeTimers() {
        xTaskCreate([](void* arg) { static_cast<IaBuddyBoard*>(arg)->UiTask(); }, "buddy_ui", 6144,
                    this, 3, &ui_task_);

        esp_timer_create_args_t tick = {};
        tick.callback = [](void* arg) { static_cast<IaBuddyBoard*>(arg)->Notify(kEvTick); };
        tick.arg = this;
        tick.name = "buddy_tick";
        ESP_ERROR_CHECK(esp_timer_create(&tick, &tick_timer_));
        ESP_ERROR_CHECK(esp_timer_start_periodic(tick_timer_, 1000 * 1000));

        esp_timer_create_args_t chime = {};
        chime.callback = [](void* arg) { static_cast<IaBuddyBoard*>(arg)->Notify(kEvChime); };
        chime.arg = this;
        chime.name = "buddy_chime";
        ESP_ERROR_CHECK(esp_timer_create(&chime, &chime_timer_));
    }

    // ---------- perilla ----------
    void TouchInput() { last_input_us_ = esp_timer_get_time(); }

    void OnClick() {
        TouchInput();
        if (updating_) return;
        auto& app = Application::GetInstance();
        if (ringing_) {
            app.Schedule([this]() { StopRinging(); });
            return;
        }
        if (night_) {
            app.Schedule([this]() { ExitNight(); });
            return;
        }
        if (app.GetDeviceState() == kDeviceStateStarting) {
            EnterWifiConfigMode();
            return;
        }
        if (muted_) {
            display_->ShowNotification("Micrófono silenciado");
            return;
        }
        display_->SetHoldPage(false);
        display_->ShowPage(kPageFace);
        app.ToggleChatState();
    }

    void OnLongPress() {
        TouchInput();
        if (updating_) return;
        if (ringing_ || night_) {
            return;
        }
        Application::GetInstance().Schedule([this]() { SetMuted(!muted_); });
    }

    void OnRotate(bool clockwise) {
        TouchInput();
        if (updating_) return;
        if (ringing_ || night_) {
            return;
        }
        auto state = Application::GetInstance().GetDeviceState();
        if (state != kDeviceStateIdle) {
            ESP_LOGI(TAG, "Perilla: no cambio de pantalla (estado %d)", static_cast<int>(state));
            return;  // durante la charla queda la carita
        }
        int page = static_cast<int>(display_->page()) + (clockwise ? 1 : -1);
        page = (page + kPageCount) % kPageCount;
        display_->ShowPage(static_cast<BuddyPage>(page));
        if (page == kPageWeather) {
            display_->UpdateWeather(weather_.Get());
        }
        RefreshPages();
    }

    void ShowWebAddress() {
        TouchInput();
        std::string ip = WifiIp();
        if (!ip.empty()) {
            std::string text = "Configuración: " + ip;
            display_->ShowNotification(text.c_str(), 10000);
        } else {
            display_->ShowNotification("Sin WiFi", 3000);
        }
    }

    // Dirección IP en el WiFi de la casa, o vacío si todavía no hay conexión. No hay que preguntarle
    // directo a la red (esp_netif) antes de que arranque el WiFi: eso cuelga y reinicia la placa.
    static std::string WifiIp() {
        auto& wifi = WifiManager::GetInstance();
        if (!wifi.IsInitialized() || !wifi.IsConnected()) {
            return "";
        }
        return wifi.GetIpAddress();
    }

    // ---------- reloj de un segundo: hora, alarmas, vuelta a la carita, red ----------
    void OnTick() {
        if (updating_) {
            return;
        }
        time_t now = time(nullptr);
        if (TimeIsSet()) {
            auto due = alarms_.TakeDue(now);
            if (!due.empty()) {
                Application::GetInstance().Schedule([this]() { StartRinging(); });
            }
            CheckNightSchedule();
        }
        RefreshPages();
        // Sin tocar nada un rato (45 s por defecto), vuelve a la carita
        int face_secs = face_secs_;
        if (face_secs > 0 && display_->page() != kPageFace &&
            esp_timer_get_time() - last_input_us_ > face_secs * 1000000LL) {
            display_->ShowPage(kPageFace);
        }
        if (!network_ready_) {
            if (!WifiIp().empty()) {
                network_ready_ = true;
                Application::GetInstance().Schedule([this]() { OnNetworkReady(); });
            }
        }
    }

    // Modo noche con horario (opcional): se duerme a la hora "desde" y se despierta a la "hasta"
    void CheckNightSchedule() {
        if (!night_auto_) {
            return;
        }
        auto local = LocalNow();
        int minute = local.tm_hour * 60 + local.tm_min;
        if (minute == last_auto_minute_) {
            return;
        }
        last_auto_minute_ = minute;
        auto& app = Application::GetInstance();
        if (minute == night_from_ && !night_) {
            app.Schedule([this, &app]() {
                if (!night_ && !ringing_ && app.GetDeviceState() == kDeviceStateIdle) EnterNight();
            });
        } else if (minute == night_to_ && night_) {
            app.Schedule([this]() {
                if (night_) ExitNight();
            });
        }
    }

    void RefreshPages() {
        if (TimeIsSet()) {
            auto local = LocalNow();
            int minute = local.tm_hour * 60 + local.tm_min;
            if (minute != last_clock_minute_ || display_->page() == kPageClock) {
                last_clock_minute_ = minute;
                display_->UpdateClock(local);
            }
        }
        if (display_->page() == kPageAlarms) {
            BuddyAlarm next;
            if (alarms_.Next(next)) {
                display_->UpdateAlarms(next.when, alarms_.Count(), time(nullptr), BUDDY_UTC_OFFSET_SECONDS);
            } else {
                display_->UpdateAlarms(0, 0, time(nullptr), BUDDY_UTC_OFFSET_SECONDS);
            }
        }
    }

    void OnNetworkReady() {
        ESP_LOGI(TAG, "Red lista (%s): arranco el clima y la página web", WifiIp().c_str());
        weather_.Start();
        weather_.RequestUpdate();
        if (web_ == nullptr) {
            web_ = new BuddyWeb(MakeWebApi());
        }
        web_->Start();
    }

    // ---------- estados de XiaoZhi ----------
public:
    void OnStateChanged() {
        auto& app = Application::GetInstance();
        auto state = app.GetDeviceState();
        if (state == kDeviceStateConnecting) {
            display_->SetHoldPage(false);  // charla nueva: vuelve la carita
        }
        display_->OnDeviceState(state);
        if (state != kDeviceStateIdle) {
            TouchInput();
        }
        if (state == kDeviceStateSpeaking) {
            if (ringing_) ringing_spoke_ = true;
            if (night_pending_) night_spoke_ = true;
            if (requested_page_ >= 0) page_spoke_ = true;
        }
        if (state != kDeviceStateListening) {
            closing_ = false;
        }
        if (state == kDeviceStateListening &&
            (close_on_listen_ || (night_pending_ && night_spoke_) ||
             (ringing_ && (ringing_spoke_ || ring_invoke_pending_)) ||
             (requested_page_ >= 0 && page_spoke_ && !keep_listening_))) {
            // Después de despedirse (modo noche), de avisar la alarma o de contestar un pedido de
            // pantalla, no seguir escuchando: así termina la charla y se ve lo pedido. Si suena una
            // alarma en medio de una charla, también se corta.
            app.Schedule([this]() { EndConversation(); });
        }
        if (state == kDeviceStateIdle) {
            close_on_listen_ = false;
        }
        if (state == kDeviceStateIdle && !night_pending_) {
            int page = requested_page_.exchange(-1);
            if (page >= 0 && page < kPageCount) {
                ShowPageFromVoice(static_cast<BuddyPage>(page));
            }
        }
        if (state == kDeviceStateIdle) {
            if (night_pending_) {
                app.Schedule([this]() { EnterNight(); });
            } else if (night_ || muted_) {
                // XiaoZhi vuelve a prender la palabra de activación al quedar en reposo
                app.Schedule([&app]() { app.GetAudioService().EnableWakeWordDetection(false); });
            }
        }
    }

private:
    // Termina la charla cerrando el canal de audio. Con solo "dejar de escuchar", el servidor
    // igual procesa lo último que oyó (a veces entiende un "gracias" que nadie dijo y contesta
    // "de nada"). Corre en la tarea principal.
    void EndConversation() {
        auto& app = Application::GetInstance();
        auto st = app.GetDeviceState();
        if (closing_ || st != kDeviceStateListening) {
            return;
        }
        closing_ = true;
        app.ToggleChatState();  // escuchando: cierra el canal y queda en reposo
    }

    void ShowPageFromVoice(BuddyPage page) {
        TouchInput();
        display_->ShowPage(page);
        if (page == kPageWeather) {
            display_->UpdateWeather(weather_.Get());
        }
        RefreshPages();
    }

    // Lo que dijo el usuario. Si Valis no usa sus herramientas, igual se entiende el pedido.
    void OnUserText(const std::string& text) {
        std::string t;
        t.reserve(text.size());
        for (unsigned char c : text) {
            t += static_cast<char>(tolower(c));
        }
        auto has = [&t](const char* word) { return t.find(word) != std::string::npos; };
        if (has("modo noche") || has("a dormir")) {
            ESP_LOGI(TAG, "Pedido de modo noche: \"%s\"", text.c_str());
            if (!night_pending_) {
                night_spoke_ = Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking;
                night_pending_ = true;
            }
            return;
        }
        // Pedidos y preguntas sobre la hora, el clima o las alarmas: se pasa ya a esa pantalla y
        // Valis contesta de fondo ("voz en off"). Al terminar de contestar se deja de escuchar.
        auto word = [&t](const char* w) {
            // la palabra sola: "hora" sí, "ahora" u "horario" no
            size_t len = strlen(w);
            for (size_t pos = t.find(w); pos != std::string::npos; pos = t.find(w, pos + 1)) {
                bool start_ok = pos == 0 || !(isalpha((unsigned char)t[pos - 1]) || (unsigned char)t[pos - 1] >= 0x80);
                size_t e = pos + len;
                bool end_ok = e >= t.size() || !(isalpha((unsigned char)t[e]) || (unsigned char)t[e] >= 0x80);
                if (start_ok && end_ok) return true;
            }
            return false;
        };
        bool show = has("mostr") || has("pantalla") || has("pas\xc3\xa1 a") || has("pasa a") ||
                    has("and\xc3\xa1 a") || has("anda a") || has("volv\xc3\xa9 a") || has("volve a");
        int page = -1;
        if (word("hora") || word("reloj") || word("fecha")) {
            page = kPageClock;
        } else if (word("clima") || word("temperatura") || word("llueve") || word("llover") ||
                   word("lluvia") || word("pron\xc3\xb3stico") || word("pronostico")) {
            page = kPageWeather;
        } else if (has("alarma") || has("temporizador") || has("avisam") || has("av\xc3\xadsam") ||
                   has("despertame") || has("despi\xc3\xa9rtame") || has("recordame") ||
                   has("record\xc3\xa1me")) {
            page = kPageAlarms;
        } else if (show && (word("carita") || word("cara"))) {
            page = kPageFace;
        }
        if (page < 0 || (!show && !question_pages_)) {
            return;
        }
        ESP_LOGI(TAG, "Pantalla %d por lo que dijo: \"%s\"", page, text.c_str());
        if (requested_page_ != page) {
            page_spoke_ = Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking;
            requested_page_ = page;
        }
        Application::GetInstance().Schedule([this, page]() { ShowPageNow(static_cast<BuddyPage>(page)); });
    }

    // Pantalla pedida desde una herramienta de Valis: en reposo se muestra ya; en charla, se
    // muestra ya con voz en off y la charla se cierra cuando Valis termina de contestar.
    void RequestPage(BuddyPage page) {
        auto& app = Application::GetInstance();
        auto st = app.GetDeviceState();
        if (st != kDeviceStateIdle && requested_page_ != page) {
            page_spoke_ = st == kDeviceStateSpeaking;
            requested_page_ = page;
        }
        app.Schedule([this, page]() {
            if (Application::GetInstance().GetDeviceState() == kDeviceStateIdle) {
                ShowPageFromVoice(page);
            } else {
                ShowPageNow(page);
            }
        });
    }

    // Cambia ya de pantalla, aunque la charla siga (Valis habla de fondo)
    void ShowPageNow(BuddyPage page) {
        display_->SetHoldPage(page != kPageFace);
        ShowPageFromVoice(page);
    }

    // ---------- micrófono silenciado ----------
    void SetMuted(bool muted) {
        muted_ = muted;
        auto& app = Application::GetInstance();
        display_->SetMicMuted(muted);
        display_->ShowNotification(muted ? "Micrófono silenciado" : "Micrófono activado");
        if (muted) {
            if (app.GetDeviceState() == kDeviceStateListening) {
                app.StopListening();
            }
            app.GetAudioService().EnableWakeWordDetection(false);
        } else if (app.GetDeviceState() == kDeviceStateIdle && !night_) {
            app.GetAudioService().EnableWakeWordDetection(true);
        }
    }

    // ---------- modo noche ----------
    void EnterNight() {
        ESP_LOGI(TAG, "Modo noche");
        night_pending_ = false;
        night_ = true;
        display_->ShowPage(kPageFace);
        display_->SetNight(true);
        GetBacklight()->SetBrightness(static_cast<uint8_t>(night_brightness_.load()), false);
        auto& app = Application::GetInstance();
        if (app.GetDeviceState() == kDeviceStateIdle) {
            app.GetAudioService().EnableWakeWordDetection(false);
        }
    }

    void ExitNight() {
        night_ = false;
        night_pending_ = false;
        display_->SetNight(false);
        GetBacklight()->RestoreBrightness();
        auto& app = Application::GetInstance();
        if (app.GetDeviceState() == kDeviceStateIdle && !muted_) {
            app.GetAudioService().EnableWakeWordDetection(true);
        }
    }

    // ---------- alarma sonando ----------
    void StartRinging() {
        if (ringing_) {
            return;
        }
        ringing_ = true;
        ringing_spoke_ = false;
        ringing_since_us_ = esp_timer_get_time();
        display_->SetRinging(true);
        if (night_) {
            GetBacklight()->RestoreBrightness();
        }
        auto& app = Application::GetInstance();
        // Si hay una charla en curso, se corta para que se oigan las campanitas.
        // (El aviso hablado de Valis se sacó: el servidor no contesta a un pedido sin voz.)
        ring_invoke_pending_ = false;
        last_chime_us_ = 0;
        auto st = app.GetDeviceState();
        if (st == kDeviceStateSpeaking) {
            close_on_listen_ = true;
            app.AbortSpeaking(kAbortReasonNone);
        } else if (st == kDeviceStateListening) {
            EndConversation();
        }
        esp_timer_start_periodic(chime_timer_, 500 * 1000);
    }

    void OnChimeTimer() {
        if (!ringing_) {
            return;
        }
        auto& app = Application::GetInstance();
        int64_t now = esp_timer_get_time();
        // Si nadie la apaga, deja de sonar a los 10 minutos
        if (now - ringing_since_us_ > 10LL * 60 * 1000 * 1000) {
            app.Schedule([this]() { StopRinging(); });
            return;
        }
        auto state = app.GetDeviceState();
        if (state == kDeviceStateListening) {
            app.Schedule([this]() { EndConversation(); });
            return;
        }
        if (state == kDeviceStateSpeaking || state == kDeviceStateConnecting) {
            return;
        }
        // Una campanita cada 3 s (dura casi 2 s), hasta que aprieten la perilla
        if (!chime_pending_ && now - last_chime_us_ >= 3LL * 1000 * 1000) {
            chime_pending_ = true;
            last_chime_us_ = now;
            // El sonido se manda desde la tarea principal de XiaoZhi, como todos sus sonidos
            app.Schedule([this, &app]() {
                if (ringing_) {
                    app.PlaySound(std::string_view(reinterpret_cast<const char*>(buddy_campanitas_ogg),
                                                   buddy_campanitas_ogg_len));
                }
                chime_pending_ = false;
            });
        }
    }

    void StopRinging() {
        ringing_ = false;
        ring_invoke_pending_ = false;
        // Apagar también la voz o la escucha que haya abierto el aviso
        auto& app = Application::GetInstance();
        auto st = app.GetDeviceState();
        if (st == kDeviceStateSpeaking) {
            app.AbortSpeaking(kAbortReasonNone);
            close_on_listen_ = true;  // al volver a escuchar, se cierra
        } else if (st == kDeviceStateListening) {
            EndConversation();
        }
        esp_timer_stop(chime_timer_);
        display_->SetRinging(false);
        if (night_) {
            GetBacklight()->SetBrightness(static_cast<uint8_t>(night_brightness_.load()), false);
        }
        // Si quedan más alarmas que ya vencieron, sonarán en el próximo segundo
    }

    // ---------- herramientas que Valis puede usar al hablar ----------
    std::string AlarmsJson() {
        cJSON* list = cJSON_CreateArray();
        time_t now = time(nullptr);
        for (auto& a : alarms_.List()) {
            cJSON* item = cJSON_CreateObject();
            char hora[8];
            if (a.when != 0) {
                time_t local = a.when + BUDDY_UTC_OFFSET_SECONDS;
                struct tm tm_local;
                gmtime_r(&local, &tm_local);
                snprintf(hora, sizeof(hora), "%02d:%02d", tm_local.tm_hour, tm_local.tm_min);
            } else {
                snprintf(hora, sizeof(hora), "%02d:%02d", a.hour, a.minute);
            }
            if (a.days != 0) {
                cJSON_AddStringToObject(item, "repite", BuddyAlarms::DaysText(a.days).c_str());
            }
            cJSON_AddNumberToObject(item, "id", a.id);
            cJSON_AddBoolToObject(item, "temporizador", a.is_timer);
            cJSON_AddStringToObject(item, "hora", hora);
            cJSON_AddNumberToObject(item, "falta_seg",
                                    a.when == 0 ? -1.0 : (double)(a.when > now ? a.when - now : 0));
            cJSON_AddItemToArray(list, item);
        }
        char* text = cJSON_PrintUnformatted(list);
        std::string out = text ? text : "[]";
        cJSON_free(text);
        cJSON_Delete(list);
        return out;
    }

    void InitializeTools() {
        auto& mcp = McpServer::GetInstance();

        mcp.AddTool("self.alarm.set_timer",
                    "Pone un temporizador que suena dentro de un tiempo (por ejemplo: 'avisame en 10 minutos'). "
                    "Cuando suene, el Buddy avisa a Nico y toca campanitas hasta que aprieten la perilla.",
                    PropertyList({Property("minutes", kPropertyTypeInteger, 0, 0, 1440),
                                  Property("seconds", kPropertyTypeInteger, 0, 0, 59)}),
                    [this](const PropertyList& p) -> ToolResult {
                        int total = p["minutes"].value<int>() * 60 + p["seconds"].value<int>();
                        if (!TimeIsSet()) return std::unexpected("El reloj todavía no está en hora");
                        int id = alarms_.AddTimer(total, "");
                        if (id == 0) return std::unexpected("No se pudo: el tiempo es cero o ya hay 10 alarmas");
                        RequestPage(kPageAlarms);
                        return "Temporizador puesto (id " + std::to_string(id) + ")";
                    });

        mcp.AddTool("self.alarm.set_alarm",
                    "Pone una alarma a una hora del día, en hora de Argentina (por ejemplo: 'despertame a las 7:30'). "
                    "Por defecto suena una sola vez (hoy si esa hora no pasó, si no mañana). Con 'repetir' "
                    "puede sonar 'todos los dias', 'lunes a viernes' o 'fines de semana'.",
                    PropertyList({Property("hour", kPropertyTypeInteger, 0, 23),
                                  Property("minute", kPropertyTypeInteger, 0, 0, 59),
                                  Property("repetir", kPropertyTypeString, std::string("nunca"))}),
                    [this](const PropertyList& p) -> ToolResult {
                        if (!TimeIsSet()) return std::unexpected("El reloj todavía no está en hora");
                        std::string rep = p["repetir"].value<std::string>();
                        uint8_t days = 0;
                        if (rep.find("todos") != std::string::npos) days = BuddyAlarms::kEveryDay;
                        else if (rep.find("lunes") != std::string::npos) days = BuddyAlarms::kWeekdays;
                        else if (rep.find("fin") != std::string::npos) days = BuddyAlarms::kWeekend;
                        int id = alarms_.AddAt(p["hour"].value<int>(), p["minute"].value<int>(), days, "");
                        if (id == 0) return std::unexpected("No se pudo: ya hay 10 alarmas");
                        RequestPage(kPageAlarms);
                        return "Alarma puesta (id " + std::to_string(id) + ")";
                    });

        mcp.AddTool("self.alarm.list",
                    "Lista las alarmas y temporizadores activos, con su hora (Argentina) y los segundos que faltan.",
                    PropertyList(), [this](const PropertyList&) -> ToolResult {
                        RequestPage(kPageAlarms);
                        return AlarmsJson();
                    });

        mcp.AddTool("self.alarm.cancel",
                    "Cancela una alarma o temporizador por su id (ver self.alarm.list). Con id 0 cancela todos.",
                    PropertyList({Property("id", kPropertyTypeInteger, 0, 1000000)}),
                    [this](const PropertyList& p) -> ToolResult {
                        int id = p["id"].value<int>();
                        if (id == 0) {
                            alarms_.Clear();
                            return std::string("Todas las alarmas canceladas");
                        }
                        if (!alarms_.Remove(id)) return std::unexpected("No hay una alarma con ese id");
                        return std::string("Alarma cancelada");
                    });

        mcp.AddTool("self.weather.get",
                    "Clima actual y del día en la ciudad configurada en el Buddy (por defecto Buenos Aires): "
                    "temperatura, descripción, máxima y mínima.",
                    PropertyList(), [this](const PropertyList&) -> ToolResult {
                        auto w = weather_.Get();
                        if (!w.valid) return std::unexpected("Todavía no hay datos del clima");
                        char buf[200];
                        snprintf(buf, sizeof(buf),
                                 "{\"ciudad\":\"%s\",\"temperatura\":%.0f,\"estado\":\"%s\",\"maxima\":%.0f,\"minima\":%.0f}",
                                 w.city.c_str(), w.temperature, BuddyWeather::Describe(w.code, w.is_day),
                                 w.temp_max, w.temp_min);
                        return std::string(buf);
                    });

        mcp.AddTool("self.screen.show",
                    "Muestra al momento una pantalla del Buddy: 'carita', 'reloj', 'clima' o 'alarmas'. "
                    "Mientras se ve, tu voz se escucha de fondo. Usala si piden ver una pantalla o "
                    "preguntan la hora, el clima o por las alarmas, y contestá corto.",
                    PropertyList({Property("pantalla", kPropertyTypeString)}),
                    [this](const PropertyList& p) -> ToolResult {
                        std::string name = p["pantalla"].value<std::string>();
                        int page = -1;
                        if (name == "carita") page = kPageFace;
                        if (name == "reloj") page = kPageClock;
                        if (name == "clima") page = kPageWeather;
                        if (name == "alarmas") page = kPageAlarms;
                        if (page < 0) return std::unexpected("Pantallas: carita, reloj, clima o alarmas");
                        RequestPage(static_cast<BuddyPage>(page));
                        return std::string("Listo, ya se ve en la pantalla");
                    });

        mcp.AddTool("self.night_mode.enable",
                    "Pone al Buddy en modo noche cuando lo piden ('modo noche', 'a dormir'): baja el brillo, "
                    "Valis se duerme y deja de escuchar la palabra de activación. Despedite brevemente: "
                    "después de tu respuesta se duerme. Solo se despierta apretando la perilla.",
                    PropertyList(), [this](const PropertyList&) -> ToolResult {
                        // Si Valis ya está hablando cuando pide el modo noche, esa respuesta cuenta
                        if (!night_pending_) {
                            night_spoke_ =
                                Application::GetInstance().GetDeviceState() == kDeviceStateSpeaking;
                            night_pending_ = true;
                        }
                        return std::string("Modo noche activado cuando termines de hablar");
                    });
    }

    static std::string MinutesText(int minutes) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%02d:%02d", (minutes / 60) % 24, minutes % 60);
        return buf;
    }

    static int ParseMinutes(cJSON* item, int fallback) {
        int h = 0, m = 0;
        if (cJSON_IsString(item) && sscanf(item->valuestring, "%d:%d", &h, &m) == 2 && h >= 0 &&
            h < 24 && m >= 0 && m < 60) {
            return h * 60 + m;
        }
        return fallback;
    }

    void LoadOptions() {
        Settings settings("buddy", false);
        face_secs_ = settings.GetInt("face_secs", 45);
        night_brightness_ = settings.GetInt("night_bri", 4);
        night_auto_ = settings.GetBool("night_auto", false);
        night_from_ = settings.GetInt("night_from", 23 * 60);
        night_to_ = settings.GetInt("night_to", 7 * 60);
        question_pages_ = settings.GetBool("q_pages", true);
        keep_listening_ = settings.GetBool("keep_listen", false);
    }

    void SetOptions(cJSON* o) {
        Settings settings("buddy", true);
        cJSON* item;
        if (cJSON_IsNumber(item = cJSON_GetObjectItem(o, "carita_seg"))) {
            face_secs_ = std::max(0, std::min(600, item->valueint));
            settings.SetInt("face_secs", face_secs_);
        }
        if (cJSON_IsNumber(item = cJSON_GetObjectItem(o, "noche_brillo"))) {
            night_brightness_ = std::max(1, std::min(40, item->valueint));
            settings.SetInt("night_bri", night_brightness_);
            if (night_) {
                Application::GetInstance().Schedule([this]() {
                    if (night_ && !ringing_) {
                        GetBacklight()->SetBrightness(static_cast<uint8_t>(night_brightness_.load()), false);
                    }
                });
            }
        }
        if (cJSON_IsBool(item = cJSON_GetObjectItem(o, "noche_auto"))) {
            night_auto_ = cJSON_IsTrue(item);
            settings.SetBool("night_auto", night_auto_);
        }
        if ((item = cJSON_GetObjectItem(o, "noche_desde")) != nullptr) {
            night_from_ = ParseMinutes(item, night_from_);
            settings.SetInt("night_from", night_from_);
        }
        if ((item = cJSON_GetObjectItem(o, "noche_hasta")) != nullptr) {
            night_to_ = ParseMinutes(item, night_to_);
            settings.SetInt("night_to", night_to_);
        }
        if (cJSON_IsBool(item = cJSON_GetObjectItem(o, "preguntas_pantalla"))) {
            question_pages_ = cJSON_IsTrue(item);
            settings.SetBool("q_pages", question_pages_);
        }
        if (cJSON_IsBool(item = cJSON_GetObjectItem(o, "seguir_escuchando"))) {
            keep_listening_ = cJSON_IsTrue(item);
            settings.SetBool("keep_listen", keep_listening_);
        }
    }

    // Espacio de la memoria flash (se calcula una vez: solo cambia al actualizar, y ahí se reinicia)
    struct FlashInfo {
        bool ready = false;
        uint32_t flash_total = 0;
        uint32_t app_part = 0, app_used = 0;
        uint32_t assets_part = 0, assets_used = 0;
    };
    FlashInfo flash_info_;
    std::mutex flash_info_mutex_;

    FlashInfo GetFlashInfo() {
        std::lock_guard<std::mutex> lock(flash_info_mutex_);
        if (flash_info_.ready) {
            return flash_info_;
        }
        FlashInfo f;
        esp_flash_get_size(nullptr, &f.flash_total);
        const esp_partition_t* app = esp_ota_get_running_partition();
        if (app != nullptr) {
            f.app_part = app->size;
            esp_partition_pos_t pos = {.offset = app->address, .size = app->size};
            esp_image_metadata_t meta = {};
            if (esp_image_get_metadata(&pos, &meta) == ESP_OK) {
                f.app_used = meta.image_len;
            }
        }
        const esp_partition_t* assets =
            esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "assets");
        if (assets != nullptr) {
            f.assets_part = assets->size;
            uint32_t header[3] = {};
            if (esp_partition_read(assets, 0, header, sizeof(header)) == ESP_OK &&
                header[2] != 0xFFFFFFFF && header[2] < assets->size) {
                f.assets_used = header[2] + 12;
            }
        }
        f.ready = true;
        flash_info_ = f;
        return f;
    }

    cJSON* MemoryJson() {
        cJSON* m = cJSON_CreateObject();
        auto f = GetFlashInfo();
        cJSON_AddNumberToObject(m, "flash_total", f.flash_total);
        cJSON_AddNumberToObject(m, "firmware_usado", f.app_used);
        cJSON_AddNumberToObject(m, "firmware_lugar", f.app_part);
        cJSON_AddNumberToObject(m, "caritas_usado", f.assets_used);
        cJSON_AddNumberToObject(m, "caritas_lugar", f.assets_part);
        nvs_stats_t nvs = {};
        if (nvs_get_stats(nullptr, &nvs) == ESP_OK) {
            cJSON_AddNumberToObject(m, "ajustes_usado", nvs.used_entries);
            cJSON_AddNumberToObject(m, "ajustes_lugar", nvs.total_entries);
        }
        cJSON_AddNumberToObject(m, "ram_libre", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        cJSON_AddNumberToObject(m, "ram_total", heap_caps_get_total_size(MALLOC_CAP_INTERNAL));
        cJSON_AddNumberToObject(m, "psram_libre", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        cJSON_AddNumberToObject(m, "psram_total", heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
        return m;
    }

    // Botones del control remoto (página /control)
    std::string Control(const std::string& action, cJSON* args) {
        auto& app = Application::GetInstance();
        if (updating_) {
            return "Hay una actualización en curso";
        }
        if (action == "escuchar") {
            if (muted_) return "El micrófono está silenciado";
            app.Schedule([this, &app]() {
                if (ringing_) {
                    StopRinging();
                    return;
                }
                if (night_) ExitNight();
                display_->SetHoldPage(false);
                display_->ShowPage(kPageFace);
                TouchInput();
                app.ToggleChatState();
            });
            return "Hablale a Valis";
        }
        if (action == "noche") {
            app.Schedule([this, &app]() {
                if (!night_ && !ringing_) {
                    auto st = app.GetDeviceState();
                    if (st == kDeviceStateIdle) {
                        EnterNight();
                    } else {
                        night_spoke_ = true;
                        night_pending_ = true;
                        if (st == kDeviceStateSpeaking) app.AbortSpeaking(kAbortReasonNone);
                        EndConversation();
                    }
                }
            });
            return "Modo noche";
        }
        if (action == "despertar") {
            app.Schedule([this]() {
                if (night_) ExitNight();
            });
            return "Despierto";
        }
        if (action == "apagar_alarma") {
            app.Schedule([this]() {
                if (ringing_) StopRinging();
            });
            return "Alarma apagada";
        }
        if (action == "pantalla") {
            cJSON* name = cJSON_GetObjectItem(args, "pantalla");
            int page = -1;
            if (cJSON_IsString(name)) {
                std::string n = name->valuestring;
                if (n == "carita") page = kPageFace;
                if (n == "reloj") page = kPageClock;
                if (n == "clima") page = kPageWeather;
                if (n == "alarmas") page = kPageAlarms;
            }
            if (page < 0) return "Pantalla desconocida";
            app.Schedule([this, &app, page]() {
                if (app.GetDeviceState() == kDeviceStateIdle && !night_ && !ringing_) {
                    ShowPageFromVoice(static_cast<BuddyPage>(page));
                }
            });
            return "Listo";
        }
        return "No conozco ese botón";
    }

    std::string StatusJson() {
        cJSON* root = cJSON_CreateObject();
        cJSON_AddStringToObject(root, "ciudad", weather_.GetCity().c_str());
        {
            Settings settings("display", false);
            cJSON_AddNumberToObject(root, "brillo", settings.GetInt("brightness", 75));
        }
        cJSON_AddNumberToObject(root, "volumen", GetAudioCodec()->output_volume());
        cJSON_AddBoolToObject(root, "silenciado", muted_);
        cJSON_AddBoolToObject(root, "noche", night_);
        cJSON_AddBoolToObject(root, "sonando", ringing_);
        {
            auto st = Application::GetInstance().GetDeviceState();
            const char* text = "en espera";
            if (st == kDeviceStateListening) text = "escuchando";
            else if (st == kDeviceStateSpeaking) text = "hablando";
            else if (st == kDeviceStateConnecting) text = "conectando";
            else if (st == kDeviceStateStarting || st == kDeviceStateActivating) text = "arrancando";
            cJSON_AddStringToObject(root, "estado_valis", text);
        }
        cJSON_AddItemToObject(root, "alarmas", cJSON_Parse(AlarmsJson().c_str()));

        cJSON* o = cJSON_CreateObject();
        cJSON_AddNumberToObject(o, "carita_seg", face_secs_);
        cJSON_AddNumberToObject(o, "noche_brillo", night_brightness_);
        cJSON_AddBoolToObject(o, "noche_auto", night_auto_);
        cJSON_AddStringToObject(o, "noche_desde", MinutesText(night_from_).c_str());
        cJSON_AddStringToObject(o, "noche_hasta", MinutesText(night_to_).c_str());
        cJSON_AddBoolToObject(o, "preguntas_pantalla", question_pages_);
        cJSON_AddBoolToObject(o, "seguir_escuchando", keep_listening_);
        cJSON_AddItemToObject(root, "opciones", o);

        cJSON* e = cJSON_CreateObject();
        const esp_app_desc_t* desc = esp_app_get_description();
        cJSON_AddStringToObject(e, "version", desc->version);
        std::string built = std::string(desc->date) + " " + desc->time;
        cJSON_AddStringToObject(e, "compilado", built.c_str());
        std::string ip = WifiIp();
        cJSON_AddStringToObject(e, "ip", ip.c_str());
        cJSON_AddNumberToObject(e, "wifi", WifiManager::GetInstance().GetRssi());
        cJSON_AddNumberToObject(e, "encendido_seg", (double)(esp_timer_get_time() / 1000000));
        cJSON_AddNumberToObject(e, "memoria_kb", (double)(esp_get_free_heap_size() / 1024));
        cJSON_AddItemToObject(e, "memoria", MemoryJson());
        cJSON_AddItemToObject(root, "estado", e);

        char* text = cJSON_PrintUnformatted(root);
        std::string out = text ? text : "{}";
        cJSON_free(text);
        cJSON_Delete(root);
        return out;
    }

    BuddyWebApi MakeWebApi() {
        BuddyWebApi api;
        auto& app = Application::GetInstance();
        api.status_json = [this]() { return StatusJson(); };
        api.set_city = [this](const std::string& city, std::string& error) {
            return weather_.SetCity(city, error);
        };
        api.set_brightness = [this, &app](int brightness) {
            app.Schedule([this, brightness]() {
                GetBacklight()->SetBrightness(static_cast<uint8_t>(brightness), true);
                if (night_ && !ringing_) {
                    GetBacklight()->SetBrightness(static_cast<uint8_t>(night_brightness_.load()), false);
                }
            });
        };
        api.set_volume = [this, &app](int volume) {
            app.Schedule([this, volume]() { GetAudioCodec()->SetOutputVolume(volume); });
        };
        api.set_muted = [this, &app](bool muted) {
            app.Schedule([this, muted]() {
                if (muted_ != muted) SetMuted(muted);
            });
        };
        api.test_alarm = [this, &app]() { app.Schedule([this]() { StartRinging(); }); };
        api.add_timer = [this](int minutes) { return TimeIsSet() && alarms_.AddTimer(minutes * 60, "") != 0; };
        api.add_alarm = [this](int hour, int minute, int days) {
            return TimeIsSet() && alarms_.AddAt(hour, minute, static_cast<uint8_t>(days), "") != 0;
        };
        api.delete_alarm = [this](int id) { return alarms_.Remove(id); };
        api.set_options = [this](cJSON* options) { SetOptions(options); };
        api.control = [this](const std::string& action, cJSON* args) { return Control(action, args); };
        api.update_begin = [this, &app](const char* text) {
            // Que nada lea las caritas ni la palabra mientras se reescriben
            updating_ = true;
            if (ringing_) {
                app.Schedule([this]() { StopRinging(); });
            }
            display_->SetUpdating(true, text);
            app.Schedule([&app]() {
                auto st = app.GetDeviceState();
                if (st == kDeviceStateSpeaking) app.AbortSpeaking(kAbortReasonNone);
                if (st == kDeviceStateListening) app.StopListening();
                app.GetAudioService().EnableWakeWordDetection(false);
            });
            vTaskDelay(pdMS_TO_TICKS(500));
        };
        api.update_progress = [this](const char* text) { display_->SetUpdating(true, text); };
        api.update_end = [this, &app](bool restart) {
            if (restart) {
                display_->SetUpdating(true, "Reiniciando...");
                xTaskCreate(
                    [](void*) {
                        vTaskDelay(pdMS_TO_TICKS(1500));
                        esp_restart();
                    },
                    "buddy_restart", 2048, nullptr, 5, nullptr);
                return;
            }
            updating_ = false;
            display_->SetUpdating(false, "");
            app.Schedule([this, &app]() {
                if (app.GetDeviceState() == kDeviceStateIdle && !night_ && !muted_) {
                    app.GetAudioService().EnableWakeWordDetection(true);
                }
            });
        };
        return api;
    }

public:
    IaBuddyBoard() : boot_button_(BOOT_BUTTON_GPIO), state_hook_(this) {
        LoadOptions();
        alarms_.Load();
        InitializeSpi();
        InitializeDisplay();
        display_->SetUserTextCallback([this](const std::string& text) { OnUserText(text); });
        InitializeInputs();
        InitializeTools();
        InitializeTimers();
        weather_.OnUpdated([this]() { display_->UpdateWeather(weather_.Get()); });
        GetBacklight()->RestoreBrightness();
        TouchInput();
    }

    virtual Led* GetLed() override { return &state_hook_; }

    // Si se corta el WiFi, apagar la página web: si XiaoZhi entra al modo de configuración del
    // WiFi, su portal necesita el puerto 80. Al volver a tener IP, el reloj la arranca de nuevo.
    virtual void SetNetworkEventCallback(NetworkEventCallback callback) override {
        WifiBoard::SetNetworkEventCallback([this, callback](NetworkEvent event, const std::string& data) {
            if (event == NetworkEvent::Disconnected || event == NetworkEvent::WifiConfigModeEnter) {
                network_ready_ = false;
                if (web_ != nullptr) {
                    web_->Stop();
                }
            }
            if (callback) {
                callback(event, data);
            }
        });
    }

    virtual AudioCodec* GetAudioCodec() override {
        static NoAudioCodecSimplex audio_codec(AUDIO_INPUT_SAMPLE_RATE, AUDIO_OUTPUT_SAMPLE_RATE,
                                               AUDIO_I2S_SPK_GPIO_BCLK, AUDIO_I2S_SPK_GPIO_LRCK,
                                               AUDIO_I2S_SPK_GPIO_DOUT, AUDIO_I2S_MIC_GPIO_SCK,
                                               AUDIO_I2S_MIC_GPIO_WS, AUDIO_I2S_MIC_GPIO_DIN);
        return &audio_codec;
    }

    virtual Display* GetDisplay() override { return display_; }

    virtual Backlight* GetBacklight() override {
        static PwmBacklight backlight(DISPLAY_BACKLIGHT_PIN, DISPLAY_BACKLIGHT_OUTPUT_INVERT);
        return &backlight;
    }
};

void BuddyStateHook::OnStateChanged() { board_->OnStateChanged(); }

DECLARE_BOARD(IaBuddyBoard);

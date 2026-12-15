// ============================================================================
// Display.cpp — Mise en service de l'écran rond
// ============================================================================
// Dans l'ordre :
//   1. remise à zéro de la puce de l'écran (par l'extension de broches) ;
//   2. ouverture de la liaison QSPI ;
//   3. question « quelle dalle es-tu ? », pour choisir la bonne liste de réglages ;
//   4. envoi des réglages d'usine, allumage de l'affichage ;
//   5. démarrage de LVGL ;
//   6. rétroéclairage.
// ============================================================================
#include "Display.h"

#include "Board.h"
#include "PanelInitTables.h"

#include "driver/ledc.h"         // signal carré à largeur réglable : sert à doser le rétroéclairage
#include "driver/spi_master.h"   // la liaison SPI / QSPI
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st77916.h"     // le pilote de la puce ST77916 (composant externe)
#include "esp_log.h"
#include "esp_timer.h"            // l'horloge interne : le temps depuis le démarrage
#include "esp_lvgl_port.h"       // le lien entre LVGL et l'écran (composant externe)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace rond::board {

    namespace {
        const char* TAG = "ecran";

        // La puce a plusieurs contrôleurs SPI ; le numéro 2 est libre pour l'écran.
        constexpr spi_host_device_t kSpiHost = SPI2_HOST;

        // LVGL dessine l'image par bandes, dans un tampon, puis les envoie à l'écran.
        // Une bande de 40 lignes : 360 × 40 points × 2 octets = 28,8 Ko de mémoire.
        constexpr int kBufferLines = 40;

        // Si l'image apparaît en miroir (texte à l'envers), passer cette valeur à true.
        constexpr bool kMirrorX = false;

        // Le rétroéclairage est dosé en l'allumant et l'éteignant 5000 fois par
        // seconde : l'œil ne voit que la moyenne. La part du temps « allumé » se
        // règle sur 10 bits, donc de 0 à 1023.
        constexpr ledc_mode_t kBacklightMode = LEDC_LOW_SPEED_MODE;
        constexpr ledc_channel_t kBacklightChannel = LEDC_CHANNEL_0;
        constexpr int kBacklightMaxDuty = 1023;

        // Le format d'un message vers la puce en QSPI : un octet d'opération, puis la
        // commande sur les 16 bits du milieu. 0x0B = « je veux lire ».
        constexpr int kReadOperation = 0x0B;
        constexpr int kReadIdCommand = 0x04;   // « qui es-tu ? » : la puce répond par 4 octets

        // Ouvre la liaison avec la puce, à la vitesse donnée (en hertz).
        esp_lcd_panel_io_handle_t OpenLink(uint32_t speedHz)
        {
            esp_lcd_panel_io_spi_config_t config = {};
            config.cs_gpio_num = static_cast<gpio_num_t>(kLcdChipSelect);
            config.dc_gpio_num = static_cast<gpio_num_t>(-1);   // pas de fil « donnée ou commande » en QSPI
            config.spi_mode = 0;
            config.pclk_hz = speedHz;
            config.trans_queue_depth = 10;   // nombre d'envois qui peuvent attendre leur tour
            config.lcd_cmd_bits = 32;        // une commande = 4 octets (opération, adresse)
            config.lcd_param_bits = 8;
            config.flags.quad_mode = 1;      // les images partent sur les quatre fils à la fois

            esp_lcd_panel_io_handle_t io = nullptr;
            // Le « bus » est désigné par le numéro du contrôleur SPI, d'où ce cast
            // imposé par ESP-IDF.
            const esp_err_t error = esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(kSpiHost), &config, &io);
            if (error != ESP_OK)
            {
                ESP_LOGE(TAG, "Liaison avec l'ecran : %s", esp_err_to_name(error));
                return nullptr;
            }

            return io;
        }
    }

    bool Display::Init()
    {
        if (ready_)
        {
            return true;
        }

        if (!expander_.Init())
        {
            return false;
        }

        // Remise à zéro de la puce de l'écran : broche basse un court instant, puis
        // haute, puis on lui laisse le temps de redémarrer.
        expander_.Set(kExioLcdReset, false);
        vTaskDelay(pdMS_TO_TICKS(10));
        expander_.Set(kExioLcdReset, true);
        vTaskDelay(pdMS_TO_TICKS(50));

        if (!StartPanel() || !StartLvgl())
        {
            return false;
        }

        // Le rétroéclairage en dernier : on ne montre pas l'écran avant que LVGL
        // ait dessiné sa première image (sinon on verrait des points au hasard).
        vTaskDelay(pdMS_TO_TICKS(150));
        StartBacklight();
        SetBrightness(80);

        ready_ = true;
        ESP_LOGI(TAG, "Ecran pret");
        return true;
    }

    bool Display::StartPanel()
    {
        // --- La liaison : une horloge et quatre fils de données ------------------
        spi_bus_config_t bus = {};
        bus.sclk_io_num = kLcdClock;
        bus.data0_io_num = kLcdData0;
        bus.data1_io_num = kLcdData1;
        bus.data2_io_num = kLcdData2;
        bus.data3_io_num = kLcdData3;
        bus.max_transfer_sz = kLcdWidth * kBufferLines * 2;   // le plus gros envoi : une bande entière

        esp_err_t error = spi_bus_initialize(kSpiHost, &bus, SPI_DMA_CH_AUTO);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Bus de l'ecran : %s", esp_err_to_name(error));
            return false;
        }

        // --- « Quelle dalle es-tu ? » ---------------------------------------------
        // La question se pose lentement (3 MHz) : la lecture est moins tolérante que
        // l'écriture. On referme ensuite cette liaison pour en ouvrir une rapide.
        uint8_t id[4] = {};
        esp_lcd_panel_io_handle_t slow = OpenLink(3 * 1000 * 1000);
        if (slow == nullptr)
        {
            return false;
        }

        const int question = (kReadOperation << 24) | (kReadIdCommand << 8);
        error = esp_lcd_panel_io_rx_param(slow, question, id, sizeof(id));
        esp_lcd_panel_io_del(slow);
        ESP_LOGI(TAG, "Identite de la dalle : %02x %02x %02x %02x%s", id[0], id[1], id[2], id[3],
                 error == ESP_OK ? "" : " (lecture en echec)");

        // Waveshare a monté deux dalles selon les séries ; la réponse les distingue.
        const bool recent = error == ESP_OK && id[0] == 0x00 && id[1] == 0x02 && id[2] == 0x7F && id[3] == 0x7F;
        ESP_LOGI(TAG, "Reglages de la dalle : %s", recent ? "series recentes" : "premieres series");

        // --- La liaison rapide, puis le pilote de la puce ---------------------------
        esp_lcd_panel_io_handle_t io = OpenLink(40 * 1000 * 1000);
        if (io == nullptr)
        {
            return false;
        }

        // "static" : le pilote garde un pointeur vers ces réglages ; ils doivent donc
        // exister encore après la fin de cette fonction.
        static st77916_vendor_config_t vendor = {};
        vendor.init_cmds = recent ? kPanelInitRecent : kPanelInitFirst;
        vendor.init_cmds_size = static_cast<uint16_t>(recent ? kPanelInitRecentCount : kPanelInitFirstCount);
        vendor.flags.use_qspi_interface = 1;

        esp_lcd_panel_dev_config_t config = {};
        config.reset_gpio_num = static_cast<gpio_num_t>(-1);   // la remise à zéro est déjà faite, par l'extension de broches
        config.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
        config.bits_per_pixel = 16;                            // 65 536 couleurs : 5 bits de rouge, 6 de vert, 5 de bleu
        config.vendor_config = &vendor;

        esp_lcd_panel_handle_t panel = nullptr;
        error = esp_lcd_new_panel_st77916(io, &config, &panel);
        if (error == ESP_OK)
        {
            error = esp_lcd_panel_reset(panel);
        }
        if (error == ESP_OK)
        {
            error = esp_lcd_panel_init(panel);   // c'est ici que partent les réglages d'usine
        }
        if (error == ESP_OK && kMirrorX)
        {
            error = esp_lcd_panel_mirror(panel, true, false);
        }
        if (error == ESP_OK)
        {
            error = esp_lcd_panel_disp_on_off(panel, true);
        }
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Mise en route de l'ecran : %s", esp_err_to_name(error));
            return false;
        }

        io_ = io;
        panel_ = panel;
        return true;
    }

    bool Display::StartLvgl()
    {
        // La tâche de LVGL : c'est elle qui redessine ce qui a changé, plusieurs
        // dizaines de fois par seconde.
        lvgl_port_cfg_t portConfig = ESP_LVGL_PORT_INIT_CONFIG();
        portConfig.task_stack = 8192;   // les codes QR et les polices demandent de la pile
        esp_err_t error = lvgl_port_init(&portConfig);
        if (error != ESP_OK)
        {
            ESP_LOGE(TAG, "Demarrage de LVGL : %s", esp_err_to_name(error));
            return false;
        }

        lvgl_port_display_cfg_t config = {};
        config.io_handle = static_cast<esp_lcd_panel_io_handle_t>(io_);
        config.panel_handle = static_cast<esp_lcd_panel_handle_t>(panel_);
        config.buffer_size = kLcdWidth * kBufferLines;   // en points
        config.double_buffer = false;
        config.hres = kLcdWidth;
        config.vres = kLcdHeight;
        config.color_format = LV_COLOR_FORMAT_RGB565;
        // Le tampon doit être dans une mémoire que le contrôleur SPI sait lire
        // directement (« DMA »), donc en mémoire interne.
        config.flags.buff_dma = true;
        // L'écran attend les deux octets de chaque point dans l'ordre inverse de
        // celui du processeur.
        config.flags.swap_bytes = true;

        if (lvgl_port_add_disp(&config) == nullptr)
        {
            ESP_LOGE(TAG, "LVGL n'a pas accepte l'ecran");
            return false;
        }

        return true;
    }

    bool Display::AttachTouch(Touch& touch)
    {
        if (!touch.Ready() || !Lock())
        {
            return false;
        }

        // Pour LVGL, le tactile est un « périphérique d'entrée » de type pointeur
        // (comme une souris). On lui donne une fonction ; il l'appelle régulièrement
        // pour savoir où est le doigt.
        // La fonction est une « lambda » sans capture (≈ une méthode statique
        // anonyme en C#) : c'est la seule forme qu'une bibliothèque C accepte. Elle
        // retrouve notre objet Display dans les « données utilisateur » du périphérique.
        lv_indev_t* input = lv_indev_create();
        lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
        touch_ = &touch;
        lv_indev_set_user_data(input, this);
        lv_indev_set_read_cb(input, [](lv_indev_t* indev, lv_indev_data_t* data) {
            auto* display = static_cast<Display*>(lv_indev_get_user_data(indev));
            static bool wasPressed = false;   // "static" : la valeur est gardée d'un appel au suivant
            static bool wakingUp = false;     // cet appui a rallumé l'écran : il ne sert à rien d'autre

            int x = 0;
            int y = 0;
            const bool pressed = display->touch_->Read(x, y);
            if (pressed)
            {
                display->lastTouchMs_.store(esp_timer_get_time() / 1000);
                wakingUp = wakingUp || display->asleep_.load();
                data->point.x = x;
                data->point.y = y;
                if (!wasPressed)
                {
                    ESP_LOGI(TAG, "Appui en (%d, %d)", x, y);   // une ligne par appui, pas par lecture
                }
            }

            // Doigt levé : LVGL garde la dernière position connue.
            data->state = pressed && !wakingUp ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
            wakingUp = wakingUp && pressed;   // jusqu'à ce que le doigt se lève
            wasPressed = pressed;
        });

        Unlock();
        return true;
    }

    void Display::StartBacklight()
    {
        // Le « minuteur » fixe la fréquence et la finesse du réglage…
        ledc_timer_config_t timer = {};
        timer.speed_mode = kBacklightMode;
        timer.duty_resolution = LEDC_TIMER_10_BIT;
        timer.timer_num = LEDC_TIMER_0;
        timer.freq_hz = 5000;
        timer.clk_cfg = LEDC_AUTO_CLK;
        ledc_timer_config(&timer);

        // …et le « canal » relie ce minuteur à la broche du rétroéclairage.
        ledc_channel_config_t channel = {};
        channel.gpio_num = kLcdBacklight;
        channel.speed_mode = kBacklightMode;
        channel.channel = kBacklightChannel;
        channel.timer_sel = LEDC_TIMER_0;
        channel.duty = 0;
        ledc_channel_config(&channel);

        // De quoi faire varier la lumière en douceur, sans occuper le processeur.
        ledc_fade_func_install(0);
    }

    void Display::SetBrightness(int percent)
    {
        if (asleep_.load())
        {
            return;   // écran éteint : la valeur sera donnée à Wake()
        }

        Fade(percent, 0);
    }

    void Display::Fade(int percent, int durationMs)
    {
        percent = percent < 0 ? 0 : (percent > 100 ? 100 : percent);
        const auto duty = static_cast<uint32_t>(kBacklightMaxDuty * percent / 100);

        ledc_fade_stop(kBacklightMode, kBacklightChannel);   // un fondu encore en cours est abandonné
        if (durationMs <= 0)
        {
            ledc_set_duty(kBacklightMode, kBacklightChannel, duty);
            ledc_update_duty(kBacklightMode, kBacklightChannel);
            return;
        }

        // Le circuit fait varier la lumière tout seul ; cette ligne n'attend pas la fin.
        ledc_set_fade_time_and_start(kBacklightMode, kBacklightChannel, duty, durationMs, LEDC_FADE_NO_WAIT);
    }

    void Display::Sleep()
    {
        asleep_.store(true);
        Fade(0, 900);
    }

    void Display::Wake(int percent)
    {
        asleep_.store(false);
        Fade(percent, 200);
    }

    bool Display::Lock()
    {
        // 0 = attendre le temps qu'il faut.
        return ready_ && lvgl_port_lock(0);
    }

    void Display::Unlock()
    {
        lvgl_port_unlock();
    }

} // namespace rond::board

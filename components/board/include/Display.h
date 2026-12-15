// ============================================================================
// Display.h — L'écran rond de la carte
// ============================================================================
// Met l'écran en service et le confie à LVGL, la bibliothèque qui dessine les
// textes, les formes et les codes QR.
//
// LVGL travaille dans sa propre tâche (≈ un thread d'interface en C#). Comme en
// WPF ou WinForms, on ne touche pas aux objets de l'écran depuis une autre tâche
// sans précaution : ici, on prend un VERROU avant, on le rend après.
//
//     if (display.Lock()) { ...appels lv_... ; display.Unlock(); }
// ============================================================================
#pragma once

#include <atomic>
#include <cstdint>

#include "IoExpander.h"
#include "Touch.h"

namespace rond::board {

    class Display
    {
    public:
        // Allume l'écran : remise à zéro, réglages d'usine de la dalle, démarrage de
        // LVGL, puis rétroéclairage. false si une étape échoue (détail dans les logs).
        bool Init();

        // Luminosité du rétroéclairage, de 0 (éteint) à 100.
        void SetBrightness(int percent);

        // Éteint l'écran en douceur, ou le rallume à la luminosité "percent". Écran
        // éteint, le premier appui n'est pas transmis à LVGL : il sert à rallumer, et
        // ne déclenche pas un bouton que l'on ne voyait pas.
        void Sleep();
        void Wake(int percent);

        // L'instant du dernier contact du doigt, en millisecondes depuis le démarrage.
        int64_t LastTouchMs() const { return lastTouchMs_.load(); }

        // Prend le verrou de LVGL (attend qu'il soit libre). À rendre avec Unlock.
        bool Lock();
        void Unlock();

        bool Ready() const { return ready_; }

        // L'extension de broches, ouverte par Init : le tactile en a besoin aussi.
        IoExpander& Expander() { return expander_; }

        // Confie le tactile à LVGL : ses boutons réagissent alors au doigt. LVGL
        // interroge la puce une trentaine de fois par seconde. "touch" doit vivre
        // aussi longtemps que l'écran.
        bool AttachTouch(Touch& touch);

    private:
        bool StartPanel();
        bool StartLvgl();
        void StartBacklight();
        void Fade(int percent, int durationMs);   // amène la lumière à "percent" ; 0 ms = tout de suite

        IoExpander expander_;
        Touch* touch_ = nullptr;  // la dalle tactile, une fois AttachTouch appelée
        void* io_ = nullptr;      // la liaison avec la puce de l'écran (esp_lcd_panel_io_handle_t)
        void* panel_ = nullptr;   // l'écran lui-même (esp_lcd_panel_handle_t)
        bool ready_ = false;

        // Écrits par une tâche et lus par une autre : d'où « atomic » (≈ Volatile en C#).
        std::atomic<bool> asleep_{false};
        std::atomic<int64_t> lastTouchMs_{0};
    };

} // namespace rond::board

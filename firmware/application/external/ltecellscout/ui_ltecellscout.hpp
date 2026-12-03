/*
 * Copyright (C) 2026 xterm111
 *
 * This file is part of PortaPack.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2, or (at your option)
 * any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; see the file COPYING.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street,
 * Boston, MA 02110-1301, USA.
 */

#ifndef __UI_LTECELLSCOUT_H__
#define __UI_LTECELLSCOUT_H__

/* "Search" fills the cell list: first from the carriers of a preset, listening
 * to each several times, then by looking for others in the selected bands.
 * "Monitor" measures the cells of one EARFCN over and over. */

#include "ui.hpp"
#include "ui_widget.hpp"
#include "ui_navigation.hpp"
#include "ui_receiver.hpp"
#include "app_settings.hpp"
#include "radio_state.hpp"
#include "message.hpp"
#include "ltecellscout_link.hpp"
#include "ff.h"
#include "ltecellscout_logic.hpp"

namespace ui::external_app::ltecellscout {

constexpr int max_results = 40;
constexpr int max_watched = 8;
constexpr int max_files = 8;
constexpr int file_name_size = 24;
constexpr int blind_tries = 3;     // the most a faint hit gets during a blind search
constexpr int carrier_span = 240;  // 100 kHz values around a monitored carrier
constexpr int max_columns = 40;    // characters on the widest screen
constexpr int panel_top = UI_POS_Y(3) + 10;
constexpr int header_height = UI_POS_HEIGHT(3);        // status, info and column titles
constexpr int band_spectrum_height = UI_POS_Y(4) + 6;  // the least, with its scale

/* In the app's own sections: a literal here would land in the firmware image. */
static constexpr char calibration_name[] = "calibration";
static constexpr char earfcn_name[] = "earfcn";
static constexpr char tries_name[] = "tries";

class CellScoutView;

/* Everything below the controls: status, cell list and spectrum. */
class Panel : public Widget {
   public:
    Panel(CellScoutView& view, Rect rect);
    void paint(Painter& painter) override;
    bool on_encoder(const EncoderEvent delta) override;
    bool on_key(const KeyEvent key) override;

   private:
    CellScoutView& view_;
};

class CellScoutView : public View {
   public:
    CellScoutView(NavigationView& nav);
    ~CellScoutView();
    CellScoutView(const CellScoutView&) = delete;
    CellScoutView& operator=(const CellScoutView&) = delete;
    void focus() override;
    std::string title() const override { return "LTE Cell Scout"; };

   private:
    friend class Panel;

    enum class Job : uint8_t {
        Idle,
        Sweep,    // spectrum of a band
        Probe,    // searching carriers of a band
        Monitor,  // one carrier, repeatedly
    };

    void list_presets();
    void select_preset(int file);
    void load_preset(int file);

    void start_search();
    void start_monitor();
    void stop(const char* message);
    void next_band();
    void next_command();
    void send(lcs_link::Op op, uint32_t channel, int steps, int32_t center);
    void search_at(uint32_t channel);
    void search_here();
    bool inside_known(int at) const;
    void on_frame();
    void on_spectrum();
    void on_search();
    void on_monitor();
    void watch(const lcs_link::Cell* cells, int count);

    void draw(Painter& painter, Point at);
    void draw_row(Painter& painter, Point at, const Entry& entry, bool selected);
    void draw_spectrum(Painter& painter, Point at);
    void draw_carrier(Painter& painter, Point at);
    int search_rows() const;
    int list_rows() const;
    void move_selection(int delta);
    void pick();

    int32_t expected_error(uint32_t channel) const;
    int16_t absolute(int16_t dbfs_x10) const;

    NavigationView& nav_;
    RxRadioState radio_state_{ReceiverModel::Mode::SpectrumAnalysis};

    int32_t calibration_{0};
    uint32_t last_earfcn_{0};
    uint32_t tries_{3};  // times each listed channel is listened to
    app_settings::SettingsManager settings_{
        "rx_ltecellscout",
        app_settings::Mode::RX,
        {{std::string_view{calibration_name}, &calibration_},
         {std::string_view{earfcn_name}, &last_earfcn_},
         {std::string_view{tries_name}, &tries_}}};

    Preset preset_{};
    char16_t files_[max_files][file_name_size]{};
    uint8_t file_count_{0};
    int8_t file_{-1};
    // FatFs directly: path and string helpers would grow the firmware image
    union {
        FIL file;
        struct {
            DIR dir;
            FILINFO info;
        } listing;
    } storage_{};

    Job job_{Job::Idle};
    bool pending_{false};
    uint32_t sequence_{0};
    uint16_t waited_{0};
    lcs_link::Response response_{};

    // search progress
    uint32_t band_mask_{0};
    int8_t band_{-1};
    int8_t levels_band_{-1};
    bool listed_{false};  // working through the carriers of the preset
    uint8_t attempt_{0};  // captures made at this place
    bool repeat_{false};  // listen there once more
    Faint faint_{};
    int16_t step_{0};
    Walker walker_{};
    int16_t position_{0};
    uint8_t threshold_{0};
    bool coarse_{false};  // the EARFCN field steps by 100
    uint8_t levels_[max_channels]{};

    // monitor
    uint32_t earfcn_{0};
    uint32_t channel_{0};  // frequency in 100 kHz units
    uint8_t misses_{0};
    int8_t carrier_step_{-1};  // spectrum step in progress, -1 while searching
    uint8_t cycle_trouble_{0};
    uint8_t carrier_levels_[carrier_span]{};

    // receiver frequency error in parts per thousand million
    int32_t error_ppb_{0};
    bool error_known_{false};

    Entry results_[max_results]{};
    Entry watched_[max_watched]{};
    uint8_t result_count_{0};
    uint8_t watched_count_{0};
    uint8_t selected_{0};
    uint8_t scroll_{0};
    bool monitoring_view_{false};
    uint8_t trouble_{0};
    int16_t rssi_{0};
    uint16_t millis_{0};
    const char* message_{"Choose list and band"};

    Labels labels_{
        {{UI_POS_X(0), UI_POS_Y(0)}, "LNA", Theme::getInstance()->fg_light->foreground},
        {{UI_POS_X(7), UI_POS_Y(0)}, "VGA", Theme::getInstance()->fg_light->foreground},
        {{UI_POS_X(14), UI_POS_Y(0)}, "AMP", Theme::getInstance()->fg_light->foreground},
        {{UI_POS_X(20), UI_POS_Y(0)}, "CAL", Theme::getInstance()->fg_light->foreground},
        {{UI_POS_X(0), UI_POS_Y(1)}, "List", Theme::getInstance()->fg_light->foreground},
        {{UI_POS_X(14), UI_POS_Y(1)}, "Band", Theme::getInstance()->fg_light->foreground},
        {{UI_POS_X(23), UI_POS_Y(1)}, "Try", Theme::getInstance()->fg_light->foreground}};

    LNAGainField field_lna_{{UI_POS_X(4), UI_POS_Y(0)}};
    VGAGainField field_vga_{{UI_POS_X(11), UI_POS_Y(0)}};
    RFAmpField field_amp_{{UI_POS_X(18), UI_POS_Y(0)}};
    NumberField field_calibration_{{UI_POS_X(24), UI_POS_Y(0)}, 4, {-150, 150}, 1, ' '};
    Button button_preset_{{UI_POS_X(5), UI_POS_Y(1), UI_POS_WIDTH(8), UI_POS_HEIGHT(1)}, "none"};
    OptionsField options_band_{{UI_POS_X(19), UI_POS_Y(1)}, 3, {}};
    NumberField field_tries_{{UI_POS_X(27), UI_POS_Y(1)}, 1, {1, 9}, 1, ' '};

    Button button_search_{{UI_POS_X(0), UI_POS_Y(2) + 2, UI_POS_WIDTH(9), 22}, "Search"};
    NumberField field_earfcn_{{UI_POS_X(12), UI_POS_Y(2) + 6}, 5, {0, last_earfcn}, 1, ' '};
    Button button_monitor_{{UI_POS_X(20), UI_POS_Y(2) + 2, UI_POS_WIDTH(10), 22}, "Monitor"};

    // the rest of the screen, below the title bar and the controls
    Panel panel_{*this, {UI_POS_X(0), panel_top, UI_POS_MAXWIDTH, UI_POS_HEIGHT_REMAINING(1) - panel_top}};

    MessageHandlerRegistration message_handler_frame_{
        Message::ID::DisplayFrameSync,
        [this](const Message* const) {
            this->on_frame();
        }};
};

}  // namespace ui::external_app::ltecellscout

#endif

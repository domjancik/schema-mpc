#include "mpc_plugin.h"
#include "../../dmx_monitor.h"
#include "../../meter_sources.h"
#include "../../remote_osc.h"
#include "../../scene_drag.h"
#include "../../studio_address.h"
#include "../../stack_navigation.h"
#include "../../usb_dmx_output.h"
#include "../../../lighting/plugin/src/live_gate.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string_view>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>
#include <limits>

#ifdef SCHEMA_SESSION_ARM
#include "../../alsa_midi_io.h"
#include "../../dmx_mirror.h"
#include "../../pad-pocket/editor_socket_linux.h"
#include "../../pad-pocket/autostart_linux.h"
#include "../../pad-pocket/native_controls.h"
#include "../../../audio/transport/session_sender_linux.h"
#include "../../../stack_pad_input.h"
#include <arpa/inet.h>
#include <cstdio>
#include <fcntl.h>
#include <ifaddrs.h>
#include <glob.h>
#include <net/if.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <ctime>
#include "../../../lighting/open_dmx_serial.h"
#include <sys/un.h>
#include <unistd.h>

struct GraphHandle;
extern "C" GraphHandle* schema_session_create();
extern "C" void schema_session_destroy(GraphHandle*);
extern "C" size_t schema_session_write_state(const GraphHandle*, uint8_t*, size_t);
extern "C" bool schema_session_read_state(const GraphHandle*, const uint8_t*, size_t, bool);
extern "C" uint32_t schema_session_artnet_target(const GraphHandle*);
extern "C" bool schema_session_set_artnet_target(const GraphHandle*, uint32_t);
struct SceneModel { uint16_t width; char name[62]; };
struct ModelSlot { uint8_t source, min, max, constant, fine; char label[59]; };
struct ModelView { uint16_t count; char name[62]; std::array<ModelSlot, 7> rows; };
static_assert(sizeof(SceneModel) == 64 && sizeof(ModelSlot) == 64 && sizeof(ModelView) == 512);
extern "C" bool schema_session_model_open(const GraphHandle*, size_t, bool);
extern "C" bool schema_session_model_view(const GraphHandle*, size_t, ModelView*);
extern "C" bool schema_session_model_change(const GraphHandle*, size_t, uint32_t, const uint8_t*);
extern "C" int32_t schema_session_model_save(const GraphHandle*);
extern "C" void schema_session_model_cancel(const GraphHandle*);
extern "C" int32_t schema_session_set_fixture_patch(const GraphHandle*, size_t, uint16_t, uint16_t, size_t, uint64_t);
struct SceneFixture {
    uint64_t key;
    uint16_t address, width, model, pixels;
    uint8_t x, y;
    char name[46];
};
static_assert(sizeof(SceneFixture) == 64);
extern "C" size_t schema_session_scene_inventory(const GraphHandle*, SceneFixture*, uint64_t*, SceneModel*, size_t*);
extern "C" int32_t schema_session_scene_add(const GraphHandle*);
extern "C" int32_t schema_session_scene_remove(const GraphHandle*, size_t, uint64_t);
extern "C" bool schema_session_scene_place(const GraphHandle*, size_t, size_t, size_t, uint64_t);
extern "C" bool schema_session_pulse(const GraphHandle*, const float*, const float*, size_t, const float*,
                                     float, float, float, bool, uint8_t*, const float*, const float*);
extern "C" void schema_session_midi_targets(const GraphHandle*, MidiControlTarget*);
extern "C" bool schema_session_take_web_change(const GraphHandle*);
extern "C" uint32_t schema_session_pin();
extern "C" bool schema_session_start_web(GraphHandle*, uint32_t);
extern "C" uint16_t schema_session_web_port();
extern "C" void schema_session_stop_web(GraphHandle*);
extern "C" size_t schema_session_catalog_size();
extern "C" size_t schema_session_candidate(uint32_t, float);
extern "C" size_t schema_session_step(const GraphHandle*, size_t, size_t, int32_t);
extern "C" int32_t schema_session_stack_row(const GraphHandle*, size_t, size_t, size_t);
extern "C" void schema_session_grid_view(const GraphHandle*, size_t, size_t, uint32_t, int32_t*);
struct StackViewSnapshot {
    using Label = std::array<char, 48>;
    std::array<int32_t, 54> cards;
    std::array<int32_t, 4> edges;
    int32_t marker;
    std::array<Label, 54> labels;
    std::array<Label, 27> values;
};
extern "C" void schema_session_stack_view(const GraphHandle*, size_t, size_t, uint32_t, size_t, StackViewSnapshot*);
extern "C" void schema_session_card_values(const GraphHandle*, size_t, size_t, StackViewSnapshot::Label*);
extern "C" uint32_t schema_session_grid_fold(const GraphHandle*, size_t, size_t, bool);
extern "C" size_t schema_session_grid_step(const GraphHandle*, size_t, size_t, int32_t);
extern "C" size_t schema_session_pocket_blocks(const GraphHandle*, size_t, size_t, uint32_t*);
extern "C" size_t schema_session_grid_input_marker(const GraphHandle*, size_t, size_t, size_t, uint32_t);
extern "C" size_t schema_session_grid_lift_marker(const GraphHandle*, size_t, size_t, size_t, uint32_t);
extern "C" bool schema_session_grid_properties(const GraphHandle*, size_t, size_t, float*);
extern "C" void schema_session_grid_feedback(const GraphHandle*, size_t, size_t, uint32_t, uint8_t*);
extern "C" void schema_session_grid_field(const GraphHandle*, size_t, size_t, size_t, float*);
extern "C" void schema_session_grid_macro(const GraphHandle*, size_t, size_t, size_t, float*, uint64_t*);
extern "C" bool schema_session_driver_command(const GraphHandle*, size_t, size_t, size_t, uint32_t, size_t, uint64_t, size_t*);
extern "C" bool schema_session_driver_label(const GraphHandle*, size_t, size_t, size_t, uint32_t, uint8_t*, size_t);
extern "C" float schema_session_driver_signal(const GraphHandle*, size_t, size_t, size_t);
extern "C" bool schema_session_pocket_bind_endpoint(const GraphHandle*, size_t, size_t, size_t, size_t, size_t);
extern "C" bool schema_session_grid_edit_macro(const GraphHandle*, size_t, size_t, size_t, size_t, size_t,
                                               float, float, uint64_t);
extern "C" bool schema_session_pocket_bind(const GraphHandle*, size_t, size_t, size_t, size_t);
extern "C" bool schema_session_pocket_target(const GraphHandle*, size_t, size_t*, float*);
extern "C" bool schema_session_pocket_move(const GraphHandle*, size_t, float*, int32_t, bool);
extern "C" void schema_session_pocket_cursor(const GraphHandle*, size_t, size_t, uint32_t, int32_t, size_t*);
extern "C" bool schema_session_pocket_nudge(const GraphHandle*, size_t, size_t, size_t, bool, bool);
extern "C" uint32_t schema_session_pocket_look(const GraphHandle*, uint32_t, size_t, size_t, uint8_t);
extern "C" bool schema_session_grid_set_field(const GraphHandle*, size_t, size_t, size_t, float, bool);
extern "C" bool schema_session_grid_color(const GraphHandle*, size_t, size_t, size_t, uint32_t*, uint64_t*);
extern "C" bool schema_session_grid_set_color(const GraphHandle*, size_t, size_t, size_t, uint32_t, uint64_t);
extern "C" int32_t schema_session_grid_branch(const GraphHandle*, size_t, size_t, uint32_t, size_t);
extern "C" size_t schema_session_grid_catalog(size_t, size_t, size_t);
extern "C" size_t schema_session_grid_subcategory_count(size_t);
extern "C" const char* schema_session_grid_subcategory_label(size_t, size_t, size_t*);
extern "C" int32_t schema_session_grid_neighbor(const GraphHandle*, size_t, size_t, size_t, uint32_t);
extern "C" int32_t schema_session_edit(const GraphHandle*, size_t, size_t, size_t, size_t, uint32_t, float, uint16_t);
extern "C" bool schema_session_editor_label(const GraphHandle*, uint32_t, size_t, size_t, size_t, size_t, uint8_t*, size_t);
#endif

class Session final : public mpc::Plugin
{
public:
    Session() : Plugin(makeInfo())
    {
        auto role = mpc::choiceParam("role", "Role", {"Master"}, 0);
        for (unsigned i = 1; i <= TapCount; ++i)
            role.choices.push_back("Tap " + std::to_string(i));
        role.max = static_cast<float>(TapCount);
        role.automatable = false;
        addParam(role);
        addParam(mpc::choiceParam("output", "Output", {"Off", "On", "Blackout"}, 0));
        addParam(mpc::choiceParam("route", "Route", {"Art-Net", "USB-DMX"}, 0));
        addParam(mpc::choiceParam("source", "Source", {"Max", "Tap 1", "Tap 2", "Graph"}, 3));
        auto studio = mpc::choiceParam("studio", "Studio", {"Off", "On"}, 0);
        studio.automatable = false;
        addParam(studio);
#ifdef SCHEMA_SESSION_ARM
        pin_ = schema_session_pin();
        graph_ = schema_session_create();
        studioIp_.store(lanIpv4(), std::memory_order_relaxed);
#endif
        auto pin = mpc::intParam("pin", "Pair PIN", 0, 9999, static_cast<int>(pin_));
        pin.automatable = false;
        addParam(pin);
        addParam(mpc::intParam("fixture", "Fixture", 0, FixtureLimit - 1, 0));
        addParam(mpc::intParam("block", "Block", 0, 63, 0));
        addParam(mpc::intParam("field", "Property", 0, 31, 0));
        int lastType = 100;
#ifdef SCHEMA_SESSION_ARM
        lastType = static_cast<int>(schema_session_catalog_size()) - 1;
#endif
        addParam(mpc::intParam("type", "Block type", 0, lastType, 0));
        addParam(mpc::floatParam("value", "Value", -4096, 4096, 0, "", 3));
        addParam(mpc::intParam("address", "Patch address", 0, 512, 1));
        addParam(mpc::choiceParam("action", "Edit", {
            "Set value", "Add child", "Wrap block", "Delete block", "Move up", "Move down", "Set address"
        }, 0));
        auto commit = mpc::choiceParam("commit", "Commit", {"Idle", "Apply"}, 0);
        commit.automatable = false;
        addParam(commit);
        auto address = mpc::intParam("studio_address", "Studio address", 0, 9999, 0);
        address.automatable = false;
        addParam(address);
        addPanelParam(mpc::intParam("previous_block", "Previous block", 0, 1, 0));
        addPanelParam(mpc::intParam("next_block", "Next block", 0, 1, 0));
        addPanelParam(mpc::choiceParam("block_category", "Category", {"All", "Audio", "Value FX", "Combine", "Values"}, 0));
        addPanelParam(mpc::choiceParam("insert_block", "Insert", {"Idle", "Add", "Wrap"}, 0));
        addPanelParam(mpc::choiceParam("move_block", "Reorder", {"Idle", "Up", "Down"}, 0));
        addPanelParam(mpc::choiceParam("remove_block", "Remove", {"Idle", "Delete"}, 0));
        addPanelParam(mpc::intParam("editor_status", "Last edit", 0, 1, 0));
        addPanelParam(mpc::floatParam("property_trim", "New value", -1, 1, 0, "", 3));
        addPanelParam(mpc::choiceParam("property_scale", "Range", {"1", "10", "100", "1000"}, 0));
        addPanelParam(mpc::choiceParam("apply_property", "Set property", {"Idle", "Set"}, 0));
        addPanelParam(mpc::intParam("current_dmx", "Current patch", 0, 1, 0));
        addPanelParam(mpc::intParam("dmx_hundreds", "Hundreds", 0, 5, 0));
        addPanelParam(mpc::intParam("dmx_tens", "Tens", 0, 9, 0));
        addPanelParam(mpc::intParam("dmx_ones", "Ones", 0, 9, 1));
        addPanelParam(mpc::choiceParam("apply_dmx", "Set patch", {"Idle", "Set"}, 0));
        addPanelParam(mpc::intParam("target_dmx", "New address", 0, 1, 0));
        addPanelParam(mpc::choiceParam("browse_blocks", "Browse", {"Idle", "Prev", "Next"}, 0));
        for (unsigned row = 1; row <= 5; ++row) {
            const auto id = "stack_row_" + std::to_string(row);
            const auto name = "Stack row " + std::to_string(row);
            addPanelParam(mpc::intParam(id.c_str(), name.c_str(), 0, 1, 0));
        }
        addPanelParam(mpc::intParam("stack_wrap_clamp", "Wrap Clamp", 0, 1, 0));
        addPanelParam(mpc::intParam("stack_prev_page", "Previous rows", 0, 1, 0));
        addPanelParam(mpc::intParam("stack_next_page", "Next rows", 0, 1, 0));
        for (const auto* group : {"grid_cell", "grid_shape", "grid_style"}) {
            const int maximum = std::strcmp(group, "grid_cell") == 0 ? 1 :
                std::strcmp(group, "grid_shape") == 0 ? 7 : 103;
            for (int cell = 0; cell < 6; ++cell) {
                const auto id = std::string(group) + "_" + std::to_string(cell);
                addPanelParam(mpc::intParam(id.c_str(), id.c_str(), 0, maximum, 0));
            }
        }
        addPanelParam(mpc::floatParam("grid_minimum", "Minimum", 0, 1, 0, "", 2));
        addPanelParam(mpc::floatParam("grid_maximum", "Maximum", 0, 1, 1, "", 2));
        addPanelParam(mpc::choiceParam("grid_bypass", "Bypass", {"Off", "On"}, 0));
        addPanelParam(mpc::intParam("grid_clamp", "Clamp properties", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_title", "Selected block", 0, 1, 0));
        addPanelParam(mpc::choiceParam("grid_picker", "Block picker", {"Closed", "Add input", "Insert below", "Delete block", "Exchange block"}, 0));
        for (const auto* id : {"grid_add", "grid_insert", "grid_cancel", "grid_type_previous", "grid_type_next",
                               "grid_type_0", "grid_type_1", "grid_type_2", "grid_type_3", "grid_type_4"})
            addPanelParam(mpc::intParam(id, id, 0, 1, 0));
        addPanelParam(mpc::choiceParam("grid_activity", "Live feedback", {"Live off", "Live on"}, 1));
        for (int cell = 0; cell < 6; ++cell) {
            const auto id = "grid_activity_" + std::to_string(cell);
            addPanelParam(mpc::intParam(id.c_str(), id.c_str(), 0, 37, 0));
        }
        addPanelParam(mpc::intParam("grid_field", "Property", 0, 31, 0));
        addPanelParam(mpc::floatParam("grid_value", "Value", 0, 1, 0, "", 3));
        addPanelParam(mpc::intParam("grid_has_field", "Has property", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_input", "Input slot", 0, 63, 0));
        for (const auto* id : {"grid_field_next", "grid_input_next", "grid_move", "grid_paste",
                               "grid_move_cancel", "grid_moving", "grid_delete", "grid_delete_yes",
                               "grid_delete_cancel", "grid_error"})
            addPanelParam(mpc::intParam(id, id, 0, 1, 0));
        for (const auto& group : {std::pair{"grid_cell", 1}, std::pair{"grid_shape", 7},
                                  std::pair{"grid_style", 103}, std::pair{"grid_activity", 37}}) {
            for (int cell = 6; cell < GridCells; ++cell) {
                const auto id = std::string(group.first) + "_" + std::to_string(cell);
                addPanelParam(mpc::intParam(id.c_str(), id.c_str(), 0, group.second, 0));
            }
        }
        for (int category = 0; category < 4; ++category) {
            const auto id = "grid_category_" + std::to_string(category);
            addPanelParam(mpc::intParam(id.c_str(), id.c_str(), 0, 1, 0));
        }
        addPanelParam(mpc::intParam("grid_selected_category", "Block category", 0, 3, 0));
        for (const auto* group : {"grid_path_", "grid_row_available_"}) {
            for (int row = 0; row < PickerRows; ++row) {
                const auto id = std::string(group) + std::to_string(row);
                addPanelParam(mpc::intParam(id.c_str(), id.c_str(), 0, 1, 0));
            }
        }
        for (const auto* group : {"grid_edge_", "grid_edge_available_"}) {
            for (int edge = 0; edge < 4; ++edge) {
                const auto id = std::string(group) + std::to_string(edge);
                addPanelParam(mpc::intParam(id.c_str(), id.c_str(), 0, 1, 0));
            }
        }
        for (const auto* id : {"grid_previous_available", "grid_next_available", "grid_page"})
            addPanelParam(mpc::intParam(id, id, 0, 1, 0));
        addPanelParam(mpc::intParam("grid_field_count", "Editable properties", 0, 32, 0));
        addPanelParam(mpc::floatParam("grid_field_progress", "Property position", 0, 1, 0.5f, "", 3));
        for (const auto& group : {std::pair{"grid_span_", 1}, std::pair{"grid_seam_", 5}}) {
            for (int slot = 0; slot < GridSpanSlots; ++slot) {
                const auto id = std::string(group.first) + std::to_string(slot);
                addPanelParam(mpc::intParam(id.c_str(), id.c_str(), 0, group.second, 0));
            }
        }
        addPanelParam(mpc::intParam("grid_inspector_visible", "Stack inspector", 0, 1, 1));
        addPanelParam(mpc::intParam("grid_picker_visible", "Stack catalog", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_confirm_visible", "Stack confirmation", 0, 1, 0));
        for (const auto& dial : {std::pair{"stack_block_dial", "Block"},
                                 std::pair{"stack_field_dial", "Property"},
                                 std::pair{"stack_input_dial", "Input slot"}})
            addPanelParam(mpc::intParam(dial.first, dial.second, 0, 32, StackDial::Center));
        addPanelParam(mpc::intParam("grid_exchange", "Exchange", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_open_entry", "Edit property", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_property_kind", "Property editor type", 0, ColorEntryKind, 0));
        addPanelParam(mpc::intParam("grid_input_count", "Input slot count", 0, 63, 0));
        addPanelParam(mpc::intParam("grid_clock", "MPC clock", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_entry_kind", "Property entry", 0, ColorEntryKind, 0));
        addPanelParam(mpc::intParam("grid_entry_text", "Value entry", 0, 1, 0));
        for (int key = 0; key < 15; ++key)
            addPanelParam(mpc::intParam(("grid_key_" + std::to_string(key)).c_str(), "Entry key", 0, 1, 0));
        for (int field = 0; field < 32; ++field)
            addPanelParam(mpc::intParam(("grid_zone_" + std::to_string(field)).c_str(), "Property title", 0, 1, 0));
        for (int line = 0; line < GridCells * CardValueRows; ++line)
            addPanelParam(mpc::intParam(("grid_card_value_" + std::to_string(line)).c_str(), "Card value", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_field_cursor", "Property playhead", 0, FieldCursorSteps, FieldCursorSteps / 2));
        addPanelParam(mpc::intParam("grid_enum_count", "Value choices", 0, 32, 0));
        addPanelParam(mpc::intParam("grid_enum_scrub", "Choice position", 0, 64, 32));
        addPanelParam(mpc::intParam("grid_enum_cursor", "Value playhead", 0, 64, 32));
        for (int option = 0; option < 32; ++option)
            addPanelParam(mpc::intParam(("grid_enum_zone_" + std::to_string(option)).c_str(), "Choice title", 0, 1, 0));
        addPanelParam(mpc::intParam("grid_enum_visible", "Choice timeline", 0, 1, 0));
        for (int cell = 0; cell < GridCells; ++cell) {
            const auto id = "grid_socket_" + std::to_string(cell);
            addPanelParam(mpc::intParam(id.c_str(), "Block socket", 0, 47, 0));
        }
        for (int slot = 1; slot <= MacroCount; ++slot) {
            const auto id = "macro_" + std::to_string(slot);
            const auto name = "Macro " + std::to_string(slot);
            addParam(mpc::floatParam(id.c_str(), name.c_str(), 0.0f, 1.0f, 0.0f, "", 3));
        }
        addPanelParam(mpc::intParam("patch_model", "Model", 0, ModelLimit - 1, 0));
        addPanelParam(mpc::intParam("patch_pixels", "Pixels", 1, 512, 1));
        for (int octet = 1; octet <= 4; ++octet) {
            const auto id = "artnet_octet_" + std::to_string(octet);
            const auto name = "IP " + std::to_string(octet);
            addPanelParam(mpc::intParam(id.c_str(), name.c_str(), 0, 255, 0));
        }
        addPanelParam(mpc::intParam("artnet_target", "Art-Net IP", 0, 1, 0));
        addPanelParam(mpc::choiceParam("apply_artnet", "Apply IP", {"Idle", "Apply"}, 0));
        addPanelParam(mpc::intParam("patch_status", "Patch status", 0, 1, 0));
        addPanelParam(mpc::choiceParam("reset_artnet", "Use SD IP", {"Idle", "Reset"}, 0));
        addPanelParam(mpc::intParam("grid_overview", "Overview", 0, 2, 0));
        addGridParams("detail_clip", "Detail edge", GridCells, 24);
        addGridParams("overview_hit", "Overview block", OverviewCells, 1);
        addGridParams("overview_width", "Overview span", OverviewCells, OverviewColumns);
        addGridParams("overview_body", "Overview body", OverviewCells, 7);
        addGridParams("overview_studs", "Overview studs", OverviewCells, 8 * OverviewStudMasks - 1);
        addGridParams("overview_socket", "Overview socket", OverviewCells, 63);
        addGridParams("overview_clip", "Overview edge", OverviewCells, 24);
        addGridParams("overview_activity", "Overview activity", OverviewCells, 37);
        addGridParams("detail_peek_width", "Detail peek span", 2 * DetailColumns, DetailColumns);
        addGridParams("detail_peek_body", "Detail peek shell", 2 * DetailColumns, 31);
        addGridParams("overview_peek_width", "Overview peek span", 2 * OverviewColumns, OverviewColumns);
        addGridParams("overview_peek_body", "Overview peek shell", 2 * OverviewColumns, 31);
        addPanelParam(mpc::boolParam("subcategory_open", "Subcategory picker", false));
        addPanelParam(mpc::boolParam("subcategory_toggle", "Subcategory filter", false));
        addGridParams("subcategory_row", "Subcategory row", SubcategoryRows, 1);
        addGridParams("subcategory_available", "Subcategory available", SubcategoryRows, 1);
        for (int channel = 0; channel < ColorChannels; ++channel) {
            const auto id = "color_channel_" + std::to_string(channel);
            addPanelParam(mpc::floatParam(id.c_str(), ColorChannelNames[channel], 0, 1, 1, "", 3));
        }
        addPanelParam(mpc::intParam("color_swatch", "Current color swatch", 0, 511, 0));
        addPanelParam(mpc::intParam("color_draft_swatch", "Draft color swatch", 0, 511, 0));
        addPanelParam(mpc::intParam("color_draft_label", "Draft color hex", 0, 1, 0));
        for (int index = 0; index < static_cast<int>(ColorPresets.size()); ++index) {
            const auto id = "color_preset_" + std::to_string(index);
            char name[24]{};
            std::snprintf(name, sizeof(name), "Color preset #%06X", ColorPresets[index]);
            addPanelParam(mpc::boolParam(id.c_str(), name, false));
        }
        addPanelParam(mpc::intParam("usb_dmx_status", "USB-DMX status", 0, 1, 0));
        addPanelParam(mpc::intParam("input_marker", "Selected input marker", 0,
            CompactRows * (2 * CompactColumns + 3), 0));
        addPanelParam(mpc::boolParam("midi_io", "MIDI I/O", false));
        addPanelParam(mpc::intParam("midi_io_status", "MIDI I/O status", 0, 1, 0));
        addPanelParam(mpc::intParam("macro_mapping_state", "Mapping state", 0, 4, 0));
        addPanelParam(mpc::boolParam("macro_mapping_mode", "Macro mapping editor", false));
        addPanelParam(mpc::boolParam("macro_mapping_open", "Open macro mapping", false));
        addPanelParam(mpc::intParam("macro_mapping_lane", "Mapping lane", 1, 8, 1));
        addPanelParam(mpc::floatParam("macro_mapping_a", "Mapping start", 0, 1, 0, "", 3));
        addPanelParam(mpc::floatParam("macro_mapping_b", "Mapping end", 0, 1, 1, "", 3));
        addPanelParam(mpc::boolParam("macro_mapping_apply", "Apply macro mapping", false));
        addPanelParam(mpc::boolParam("macro_mapping_clear", "Clear macro mapping", false));
        addPanelParam(mpc::boolParam("macro_mapping_undo", "Undo macro clear", false));
        addPanelParam(mpc::boolParam("macro_mapping_cancel", "Close macro mapping", false));
        addPanelParam(mpc::boolParam("macro_mapping_can_undo", "Mapping can undo", false));
        addPanelParam(mpc::boolParam("pad_edit", "Pad editing", false));
        for (int lane = 1; lane <= 2; ++lane) {
            const auto id = "midi_route_" + std::to_string(lane) + "_";
            const auto name = "Route " + std::to_string(lane) + " ";
            addPanelParam(mpc::boolParam((id + "enabled").c_str(), (name + "enabled").c_str(), lane == 1));
            const auto integer = [&](const char* key, const char* label, int min, int max, int initial) {
                addPanelParam(mpc::intParam((id + key).c_str(), (name + label).c_str(), min, max, initial));
            };
            integer("filter", "input channel", 1, 16, 1);
            integer("transpose", "transpose", -48, 48, lane == 1 ? 12 : 0);
            integer("channel", "output channel", 1, 16, lane == 1 ? 2 : 3);
            integer("cc_in", "input CC", -1, 119, -1);
            integer("cc_out", "output CC", -1, 119, lane == 1 ? 74 : -1);
            integer("low", "CC low", 0, 127, 0);
            integer("high", "CC high", 0, 127, 127);
        }
        for (int lane = 1; lane <= MacroCount; ++lane) {
            const auto id = "macro_targets_" + std::to_string(lane);
            const auto name = "Macro targets " + std::to_string(lane);
            addPanelParam(mpc::intParam(id.c_str(), name.c_str(), 0, 1, 0));
        }
        addPanelParam(mpc::boolParam("zoom_out", "Stack zoom out", false));
        addPanelParam(mpc::boolParam("zoom_in", "Stack zoom in", false));
        addPanelParam(mpc::boolParam("branch_fold", "Fold selected branch", false));
        addPanelParam(mpc::intParam("branch_fold_state", "Branch fold state", 0, 2, 0));
        addGridParams("compact_hit", "Compact block", CompactCells, 1);
        addGridParams("compact_width", "Compact span", CompactCells, CompactColumns);
        addGridParams("compact_body", "Compact body", CompactCells, 7);
        addGridParams("compact_studs", "Compact studs", CompactCells, CompactStudMasks - 1);
        addGridParams("compact_socket", "Compact socket", CompactCells, 8 * (2 * CompactColumns) - 1);
        addGridParams("compact_clip", "Compact edge", CompactCells, 24);
        addGridParams("compact_activity", "Compact activity", CompactCells, 37);
        addGridParams("compact_peek_width", "Compact peek span", 2 * CompactColumns, CompactColumns);
        addGridParams("compact_peek_body", "Compact peek shell", 2 * CompactColumns, 31);
        addPanelParam(mpc::intParam("fixture_count", "Fixture count", 0, FixtureLimit, 0));
        addGridParams("fixture_hit", "Fixture row", FixtureLimit, 1);
        addPanelParam(mpc::boolParam("add_fixture", "Add fixture", false));
        addPanelParam(mpc::boolParam("reset_patch", "Reset patch draft", false));
        addPanelParam(mpc::intParam("patch_draft", "Patch draft", 0, 1, 0));
        addGridParams("patch_bank", "Patch bank", PatchBanks, 255);
        addPanelParam(mpc::intParam("scene_zoom", "Stage zoom", 0, 1, 0));
        addPanelParam(mpc::intParam("scene_x", "Stage X", 0, SceneColumns - 1, 4));
        addPanelParam(mpc::intParam("scene_y", "Stage Y", 0, SceneRows - 1, 2));
        addPanelParam(mpc::intParam("scene_field", "Stage axis", 0, 1, 0));
        addPanelParam(mpc::intParam("scene_value", "Stage value dial", 0, 2 * StackDial::Center, StackDial::Center));
        addPanelParam(mpc::boolParam("scene_place", "Place on stage", false));
        addPanelParam(mpc::boolParam("scene_apply", "Apply stage position", false));
        addPanelParam(mpc::boolParam("scene_cancel", "Cancel stage position", false));
        addPanelParam(mpc::intParam("scene_selected", "Stage selection", 0, SceneCells, 0));
        addGridParams("stage_hit", "Stage tile", SceneCells, 1);
        addGridParams("stage_frame", "Stage level", SceneCells, 32);
        addPanelParam(mpc::intParam("fixture_dial", "Fixture dial", 0, 2 * StackDial::Center, StackDial::Center));
        addGridParams("fixture_visible", "Fixture available", FixtureLimit, 1);
        addPanelParam(mpc::intParam("patch_address", "DMX start", 1, 512, 1));
        addPanelParam(mpc::boolParam("branch_undo", "Undo branch move", false));
        addPanelParam(mpc::boolParam("branch_undo_ready", "Can undo branch move", false));
        addGridParams("patch_preview", "Patch preview", PatchDraftBanks, PatchDraftSize * (PatchDraftSize + 1) / 2);
        addPanelParam(mpc::boolParam("stack_fixture_picker", "Stack fixture picker", false));
        addPanelParam(mpc::boolParam("fixture_delete", "Delete fixture", false));
        addPanelParam(mpc::boolParam("fixture_delete_confirm", "Confirm fixture deletion", false));
        addPanelParam(mpc::boolParam("fixture_delete_cancel", "Cancel fixture deletion", false));
        addPanelParam(mpc::boolParam("fixture_delete_pending", "Fixture deletion pending", false));
        addPanelParam(mpc::boolParam("fixture_delete_available", "Can delete fixture", false));
        addPanelParam(mpc::boolParam("patch_monitor", "Show DMX levels", false));
        addPanelParam(mpc::intParam("patch_monitor_page", "DMX level page", 0, DmxMonitor::Pages - 1, 0));
        addPanelParam(mpc::boolParam("patch_monitor_previous", "Previous DMX channels", false));
        addPanelParam(mpc::boolParam("patch_monitor_next", "Next DMX channels", false));
        addPanelParam(mpc::intParam("patch_monitor_has_frame", "DMX frame available", 0, 2, 0));
        addGridParams("patch_monitor_level", "DMX level", DmxMonitor::PageSize, DmxMonitor::Missing);
        addPanelParam(mpc::intParam("scene_drag_x", "Scene drag X", 0, 100, 0));
        addPanelParam(mpc::intParam("scene_drag_y", "Scene drag Y", 0, 100, 0));
        addPanelParam(mpc::boolParam("scene_drag_press", "Scene drag press", false));
        addPanelParam(mpc::intParam("scene_drag_preview", "Scene drag preview", 0, SceneCells, 0));
        addPanelParam(mpc::intParam("scene_drag_fixture", "Scene drag fixture", 0, FixtureLimit, 0));
        addPanelParam(mpc::intParam("model_mode", "Fixture model mode", 0, 2, 0));
        addPanelParam(mpc::boolParam("model_picker", "Choose model", false));
        addPanelParam(mpc::boolParam("model_close", "Close model view", false));
        addPanelParam(mpc::boolParam("model_previous", "Previous model page", false));
        addPanelParam(mpc::boolParam("model_next", "Next model page", false));
        addPanelParam(mpc::boolParam("model_new", "New fixture model", false));
        addPanelParam(mpc::boolParam("model_edit", "Edit fixture model", false));
        addPanelParam(mpc::boolParam("model_save", "Save fixture model", false));
        addPanelParam(mpc::boolParam("model_add_slot", "Add model channel", false));
        addPanelParam(mpc::boolParam("model_remove_slot", "Remove model channel", false));
        addPanelParam(mpc::boolParam("model_move_up", "Move model channel up", false));
        addPanelParam(mpc::boolParam("model_move_down", "Move model channel down", false));
        addGridParams("model_row", "Model row", ModelRows, 1);
        addGridParams("model_row_available", "Model row available", ModelRows, 1);
        addPanelParam(mpc::intParam("model_selected_row", "Model selected row", 0, ModelRows, 0));
        addPanelParam(mpc::intParam("model_title", "Model editor title", 0, 1, 0));
        addPanelParam(mpc::intParam("model_page", "Model list page", 0, 1, 0));
        addPanelParam(mpc::choiceParam("model_source", "DMX channel function",
            {"Dimmer", "Lightness", "Red", "Green", "Blue", "White", "Pan", "Tilt", "Speed",
             "Duration", "Constant", "Named channel"}, 0));
        addPanelParam(mpc::intParam("model_min", "DMX channel minimum", 0, 255, 0));
        addPanelParam(mpc::intParam("model_max", "DMX channel maximum", 0, 255, 255));
        addPanelParam(mpc::intParam("model_constant", "DMX channel constant", 0, 255, 0));
        addPanelParam(mpc::boolParam("model_fine", "DMX fine channel", false));
        addPanelParam(mpc::boolParam("model_source_prev", "Previous channel function", false));
        addPanelParam(mpc::boolParam("model_source_next", "Next channel function", false));
        addPanelParam(mpc::intParam("patch_model_dial", "Patch model dial", 0, 2 * StackDial::Center, StackDial::Center));
        addPanelParam(mpc::intParam("patch_pixels_dial", "Patch pixels dial", 0, 2 * StackDial::Center, StackDial::Center));
        addPanelParam(mpc::intParam("patch_dmx_dial", "Patch DMX dial", 0, 2 * StackDial::Center, StackDial::Center));
        addPanelParam(mpc::boolParam("patch_pixels_down", "Step Pixels down", false));
        addPanelParam(mpc::boolParam("patch_pixels_up", "Step Pixels up", false));
        addPanelParam(mpc::boolParam("patch_dmx_down", "Step DMX start down", false));
        addPanelParam(mpc::boolParam("patch_dmx_up", "Step DMX start up", false));
        addPanelParam(mpc::intParam("patch_number_target", "Patch number target", 0, 6, 0));
        addPanelParam(mpc::intParam("patch_number_display", "Patch number display", 0, 1, 0));
        int numberField = 0;
        for (const auto* field : {"Pixels", "DMX start", "IP 1", "IP 2", "IP 3", "IP 4"}) {
            const auto id = "patch_number_open_" + std::to_string(numberField++);
            const auto name = std::string("Enter ") + field;
            addPanelParam(mpc::boolParam(id.c_str(), name.c_str(), false));
        }
        int numberKey = 0;
        for (const auto* key : {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "Erase", "Done", "Cancel"}) {
            const auto id = "patch_number_key_" + std::to_string(numberKey++);
            const auto name = std::string("Patch number ") + key;
            addPanelParam(mpc::boolParam(id.c_str(), name.c_str(), false));
        }
        addPanelParam(mpc::intParam("pocket_parameter_mode", "Pocket parameter mode", 0, 2, 0));
        for (int index = 0; index < PocketPads; ++index) {
            const auto id = "pocket_pad_" + std::to_string(index + 1);
            const auto name = "Pocket pad " + std::to_string(index + 1);
            addPanelParam(mpc::intParam(id.c_str(), name.c_str(), 0, 2, 0));
        }
        addPanelParam(mpc::boolParam("pocket_arm", "Pocket control", false));
        addPanelParam(mpc::boolParam("pocket_learn", "Map next Pocket pad", false));
        addPanelParam(mpc::boolParam("pocket_connected", "Pocket connected", false));
        addPanelParam(mpc::intParam("pocket_cursor", "Pocket cursor cell", 0, 42, 0));
        addPanelParam(mpc::intParam("pocket_accessory_mode", "Pocket accessory mode", 0, 5, 0));
        addPanelParam(mpc::intParam("pocket_action_text", "Pocket action", 0, 16, 0));
        for (int pad = 0; pad < 16; ++pad) {
            const auto suffix = std::to_string(pad + 1);
            addPanelParam(mpc::intParam(("pocket_rgb_"+suffix).c_str(), ("Pocket color "+suffix).c_str(), 0, 9, 0));
            addPanelParam(mpc::intParam(("pocket_text_"+suffix).c_str(), ("Pocket short label "+suffix).c_str(), 0, 13, 0));
            addPanelParam(mpc::intParam(("pocket_full_"+suffix).c_str(), ("Pocket full label "+suffix).c_str(), 0, 127, 0));
        }
        addPanelParam(mpc::intParam("pocket_guide_selection", "Pocket guide selection", 0, 6, 0));
        addPanelParam(mpc::intParam("pocket_guide_topic", "Pocket guide topic", 0, 8, 0));
        addPanelParam(mpc::boolParam("pocket_guide_detail", "Pocket guide detail", false));
        for (int topic = 0; topic < 7; ++topic) {
            const auto suffix = std::to_string(topic);
            addPanelParam(mpc::boolParam(("pocket_guide_pick_" + suffix).c_str(),
                                         ("Pocket guide pick " + suffix).c_str(), false));
        }
        addPanelParam(mpc::intParam("pocket_picker_target", "Pocket picker target", 0, PocketLiftInputTarget, 0));
        addPanelParam(mpc::boolParam("pocket_picker_open", "Pocket picker open", false));
        addPanelParam(mpc::intParam("pocket_seam_row", "Pocket seam row", 0, CompactRows, 0));
        addPanelParam(mpc::intParam("pocket_seam_position", "Pocket seam position", 0, 2 * CompactColumns + 2, 0));
        addPanelParam(mpc::intParam("driver_panel", "Driver panel", 0, 3, 0));
        addPanelParam(mpc::boolParam("driver_scope", "Driver scope", false));
        addPanelParam(mpc::boolParam("driver_macro_visible", "Driver macro visible", false));
        addPanelParam(mpc::boolParam("driver_breadcrumb", "Driver breadcrumb", false));
        addPanelParam(mpc::boolParam("driver_target", "Driver target", false));
        addPanelParam(mpc::boolParam("driver_range", "Driver output range", false));
        addPanelParam(mpc::boolParam("driver_leaf_range", "Property output range", false));
        addPanelParam(mpc::boolParam("driver_macro", "Choose macro driver", false));
        addPanelParam(mpc::boolParam("driver_audio", "Choose audio driver", false));
        addPanelParam(mpc::boolParam("driver_custom", "Choose custom driver", false));
        addPanelParam(mpc::boolParam("driver_enter", "Edit driver stack", false));
        addPanelParam(mpc::boolParam("driver_back", "Driver panel back", false));
        addPanelParam(mpc::boolParam("driver_confirm", "Confirm clear driver", false));
        for (int tap = 1; tap <= 8; ++tap) {
            const auto suffix = std::to_string(tap);
            addPanelParam(mpc::boolParam(("driver_tap_" + suffix).c_str(), ("Driver Tap " + suffix).c_str(), false));
        }
        addPanelParam(mpc::boolParam("driver_start_entry", "Enter range start", false));
        addPanelParam(mpc::boolParam("driver_end_entry", "Enter range end", false));
        addPanelParam(mpc::boolParam("driver_mapping_title", "Driver mapping target", false));
        addPanelParam(mpc::floatParam("driver_signal", "Driver source level", 0, 1, 0, "", 3));
#ifdef SCHEMA_SESSION_ARM
        try {
            worker_ = std::thread(&Session::run, this);
        } catch (...) {
            mpc::log("Schema Session worker could not start");
        }
#endif
    }

    ~Session() override
    {
        stopped_.store(true, std::memory_order_relaxed);
        if (worker_.joinable())
            worker_.join();
#ifdef SCHEMA_SESSION_ARM
        schema_session_destroy(graph_);
#endif
    }

    void saveExtraState(std::vector<uint8_t>& data) override
    {
        data.push_back(3);
#ifdef SCHEMA_SESSION_ARM
        if (getInt(Role) == 0 && graph_) {
            data.resize(1 + GraphBytes);
            const auto count = schema_session_write_state(graph_, data.data() + 1, GraphBytes);
            data.resize(1 + count);
        }
#endif
    }

    void loadExtraState(const uint8_t* data, size_t count) override
    {
#ifdef SCHEMA_SESSION_ARM
        for (auto& source : midiInputs_) source.store(0, std::memory_order_relaxed);
        midiProjectEpoch_.fetch_add(1, std::memory_order_release);
#endif
        set(Output, 0);
        set(Studio, 0);
        set(Pin, static_cast<float>(pin_));
        for (const int index : {Commit, Insert, Reorder, Remove, ApplyProperty, ApplyDmx, Browse, ApplyArtTarget, ResetArtTarget})
            set(index, 0);
        for (int index = StackFirst; index <= StackNextPage; ++index)
            set(index, 0);
        for (int index = GridFirst; index < GridShape; ++index)
            set(index, 0);
        for (int index = GridPicker; index <= GridTypeLast; ++index)
            set(index, 0);
        editRequest_.store(-1, std::memory_order_release);
        gridEdits_.store(0, std::memory_order_release);
        for (int index = GridActivityFirst; index < GridField; ++index)
            set(index, 0);
        for (int index = GridNextField; index <= GridError; ++index)
            set(index, 0);
        for (int index = GridCellExtra; index <= GridConfirmVisible; ++index)
            set(index, 0);
        for (int index = DetailClipFirst; index < ColorPresetEnd; ++index)
            set(index, 0);
        subcategory_.store(0, std::memory_order_relaxed);
        editRequest_.store(-1, std::memory_order_release);
        set(GridInspectorVisible, 1);
        gridValueEdit_.store(0, std::memory_order_release);
        {
            std::scoped_lock lock(entryMutex_);
            entryKeys_.clear();
            patchNumber_.clear();
        }
        set(GridEntryKind, 0);
        set(ScenePlace, 0);
        set(ModelMode, 0);
        set(StackFixturePicker, 0);
        set(DriverPanel, 0);
        set(DriverScope, 0);
        set(DriverMacroVisible, 0);
#ifdef SCHEMA_SESSION_ARM
        driverRangeDirty_.store(false, std::memory_order_release);
#endif
        for (int index : {PatchMonitor, PatchMonitorPage, PatchMonitorPrevious, PatchMonitorNext, PatchMonitorHasFrame})
            set(index, 0);
        for (int index : {FixtureDelete, FixtureDeleteConfirm, FixtureDeleteCancel, FixtureDeletePending})
            set(index, 0);
        set(GridMoving, 0);
        set(MacroMappingMode, 0);
        set(PadEdit, 0);
        set(PocketArm, 0);
        set(PocketLearn, 0);
        set(PocketMode, 0);
        set(PocketConnected, 0);
        set(PocketCursorCell, 0);
        set(PocketAccessoryMode, 0);
        set(PocketActionText, 0);
        set(PocketGuideSelection, 0);
        set(PocketGuideTopic, 0);
        set(PocketGuideDetail, 0);
        set(PocketPickerTarget, 0);
        set(PocketPickerOpen, 0);
        set(PocketSeamRow, 0);
        set(PocketSeamPosition, 0);
        for (int topic = 0; topic < 7; ++topic) set(PocketGuidePickFirst + topic, 0);
        for (int pad = 0; pad < 16; ++pad)
            for (int field = 0; field < 3; ++field)
                set(PocketControls + pad * 3 + field, 0);
        pocketClear_.store(true, std::memory_order_release);
        for (int index : {MacroMappingOpen, MacroMappingApply, MacroMappingClear, MacroMappingUndo, MacroMappingCancel})
            set(index, 0);
        for (int index = GridOpenEntry; index <= GridKeyLast; ++index)
            if (index == GridOpenEntry || index >= GridKeyFirst)
                set(index, 0);
        for (int index = PatchStepFirst; index <= PatchNumberKeyLast; ++index)
            set(index, 0);
        resetPatchDials_.store(true, std::memory_order_release);
        resetDials_.store(true, std::memory_order_release);
        enumDrag_.store(-1, std::memory_order_relaxed);
#ifdef SCHEMA_SESSION_ARM
        sceneDragInput_.cancel();
        set(SceneDragPreview, 0);
        set(SceneDragFixture, 0);
        if (count > 1 && (data[0] == 2 || data[0] == 3) &&
            !schema_session_read_state(graph_, data + 1, count - 1, data[0] == 2))
            mpc::log("Schema Session project graph rejected");
#else
        (void)data;
        (void)count;
#endif
        patchStatus_.store(0, std::memory_order_relaxed);
        refreshPatch_.store(true, std::memory_order_release);
        refreshTarget_.store(true, std::memory_order_release);
        refreshStack_.store(true, std::memory_order_release);
    }

    void parameterChanged(int index, float value) override
    {
        if (index >= PocketGuidePickFirst && index < PocketGuidePickFirst + 7) {
            if (value >= .5f) {
                set(PocketGuideSelection, static_cast<float>(index - PocketGuidePickFirst));
                notifyHostParameterChanged(PocketGuideSelection);
                set(index, 0);
                notifyHostParameterChanged(index);
            }
            return;
        }
        if (!pocketWorkerUpdate_ && (index == Block || index == Fixture || index == StackBlockDial || index == StackInputDial ||
            index == StackFieldDial || index == GridFieldProgress ||
            index == GridValue || index == GridEnumScrub ||
            (value >= .5f && (gridCellControl(index) >= 0 ||
                (index >= OverviewHitFirst && index < OverviewWidthFirst) ||
                (index >= CompactHitFirst && index < CompactWidthFirst) ||
                index == GridAdd || index == GridInsert || index == GridExchange || index == GridDelete)))) {
            pocketClear_.store(true, std::memory_order_release);
        }
#ifdef SCHEMA_SESSION_ARM
        if (index == SceneDragX || index == SceneDragY) {
            using Clock = std::chrono::steady_clock;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
            sceneDragInput_.position(getInt(SceneDragX), getInt(SceneDragY), static_cast<uint32_t>(ms));
            return;
        }
        if (index == SceneDragPress) {
            if (getInt(Role) == 0) sceneDragInput_.begin();
            return;
        }
        if (index == PadEdit) {
            padEpoch_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
#endif
        if ((index == StackBlockDial || index == StackInputDial) && !syncingDials_.load(std::memory_order_relaxed))
            stackDials_[index == StackInputDial].move(static_cast<int>(value));
#ifdef SCHEMA_SESSION_ARM
        if (!syncingGridProperties_.load(std::memory_order_relaxed) && getBool(MacroMappingMode)) {
            if (std::isfinite(value)) {
                if (index == GridFieldProgress && getBool(DriverMacroVisible))
                    publishPanel(MacroMappingLane, 1 + stackZoneAt(value, MacroCount));
                if (index == GridValue)
                    publishPanel(MacroMappingA, value);
                if (index == MacroMappingA || index == MacroMappingB || index == MacroMappingLane)
                    driverRangeDirty_.store(true, std::memory_order_release);
            }
            if (index == GridFieldProgress || index == GridValue || index == GridEnumScrub)
                return;
        }
#endif
        if (!syncingGridProperties_.load(std::memory_order_relaxed)) {
            if (index == GridField || index == GridInput)
                refreshField_.store(true, std::memory_order_release);
            if (index == GridFieldProgress && std::isfinite(value)) {
                const int count = getInt(GridFieldCount);
                const int field = stackZoneAt(value, count);
                if (count > 1 && field != getInt(GridField))
                    set(GridField, static_cast<float>(field));
            }
            if (index == GridEnumScrub && std::isfinite(value)) {
                const int count = getInt(GridEnumCount);
                if (count > 1) {
                    enumDrag_.store(static_cast<int>(value), std::memory_order_relaxed);
                    const int choice = stackZoneAt(value / 64.0f, count);
                    set(GridValue, static_cast<float>(choice) / (count - 1));
                }
            }
            if (index == GridValue && getInt(GridHasField) && getInt(GridPropertyKind) != ColorEntryKind && getInt(MacroMappingState) < 2) {
                const unsigned context = gridContext();
                const unsigned position = static_cast<unsigned>(std::lround(value * 4095));
                gridValueEdit_.store((1u << 26) | (context << 12) | position, std::memory_order_release);
            }
        }
        if (index >= GridMinimum && index <= GridBypass && !syncingGridProperties_.load(std::memory_order_relaxed))
            gridEdits_.fetch_or(1 << (index - GridMinimum), std::memory_order_release);
        if (index == SceneValueDial && !syncingDials_.load(std::memory_order_relaxed))
            sceneDial_.move(static_cast<int>(value));
        if (index == FixtureDial && !syncingDials_.load(std::memory_order_relaxed))
            fixtureDial_.move(static_cast<int>(value));
        if (index == PatchModelDial && !syncingDials_.load(std::memory_order_relaxed))
            patchModelDial_.move(static_cast<int>(value));
        if (index >= PatchPixelsDial && index <= PatchDmxDial && !syncingDials_.load(std::memory_order_relaxed))
            patchDials_[index - PatchPixelsDial].move(static_cast<int>(value));
        if (index >= ModelSource && index <= ModelFine && !syncingModelFields_.load(std::memory_order_relaxed))
            refreshModelFields_.store(true, std::memory_order_release);
        if (index == PatchAddress && !syncingPatchAddress_.load(std::memory_order_relaxed)) {
            const int address = static_cast<int>(value);
            set(Hundreds, address / 100);
            set(Tens, (address / 10) % 10);
            set(Ones, address % 10);
        }
        if (index == Hundreds || index == Tens || index == Ones || index == PatchModel || index == PatchPixels)
            refreshPatchDraft_.store(true, std::memory_order_release);
        if (index == SceneZoom || index == SceneX || index == SceneY || index == ScenePlace)
            refreshScene_.store(true, std::memory_order_release);
        if (index >= GridColorChannelFirst && index < GridColorSwatch)
            refreshColorDraft_.store(true, std::memory_order_release);
        if (value >= 0.5f && ((index >= PatchStepFirst && index <= PatchNumberKeyLast &&
                               index != PatchNumberTarget && index != PatchNumberDisplay) ||
                              index == GridOpenEntry || (index >= GridKeyFirst && index <= GridKeyLast) ||
                              (index >= GridColorPresetFirst && index < ColorPresetEnd))) {
            std::scoped_lock lock(entryMutex_);
            if (entryKeys_.size() < 32)
                entryKeys_.push_back(index);
        }
        if (value >= 0.5f &&
            (index == Commit || index == Insert || index == Reorder ||
             index == Remove || index == ApplyProperty || index == ApplyDmx || index == Browse ||
             index == ApplyArtTarget || index == ResetArtTarget || index == MacroMappingOpen ||
             index == DriverBreadcrumb || (index >= DriverRange && index <= DriverEndEntry) ||
             (index >= FixtureRowFirst && index <= ResetPatch) || index == SceneApply || index == SceneCancel ||
             index == BranchUndo || (index >= FixtureDelete && index <= FixtureDeleteCancel) ||
             index == PatchMonitorPrevious || index == PatchMonitorNext ||
             (index >= ModelPicker && index < ModelRowAvailable) || index == ModelSourcePrev || index == ModelSourceNext ||
             (index >= SceneHitFirst && index < SceneFrameFirst) ||
             (index >= ZoomOut && index <= FoldBranch) ||
             (index >= CompactHitFirst && index < CompactWidthFirst) ||
             (index >= MacroMappingApply && index <= MacroMappingCancel) ||
             (index >= StackFirst && index <= StackNextPage) || gridCellControl(index) >= 0 ||
             (index >= OverviewHitFirst && index < OverviewWidthFirst) ||
             (index >= GridAdd && index <= GridTypeLast) ||
             (index >= GridCategoryFirst && index < GridSelectedCategory) ||
             (index >= GridSubcategoryToggle && index < GridSubcategoryAvailable) ||
             (index >= GridEdgeFirst && index < GridEdgeAvailable) || index == GridExchange ||
             (index >= GridNextField && index <= GridDeleteCancel && index != GridMoving))) {
            editRequest_.store(index * 8 + static_cast<int>(std::lround(value)), std::memory_order_release);
        }
        if (index == Category)
            notifyHostParameterChanged(Type);
        if (index == Hundreds || index == Tens || index == Ones)
            notifyHostParameterChanged(TargetDmx);
        if (index == Range)
            notifyHostParameterChanged(Trim);
        if (index == Fixture) {
            refreshPatch_.store(true, std::memory_order_release);
            notifyHostParameterChanged(Block);
        }
        if (index == Fixture || index == Block)
            refreshStack_.store(true, std::memory_order_release);
        if (index == GridOverview)
            refreshGridView_.store(true, std::memory_order_release);
    }

    bool formatValue(int index, [[maybe_unused]] float value, std::string& out) override
    {
        if (index == PatchNumberDisplay) {
            std::scoped_lock lock(entryMutex_);
            out = patchNumber_.empty() ? "Enter digits" : patchNumber_;
            return true;
        }
        if (index == PatchPixelsDial || index == PatchDmxDial) {
            out = std::to_string(getInt(index == PatchPixelsDial ? PatchPixels : PatchAddress));
            return true;
        }
        if (index >= PatchMonitorLevelFirst && index < PatchMonitorLevelFirst + DmxMonitor::PageSize) {
            const int level = static_cast<int>(value);
            out = level == DmxMonitor::Missing ? "—" : std::to_string(level);
            return true;
        }
#ifdef SCHEMA_SESSION_ARM
        if (index == PocketAccessoryMode || index == PocketActionText || index == PocketGuideDetail ||
            (index >= PocketControls && index < PocketControls + 48)) {
            std::scoped_lock lock(pocketLabelMutex_);
            if (index == PocketAccessoryMode) out = pocketModeLabel_;
            else if (index == PocketActionText) out = pocketActionLabel_;
            else if (index == PocketGuideDetail) out = pocketGuideDetail_;
            else {
                const int field = (index - PocketControls) % 3;
                if (field != 1 && field != 2) return false;
                const auto& label = pocketLabels_[(index - PocketControls) / 3];
                out = field == 2 ? label : shortPocketLabel(label);
            }
            return true;
        }
        if (index == Fixture || index == PatchDraft || index == SceneZoom || index == CurrentDmx ||
            index == PatchModel || index == ModelTitle || index == ModelPage ||
            (index >= ModelRowFirst && index < ModelRowAvailable) ||
            (index >= FixtureRowFirst && index < FixtureRowFirst + FixtureLimit) ||
            (index >= SceneHitFirst && index < SceneFrameFirst)) {
            return formatSceneValue(index, out);
        }
        if (index == StudioAddress) {
            out = studioAddress(studioIp_.load(std::memory_order_relaxed), schema_session_web_port());
            return true;
        }
        if (index == Status) {
            const int status = editStatus_.load(std::memory_order_relaxed);
            out = status == 0 ? "Ready" : status > 0 ? "Applied" : "Edit rejected";
            return true;
        }
        if (index == ArtTargetReadout) {
            const auto ip = artTarget_.load(std::memory_order_relaxed);
            char text[16]{};
            std::snprintf(text, sizeof(text), "%u.%u.%u.%u",
                          ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
            out = ip ? text : "No Art-Net target";
            return true;
        }
        if (index >= MacroTargetsFirst && index < MacroTargetsFirst + MacroCount) {
            uint8_t label[64]{};
            schema_session_editor_label(graph_, 27, 0, 0, 0, index - MacroTargetsFirst, label, sizeof(label));
            out = reinterpret_cast<const char*>(label);
            return true;
        }
        if (index == MacroMappingOpen) {
            const int lane = assignedMacro_.load(std::memory_order_relaxed);
            out = lane == 0 ? "Drive…" : "∿ Macro " + std::to_string(lane);
            return true;
        }
        if (index == DriverBreadcrumb || index == DriverTarget || index == DriverRange || index == DriverLeafRange ||
            index == DriverMappingTarget) {
            const uint32_t kind = index == DriverBreadcrumb ? 0 : index == DriverTarget ? 3 : index == DriverMappingTarget ? 2 : 1;
            uint8_t label[128]{};
            schema_session_driver_label(graph_, getInt(Fixture), (index == DriverLeafRange ||
                (index == DriverMappingTarget && !mappingOwner_.load(std::memory_order_relaxed))) ?
                static_cast<size_t>(getInt(Block)) : SIZE_MAX, getInt(GridField), kind, label, sizeof(label));
            out = reinterpret_cast<const char*>(label);
            if (index == DriverBreadcrumb) {
                for (auto pos = out.find("∿ "); pos != std::string::npos; pos = out.find("∿ ", pos))
                    out.erase(pos, std::string_view("∿ ").size());
            }
            if (index == DriverBreadcrumb && out.size() > 31) {
                const std::string separator = " › ";
                const auto last = out.rfind(separator);
                const auto parent = last == std::string::npos || last == 0 ? std::string::npos
                    : out.rfind(separator, last - 1);
                if (parent != std::string::npos) {
                    const std::string tail = out.substr(parent + separator.size());
                    out = tail.size() <= 25 ? "… " + tail : out.substr(last + separator.size());
                }
            }
            return true;
        }
        const bool mapping = getBool(MacroMappingMode);
        if (index == MacroMappingLane || (index == GridFieldProgress && mapping)) {
            out = "Macro " + std::to_string(index == GridFieldProgress ? getInt(MacroMappingLane) : static_cast<int>(value));
            return true;
        }
        if (index == MacroMappingA || index == MacroMappingB ||
            (mapping && (index == GridValue || index == StackInputDial))) {
            if (index == GridValue) value = get(MacroMappingA);
            if (index == StackInputDial) value = get(MacroMappingB);
            char formatted[24]{};
            std::snprintf(formatted, sizeof(formatted), "%.3f", double(driverEndpoint(value)));
            out = formatted;
            return true;
        }
        if (index >= MidiRouteFirst && index < MidiRouteFirst + 16) {
            const int field = (index - MidiRouteFirst) % 8;
            if ((field == 4 || field == 5) && value < 0) {
                out = "Off";
                return true;
            }
        }
        if (index == MidiIoStatus) {
            switch (midiIoStatus_.load(std::memory_order_acquire)) {
            case AlsaMidiIo::Status::Off: out = "Off"; break;
            case AlsaMidiIo::Status::Waiting: out = "Waiting for MPC routes"; break;
            case AlsaMidiIo::Status::Ready: out = "Ports connected"; break;
            case AlsaMidiIo::Status::OutputReady: out = "Output connected"; break;
            case AlsaMidiIo::Status::InUse: out = "MIDI ports owned by another Master"; break;
            case AlsaMidiIo::Status::Unavailable: out = "ALSA MIDI unavailable"; break;
            }
            return true;
        }
        if (index == UsbDmxStatus) {
            switch (usbStatus_.load(std::memory_order_relaxed)) {
                case UsbDmxOutput::Status::Off: out = "Off"; break;
                case UsbDmxOutput::Status::Waiting: out = "Waiting for live audio"; break;
                case UsbDmxOutput::Status::NoAdapter: out = "Connect FT232R adapter"; break;
                case UsbDmxOutput::Status::MultipleAdapters: out = "Connect one adapter"; break;
                case UsbDmxOutput::Status::Unavailable: out = "Cannot open adapter"; break;
                case UsbDmxOutput::Status::Direct: out = "Sending USB-DMX"; break;
                case UsbDmxOutput::Status::LegacyRelay: out = "Using existing relay"; break;
                case UsbDmxOutput::Status::SendFailed: out = "Reconnecting adapter"; break;
                case UsbDmxOutput::Status::OwnedElsewhere: out = "Another output is active"; break;
            }
            return true;
        }
        if (index == PatchStatus) {
            switch (patchStatus_.load(std::memory_order_relaxed)) {
                case 1: out = "Patch applied"; break;
                case 2: out = "IP applied"; break;
                case 3: out = "Using SD IP"; break;
                case 4: out = "Fixture added"; break;
                case 5: out = "Position saved"; break;
                case 6: out = "Fixture deleted"; break;
                case 8: out = "Model saved"; break;
                case -2: out = "DMX channels overlap"; break;
                case -3: out = "DMX range exceeds 512"; break;
                case -4: out = "Choose an available model"; break;
                case -5: out = "Enter valid IPv4"; break;
                case -6: out = "Patch changed. Review the draft."; break;
                case -7: out = "Fixture limit or universe full"; break;
                case -8: out = "Could not delete fixture"; break;
                case -1: out = "Patch rejected"; break;
                default: out = "Ready"; break;
            }
            return true;
        }
        if (index == TargetDmx) {
            out = "DMX " + std::to_string(dmxAddress());
            return true;
        }
        if (index == Trim) {
            char value[24]{};
            std::snprintf(value, sizeof(value), "%.3f", stagedValue());
            out = value;
            return true;
        }
        if (index == GridClock) {
            const float bpm = tempo_.load(std::memory_order_relaxed);
            if (std::isfinite(bpm)) {
                char label[32]{};
                std::snprintf(label, sizeof(label), "MPC %.1f BPM", static_cast<double>(bpm));
                out = label;
            } else {
                out = "Clock 120 BPM";
            }
            return true;
        }
        if (index == GridField || index == GridValue || index == GridInput ||
            index == StackBlockDial || index == StackInputDial) {
            uint8_t label[48]{};
            const bool slot = index == GridInput || index == StackInputDial;
            const unsigned kind = index == StackBlockDial ? 17 : slot ? 21 : index == GridValue ? 20 : 19;
            const int field = getInt(slot ? GridInput : GridField);
            if (schema_session_editor_label(graph_, kind, getInt(Fixture), getInt(Block),
                                            field, 0, label, sizeof(label))) {
                out = reinterpret_cast<const char*>(label);
                return true;
            }
        }
        if (index >= GridColorChannelFirst && index < GridColorSwatch) {
            out = std::string(ColorChannelNames[index - GridColorChannelFirst]) + " " +
                std::to_string(colorByte(index));
            return true;
        }
        if (index == GridColorDraftHex) {
            const auto rgba = draftColor();
            char hex[10]{};
            if ((rgba & 255) == 255)
                std::snprintf(hex, sizeof(hex), "#%06X", rgba >> 8);
            else
                std::snprintf(hex, sizeof(hex), "#%08X", rgba);
            out = hex;
            return true;
        }
        if (index == GridEntryText) {
            std::scoped_lock lock(entryMutex_);
            out = entryText_.empty() ? "Enter a value" : entryText_;
            return true;
        }
        if (index >= GridTitleFirst && index < GridTitleFirst + 32) {
            uint8_t label[48]{};
            schema_session_editor_label(graph_, 19, getInt(Fixture), getInt(Block),
                                        index - GridTitleFirst, 0, label, sizeof(label));
            out = reinterpret_cast<const char*>(label);
            return true;
        }
        if (index >= GridCardValueFirst && index < GridFieldCursor) {
            const int line = index - GridCardValueFirst;
            if (cachedStackLabel(0, line, true, out))
                return true;
            uint8_t label[48]{};
            schema_session_editor_label(graph_, 48 + line / CardValueRows, getInt(Fixture), getInt(Block),
                                        0, line % CardValueRows, label, sizeof(label));
            out = reinterpret_cast<const char*>(label);
            return true;
        }
        if (index >= GridEnumTitleFirst && index < GridEnumVisible) {
            uint8_t label[48]{};
            schema_session_editor_label(graph_, 23, getInt(Fixture), getInt(Block), getInt(GridField),
                                        index - GridEnumTitleFirst, label, sizeof(label));
            out = reinterpret_cast<const char*>(label);
            return true;
        }
        if (index == GridFieldCount) {
            const int count = getInt(GridFieldCount);
            out = count > 0 ? std::to_string(std::min(getInt(GridField) + 1, count)) + " / " + std::to_string(count) : "";
            return true;
        }
        if (index == GridCatalogPageLabel) {
            out = std::to_string(pickerPage() + 1) + " / " +
                std::to_string(gridCatalogPages_.load(std::memory_order_relaxed));
            return true;
        }
        if (index == GridSubcategoryToggle ||
            (index >= GridSubcategoryFirst && index < GridSubcategoryAvailable)) {
            const bool filter = index == GridSubcategoryToggle;
            const auto subcategory = filter ? subcategory_.load(std::memory_order_relaxed) :
                pickerPage() * SubcategoryRows + index - GridSubcategoryFirst;
            size_t length = 0;
            const auto* label = schema_session_grid_subcategory_label(getInt(GridSelectedCategory), subcategory, &length);
            out = filter ? "Subcategory: " : "";
            out.append(label, length);
            return true;
        }
        const bool compactHit = index >= CompactHitFirst && index < CompactWidthFirst;
        if (compactHit || (index >= OverviewHitFirst && index < OverviewWidthFirst)) {
            const int cell = index - (compactHit ? CompactHitFirst : OverviewHitFirst);
            if (cachedStackLabel(compactHit ? 2 : 1, cell, false, out))
                return true;
            uint8_t label[48]{};
            schema_session_editor_label(graph_, compactHit ? 28 : 24, getInt(Fixture), getInt(Block), 0,
                                        index - (compactHit ? CompactHitFirst : OverviewHitFirst), label, sizeof(label));
            out = reinterpret_cast<const char*>(label);
            return true;
        }
        const int cell = gridCellControl(index);
        if (cell >= 0 && cachedStackLabel(0, cell, false, out))
            return true;
        const int row = index >= GridTypeFirst && index <= GridTypeLast ? index - GridTypeFirst :
                        index >= GridPathFirst && index < GridRowAvailable ? index - GridPathFirst : -1;
        if (index == Fixture || (index >= Block && index <= Type) ||
            index == Previous || index == Next ||
            (index >= StackFirst && index <= StackLast) || cell >= 0 || index == GridTitle || row >= 0) {
            uint8_t label[96]{};
            const unsigned kind = row >= 0 ? (index >= GridPathFirst ? 22 : 18) :
                index == GridTitle ? 17 : cell >= 0 ? 32 + static_cast<unsigned>(cell) :
                index >= StackFirst ? 6 + static_cast<unsigned>(index - StackFirst) :
                index == Previous ? 4 : index == Next ? 5 :
                index == Fixture ? 3 : static_cast<unsigned>(index - Block);
            const size_t candidate = row >= 0 ? gridCandidate(gridCatalogPage_.load(std::memory_order_relaxed), row)
                                            : blockCandidate();
            const int block = index == GridTitle && getInt(PocketPickerTarget) == PocketLiftInputTarget
                ? pocketLiftBlock_.load(std::memory_order_relaxed) : getInt(Block);
            if (schema_session_editor_label(graph_, kind, getInt(Fixture), block,
                                            getInt(Field), candidate, label, sizeof(label))) {
                out = reinterpret_cast<const char*>(label);
                return true;
            }
        }
#else
        (void)index;
        (void)out;
#endif
        return false;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        float peak = 0;
        float squares = 0;
        unsigned samples = 0;
        for (int channel = 0; channel < ctx.numOutputs; ++channel) {
            const float* input = ctx.inputs && channel < ctx.numInputs ? ctx.inputs[channel] : nullptr;
            float* output = ctx.outputs[channel];
            if (!input) {
                if (output)
                    std::fill_n(output, ctx.numFrames, 0.0f);
                continue;
            }
            samples += static_cast<unsigned>(ctx.numFrames);
            for (int i = 0; i < ctx.numFrames; ++i) {
                const float value = input[i];
                if (output)
                    output[i] = value;
                if (std::isfinite(value)) {
                    const float magnitude = std::min(std::abs(value), 1.0f);
                    peak = std::max(peak, magnitude);
                    squares += magnitude * magnitude;
                }
            }
        }
        const int level = host_ ? static_cast<int>(
            host_(effect_, audioMasterGetCurrentProcessLevel, 0, 0, nullptr, 0)) : 0;
        processLevel_.store(level, std::memory_order_relaxed);
        playing_.store(ctx.transport.valid && ctx.transport.playing, std::memory_order_relaxed);
#ifdef SCHEMA_SESSION_ARM
        recording_.store(ctx.transport.valid && ctx.transport.recording, std::memory_order_relaxed);
#endif
        if (level != 4) {
            const float invalid = std::numeric_limits<float>::quiet_NaN();
            if (ctx.transport.tempoValid && std::isfinite(ctx.transport.bpm) && ctx.transport.bpm > 0)
                tempo_.store(static_cast<float>(ctx.transport.bpm), std::memory_order_relaxed);
            beatPosition_.store(ctx.transport.ppqValid ? static_cast<float>(ctx.transport.ppqPos) : invalid,
                                std::memory_order_relaxed);
        }
        const auto rate = ctx.sampleRate >= 8000 && ctx.sampleRate <= 192000
            ? static_cast<uint32_t>(ctx.sampleRate) : 0;
        rate_.store(rate, std::memory_order_relaxed);
#ifdef SCHEMA_SESSION_ARM
        if (const auto tap = pcmTap_.load(std::memory_order_relaxed); tap > 0) {
            const auto* left = ctx.inputs && ctx.numInputs > 0 ? ctx.inputs[0] : nullptr;
            const auto* right = ctx.inputs && ctx.numInputs > 1 ? ctx.inputs[1] : nullptr;
            pcmSender_.capture(left, right, ctx.numFrames, rate,
                               level != 4 && ctx.transport.valid && ctx.transport.playing && getInt(Role) == tap);
        }
#endif
        if (level != 4) {
            publishPeak(peak_, peak);
            publishPeak(rms_, samples ? std::sqrt(squares / samples) : 0);
            frames_.fetch_add(static_cast<uint32_t>(ctx.numFrames), std::memory_order_release);
        }
    }

private:
    static constexpr int DetailColumns = 3, GridCells = DetailColumns * 3, GridSpanSlots = 18;
    static constexpr int OverviewColumns = 4, OverviewCells = OverviewColumns * 5, OverviewStudMasks = 34;
    static constexpr int CompactColumns = 6, CompactRows = 7, CompactCells = CompactColumns * CompactRows;
    static constexpr int CompactStudMasks = 233, MaxViewCells = CompactColumns * (CompactRows + 2);
    static constexpr int viewColumns(int level)
    {
        return level == 2 ? CompactColumns : level == 1 ? OverviewColumns : DetailColumns;
    }
    static int viewCells(int level) { return level == 2 ? CompactCells : level == 1 ? OverviewCells : GridCells; }
    static constexpr int MacroCount = 8, PickerRows = 5, SubcategoryRows = 10, CardValueRows = 3;
    static constexpr int FixtureLimit = 8, PatchBanks = 64, PatchDraftBanks = 16, PatchDraftSize = 32;
    static constexpr int ModelLimit = 131, ModelRows = 7;
    static constexpr int SceneColumns = SceneDragInput::Columns, SceneRows = SceneDragInput::Rows,
                         SceneCells = SceneColumns * SceneRows;
    static constexpr int ColorEntryKind = 5, ColorChannels = 4;
    static constexpr const char* ColorChannelNames[]{"Red", "Green", "Blue", "Alpha"};
    static constexpr std::array<uint32_t, 8> ColorPresets{
        0xff3829, 0xffae23, 0x54e23c, 0x28e6d3, 0x3778ff, 0xe548c9, 0xffffff, 0x000000,
    };

    enum { Role, Output, Route, Source, Studio, Pin, Fixture, Block, Field, Type, Value, Address, Edit, Commit,
           StudioAddress, Previous, Next, Category, Insert, Reorder, Remove, Status, Trim, Range,
           ApplyProperty, CurrentDmx, Hundreds, Tens, Ones, ApplyDmx, TargetDmx, Browse,
           StackFirst, StackLast = StackFirst + 4, StackWrap, StackPrevPage, StackNextPage,
           GridFirst, GridShape = GridFirst + 6, GridStyle = GridShape + 6,
           GridMinimum = GridStyle + 6, GridMaximum, GridBypass, GridClamp, GridTitle, GridPicker,
           GridAdd, GridInsert, GridCancel, GridTypePrevious, GridTypeNext, GridTypeFirst,
           GridTypeLast = GridTypeFirst + 4, GridActivity, GridActivityFirst,
           GridField = GridActivityFirst + 6, GridValue, GridHasField, GridInput,
           GridNextField, GridNextInput, GridMove, GridPaste, GridMoveCancel, GridMoving,
           GridDelete, GridDeleteYes, GridDeleteCancel, GridError,
           GridCellExtra, GridShapeExtra = GridCellExtra + 3, GridStyleExtra = GridShapeExtra + 3,
           GridActivityExtra = GridStyleExtra + 3, GridCategoryFirst = GridActivityExtra + 3,
           GridSelectedCategory = GridCategoryFirst + 4, GridPathFirst,
           GridRowAvailable = GridPathFirst + 5, GridEdgeFirst = GridRowAvailable + 5,
           GridEdgeAvailable = GridEdgeFirst + 4, GridPreviousAvailable = GridEdgeAvailable + 4,
           GridNextAvailable, GridCatalogPageLabel, GridFieldCount, GridFieldProgress,
           GridSpanVisible, GridSeamVisible = GridSpanVisible + 18,
           GridInspectorVisible = GridSeamVisible + 18, GridPickerVisible, GridConfirmVisible,
           StackBlockDial, StackFieldDial, StackInputDial, GridExchange,
           GridOpenEntry, GridPropertyKind, GridInputCount, GridClock,
           GridEntryKind, GridEntryText, GridKeyFirst, GridKeyLast = GridKeyFirst + 14,
           GridTitleFirst, GridCardValueFirst = GridTitleFirst + 32,
           GridFieldCursor = GridCardValueFirst + 27,
           GridEnumCount, GridEnumScrub, GridEnumCursor, GridEnumTitleFirst, GridEnumVisible = GridEnumTitleFirst + 32,
           GridSocketFirst, MacroFirst = GridSocketFirst + 9,
           PatchModel = MacroFirst + 8, PatchPixels, ArtOctetFirst, ArtTargetReadout = ArtOctetFirst + 4,
           ApplyArtTarget, PatchStatus, ResetArtTarget, GridOverview, DetailClipFirst,
           OverviewHitFirst = DetailClipFirst + GridCells, OverviewWidthFirst = OverviewHitFirst + OverviewCells,
           OverviewBodyFirst = OverviewWidthFirst + OverviewCells, OverviewStudsFirst = OverviewBodyFirst + OverviewCells,
           OverviewSocketFirst = OverviewStudsFirst + OverviewCells, OverviewClipFirst = OverviewSocketFirst + OverviewCells,
           OverviewActivityFirst = OverviewClipFirst + OverviewCells,
           DetailPeekWidthFirst = OverviewActivityFirst + OverviewCells,
           DetailPeekBodyFirst = DetailPeekWidthFirst + 2 * DetailColumns,
           OverviewPeekWidthFirst = DetailPeekBodyFirst + 2 * DetailColumns,
           OverviewPeekBodyFirst = OverviewPeekWidthFirst + 2 * OverviewColumns,
           GridSubcategoryMenu = OverviewPeekBodyFirst + 2 * OverviewColumns, GridSubcategoryToggle,
           GridSubcategoryFirst, GridSubcategoryAvailable = GridSubcategoryFirst + SubcategoryRows,
           GridColorChannelFirst = GridSubcategoryAvailable + SubcategoryRows,
           GridColorSwatch = GridColorChannelFirst + ColorChannels, GridColorDraftSwatch, GridColorDraftHex,
           GridColorPresetFirst, ColorPresetEnd = GridColorPresetFirst + ColorPresets.size(),
           UsbDmxStatus = ColorPresetEnd, GridInputMarker, MidiIo, MidiIoStatus,
           MacroMappingState, MacroMappingMode, MacroMappingOpen, MacroMappingLane, MacroMappingA, MacroMappingB,
           MacroMappingApply, MacroMappingClear, MacroMappingUndo, MacroMappingCancel, MacroMappingCanUndo, PadEdit, MidiRouteFirst, MacroTargetsFirst = MidiRouteFirst + 16,
           ZoomOut = MacroTargetsFirst + MacroCount, ZoomIn, FoldBranch, FoldState,
           CompactHitFirst, CompactWidthFirst = CompactHitFirst + CompactCells,
           CompactBodyFirst = CompactWidthFirst + CompactCells, CompactStudFirst = CompactBodyFirst + CompactCells,
           CompactSocketFirst = CompactStudFirst + CompactCells, CompactClipFirst = CompactSocketFirst + CompactCells,
           CompactActivityFirst = CompactClipFirst + CompactCells,
           CompactPeekWidthFirst = CompactActivityFirst + CompactCells,
           CompactPeekBodyFirst = CompactPeekWidthFirst + 2 * CompactColumns,
           FixtureCount = CompactPeekBodyFirst + 2 * CompactColumns,
           FixtureRowFirst, AddFixture = FixtureRowFirst + FixtureLimit, ResetPatch, PatchDraft, PatchBankFirst,
           SceneZoom = PatchBankFirst + PatchBanks, SceneX, SceneY, SceneField, SceneValueDial, ScenePlace,
           SceneApply, SceneCancel, SceneSelected, SceneHitFirst, SceneFrameFirst = SceneHitFirst + SceneCells,
           FixtureDial = SceneFrameFirst + SceneCells, FixtureVisibleFirst,
           PatchAddress = FixtureVisibleFirst + FixtureLimit, BranchUndo, BranchUndoReady, PatchPreviewFirst,
           StackFixturePicker = PatchPreviewFirst + PatchDraftBanks, FixtureDelete, FixtureDeleteConfirm,
           FixtureDeleteCancel, FixtureDeletePending, FixtureDeleteAvailable,
           PatchMonitor, PatchMonitorPage, PatchMonitorPrevious, PatchMonitorNext, PatchMonitorHasFrame,
           PatchMonitorLevelFirst, SceneDragX = PatchMonitorLevelFirst + DmxMonitor::PageSize,
           SceneDragY, SceneDragPress, SceneDragPreview, SceneDragFixture,
           ModelMode, ModelPicker, ModelClose, ModelPrevious, ModelNext, ModelNew, ModelEdit, ModelSave,
           ModelAddSlot, ModelRemoveSlot, ModelMoveUp, ModelMoveDown, ModelRowFirst,
           ModelRowAvailable = ModelRowFirst + ModelRows, ModelSelectedRow = ModelRowAvailable + ModelRows,
           ModelTitle, ModelPage, ModelSource, ModelMinimum, ModelMaximum, ModelConstant, ModelFine,
           ModelSourcePrev, ModelSourceNext, PatchModelDial, PatchPixelsDial, PatchDmxDial, PatchStepFirst,
           PatchNumberTarget = PatchStepFirst + 4, PatchNumberDisplay,
           PatchNumberOpenFirst, PatchNumberKeyFirst = PatchNumberOpenFirst + 6,
           PatchNumberKeyLast = PatchNumberKeyFirst + 12, PocketMode, PocketFirst,
           PocketArm = PocketFirst + 12, PocketLearn, PocketConnected, PocketCursorCell, PocketAccessoryMode,
           PocketActionText, PocketControls, PocketGuideSelection = PocketControls + 48,
           PocketGuideTopic, PocketGuideDetail, PocketGuidePickFirst,
           PocketPickerTarget = PocketGuidePickFirst + 7, PocketPickerOpen, PocketSeamRow, PocketSeamPosition,
           DriverPanel, DriverScope, DriverMacroVisible, DriverBreadcrumb, DriverTarget, DriverRange,
           DriverLeafRange, DriverMacro, DriverAudio, DriverCustom, DriverEnter, DriverBack, DriverConfirm,
           DriverTapFirst, DriverTapLast = DriverTapFirst + 7, DriverStartEntry, DriverEndEntry,
           DriverMappingTarget, DriverSignal };
    static constexpr int PocketPads = 12;
    static constexpr int PocketLiftInputTarget = 6;
    static constexpr unsigned LiftInputEdit = 15;
    static constexpr int FieldCursorSteps = 208;
    static_assert(GridFieldCursor - GridCardValueFirst == GridCells * CardValueRows);

    static int gridParameter(int base, int extension, int cell)
    {
        return cell < 6 ? base + cell : extension + cell - 6;
    }

    static int gridCellControl(int parameter)
    {
        if (parameter >= GridFirst && parameter < GridShape)
            return parameter - GridFirst;
        if (parameter >= GridCellExtra && parameter < GridShapeExtra)
            return parameter - GridCellExtra + 6;
        return -1;
    }
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
    static_assert(std::atomic<int>::is_always_lock_free);
    static_assert(std::atomic<float>::is_always_lock_free);

    unsigned gridContext() const
    {
        return (getInt(Fixture) << 11) | (getInt(Block) << 5) | getInt(GridField);
    }

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = u8"Schéma Session";
        info.vendor = "Schema Lab";
        info.uniqueId = MPC_FOURCC('S','c','S','s');
        info.version = 156;
        info.numInputs = 2;
        info.numOutputs = 2;
        return info;
    }

    void addPanelParam(mpc::Param parameter)
    {
        parameter.automatable = false;
        addParam(parameter);
    }

    void addGridParams(const char* prefix, const char* label, int count, int max)
    {
        for (int index = 0; index < count; ++index) {
            const auto id = std::string(prefix) + "_" + std::to_string(index);
            const auto name = std::string(label) + " " + std::to_string(index);
            addPanelParam(mpc::intParam(id.c_str(), name.c_str(), 0, max, 0));
        }
    }

    void refreshBlockLabels()
    {
        // Selection changes schedule this refresh for the worker. Pocket and
        // edit handlers can also satisfy it immediately.
        refreshStack_.exchange(false, std::memory_order_acq_rel);
        timelineCount_ = -1;
        for (const int index : {Field, Previous, Next})
            notifyHostParameterChanged(index);
        for (int index = StackFirst; index <= StackLast; ++index)
            notifyHostParameterChanged(index);
#ifdef SCHEMA_SESSION_ARM
        refreshMacroTargets();
        enumField_ = -1;
        const auto visible = schema_session_grid_step(graph_, getInt(Fixture), getInt(Block), 0);
        if (getInt(Block) != static_cast<int>(visible))
            publishPanel(Block, static_cast<float>(visible));
        notifyHostParameterChanged(GridTitle);
        if (getInt(GridPicker) && (getInt(Block) != pickerBlock_ || getInt(Fixture) != pickerFixture_))
            updatePicker(0);
        refreshGridView();
        float values[3]{0, 1, 0};
        const bool clamp = schema_session_grid_properties(graph_, getInt(Fixture), getInt(Block), values);
        syncingGridProperties_.store(true, std::memory_order_relaxed);
        for (int index = GridMinimum; index <= GridClamp; ++index) {
            const float value = index == GridClamp ? static_cast<float>(clamp) : values[index - GridMinimum];
            if (get(index) != value) {
                set(index, value);
                notifyHostParameterChanged(index);
            }
        }
        syncingGridProperties_.store(false, std::memory_order_relaxed);
        refreshGridField();
#endif
        requestDisplayUpdate();
    }

#ifdef SCHEMA_SESSION_ARM
    struct ProjectedCard {
        int block, width, body, studs, socket, clip;
        explicit ProjectedCard(int32_t packed)
            : block(packed < 0 ? -1 : packed & 63),
              width(packed < 0 ? 0 : (packed >> 6) & 7),
              body(packed < 0 ? 0 : (packed >> 9) & 7),
              studs(packed < 0 ? 0 : (packed >> 12) & 255),
              socket(packed < 0 ? 0 : (packed >> 20) & 15),
              clip(packed < 0 ? 0 : (packed >> 24) & 3)
        {}

        int edgeFrame() const { return clip == 0 ? 0 : 1 + (clip - 1) * 8 + body; }
    };

    std::array<int32_t, MaxViewCells> projectGrid(int level) const
    {
        std::array<int32_t, MaxViewCells> cards;
        schema_session_grid_view(graph_, getInt(Fixture), getInt(Block), level, cards.data());
        return cards;
    }

    bool cachedStackLabel(int level, int index, bool property, std::string& out)
    {
        const std::scoped_lock lock(stackViewMutex_);
        if (stackViewLevel_ != level || stackViewFixture_ != getInt(Fixture) || stackViewBlock_ != getInt(Block))
            return false;
        out = (property ? stackView_.values[index] : stackView_.labels[index]).data();
        return true;
    }

    void refreshGridView()
    {
        static_assert(MaxViewCells == 54 && GridCells * CardValueRows == 27);
        const int fixture = getInt(Fixture), block = getInt(Block), level = getInt(GridOverview);
        StackViewSnapshot next{}, prior{};
        schema_session_stack_view(graph_, fixture, block, level, getInt(GridInput), &next);
        bool sameLevel;
        {
            const std::scoped_lock lock(stackViewMutex_);
            sameLevel = stackViewLevel_ == level;
            prior = stackView_;
            stackView_ = next;
            stackViewLevel_ = level;
            stackViewFixture_ = fixture;
            stackViewBlock_ = block;
        }
        const auto& cards = next.cards;
        const int columns = viewColumns(level), cells = viewCells(level);
        int spanSlot = 0;
        for (int cell = 0; cell < cells; ++cell) {
            const ProjectedCard card(cards[columns + cell]);
            if (level != 0) {
                const bool compact = level == 2;
                publishPanel((compact ? CompactWidthFirst : OverviewWidthFirst) + cell, card.width);
                publishPanel((compact ? CompactBodyFirst : OverviewBodyFirst) + cell, card.body);
                publishPanel((compact ? CompactStudFirst : OverviewStudsFirst) + cell,
                             (compact ? 0 : card.body * OverviewStudMasks) + card.studs);
                publishPanel((compact ? CompactSocketFirst : OverviewSocketFirst) + cell,
                             card.body * 2 * columns + card.socket);
                publishPanel((compact ? CompactClipFirst : OverviewClipFirst) + cell, card.edgeFrame());
                if (!sameLevel || prior.labels[cell] != next.labels[cell])
                    notifyHostParameterChanged((compact ? CompactHitFirst : OverviewHitFirst) + cell);
            } else {
                publishPanel(gridParameter(GridShape, GridShapeExtra, cell), card.body);
                publishPanel(gridParameter(GridStyle, GridStyleExtra, cell), card.body * 13 + card.studs);
                publishPanel(GridSocketFirst + cell, card.body * 6 + card.socket);
                publishPanel(DetailClipFirst + cell, card.edgeFrame());
                for (int span = 1; span <= columns - cell % columns; ++span, ++spanSlot) {
                    publishPanel(GridSpanVisible + spanSlot, span == card.width);
                    publishPanel(GridSeamVisible + spanSlot, span == card.width && (card.body & 1) ? card.socket : 0);
                }
                if (!sameLevel || prior.labels[cell] != next.labels[cell])
                    notifyHostParameterChanged(gridParameter(GridFirst, GridCellExtra, cell));
                for (int row = 0; row < CardValueRows; ++row) {
                    const int line = cell * CardValueRows + row;
                    if (!sameLevel || prior.values[line] != next.values[line])
                        notifyHostParameterChanged(GridCardValueFirst + line);
                }
            }
        }
        const int peekWidth = level == 2 ? CompactPeekWidthFirst : level == 1 ? OverviewPeekWidthFirst : DetailPeekWidthFirst;
        const int peekBody = level == 2 ? CompactPeekBodyFirst : level == 1 ? OverviewPeekBodyFirst : DetailPeekBodyFirst;
        for (int index = 0; index < 2 * columns; ++index) {
            const ProjectedCard card(cards[index < columns ? index : cells + index]);
            publishPanel(peekWidth + index, card.width);
            publishPanel(peekBody + index, card.clip * 8 + card.body);
        }
        for (int edge = 0; edge < 4; ++edge)
            publishPanel(GridEdgeAvailable + edge, next.edges[edge] >= 0 ? 1.0f : 0.0f);
        refreshActivity(getBool(GridActivity));
        publishPanel(FoldState, schema_session_grid_fold(graph_, getInt(Fixture), getInt(Block), false));
        if (getInt(PocketPickerTarget) == PocketLiftInputTarget)
            refreshInputMarker();
        else
            publishInputMarker(next.marker, level);
    }

    void refreshInputMarker()
    {
        const int level = getInt(GridOverview);
        const bool lift = getInt(PocketPickerTarget) == PocketLiftInputTarget;
        const auto marker = lift ? schema_session_grid_lift_marker : schema_session_grid_input_marker;
        const int cell = marker(graph_, getInt(Fixture), getInt(Block), lift ? pickerInput_ : getInt(GridInput), level);
        publishInputMarker(cell, level);
    }

    void publishInputMarker(int cell, int level)
    {
        publishPanel(GridInputMarker, cell);
        const auto target = getInt(PocketPickerTarget);
        if (cell > 0 && (target == 1 || target == PocketLiftInputTarget)) {
            const int stride = 2 * viewColumns(level) + 3;
            publishPanel(PocketSeamPosition, (cell - 1) % stride);
            publishPanel(PocketSeamRow, 1 + (cell - 1) / stride);
        } else {
            publishPanel(PocketSeamRow, 0);
        }
    }

    void refreshMacroTargets()
    {
        for (int macro = 0; macro < MacroCount; ++macro)
            notifyHostParameterChanged(MacroTargetsFirst + macro);
    }

    void refreshSelectedCardValues()
    {
        if (getBool(GridOverview))
            return;
        const int fixture = getInt(Fixture), block = getInt(Block);
        int first = -1;
        bool cached;
        {
            const std::scoped_lock lock(stackViewMutex_);
            cached = stackViewLevel_ == 0 && stackViewFixture_ == fixture && stackViewBlock_ == block;
            if (cached) {
                for (int cell = 0; cell < GridCells; ++cell) {
                    if (ProjectedCard(stackView_.cards[DetailColumns + cell]).block == block) {
                        first = cell * CardValueRows;
                        break;
                    }
                }
            }
        }
        if (!cached) {
            refreshGridView();
            return;
        }
        if (first < 0)
            return;
        std::array<StackViewSnapshot::Label, CardValueRows> values{};
        schema_session_card_values(graph_, fixture, block, values.data());
        std::array<bool, CardValueRows> changed{};
        {
            const std::scoped_lock lock(stackViewMutex_);
            for (int row = 0; row < CardValueRows; ++row) {
                auto& visible = stackView_.values[first + row];
                changed[row] = visible != values[row];
                visible = values[row];
            }
        }
        for (int row = 0; row < CardValueRows; ++row)
            if (changed[row]) notifyHostParameterChanged(GridCardValueFirst + first + row);
    }

    void publishPanel(int parameter, float value)
    {
        if (std::abs(get(parameter) - value) <= 0.00001f)
            return;
        set(parameter, value);
        notifyHostParameterChanged(parameter);
    }

    void refreshGridField(int stepField = 0, int stepInput = 0, bool resetPosition = false)
    {
        float model[6]{};
        const int fixture = getInt(Fixture), block = getInt(Block);
        const bool changedSelection = fixture != fieldFixture_ || block != fieldBlock_;
        if (changedSelection) {
            fieldFixture_ = fixture;
            fieldBlock_ = block;
            publishPanel(GridError, 0);
        }
        const int prior = changedSelection ? 0 : getInt(GridField);
        schema_session_grid_field(graph_, fixture, block, prior, model);
        const int count = std::min(static_cast<int>(model[0]), 32);
        const bool changedCount = count != getInt(GridFieldCount);
        const int inputs = std::min(static_cast<int>(model[2]), 63);
        const int selected = !count ? 0 : stepField ? (prior + 1) % count : std::min(prior, count - 1);
        const int input = changedSelection ? inputs : stepInput ? (getInt(GridInput) + 1) % (inputs + 1) :
                          std::min(getInt(GridInput), inputs);
        if (selected != prior)
            schema_session_grid_field(graph_, fixture, block, selected, model);
        syncingGridProperties_.store(true, std::memory_order_relaxed);
        publishPanel(GridField, static_cast<float>(selected));
        const int kind = static_cast<int>(model[4]);
        pocketFloatProperty_ = kind == 1;
        publishPanel(GridPropertyKind, kind == 6 ? ColorEntryKind : kind == 5 ? 1 : kind);
        if (kind == 6) {
            uint32_t color = 0;
            uint64_t revision = 0;
            if (schema_session_grid_color(graph_, fixture, block, selected, &color, &revision))
                publishPanel(GridColorSwatch, swatchFrame(color));
        }
        float mapping[7]{};
        schema_session_grid_macro(graph_, fixture, block, selected, mapping, nullptr);
        publishPanel(MacroMappingState, mapping[0]);
        assignedMacro_.store(mapping[0] == 2 ? static_cast<int>(mapping[1]) + 1 : 0, std::memory_order_relaxed);
        notifyHostParameterChanged(MacroMappingOpen);
        notifyHostParameterChanged(DriverLeafRange);
        if (getBool(MacroMappingMode) && mappingContext_ != gridContext()) {
            publishPanel(MacroMappingMode, 0);
            resetPosition = true;
        }
        if (!getBool(MacroMappingMode))
            publishPanel(GridValue, model[1]);
        if (getBool(GridEntryKind) && entryContext_ != gridContext())
            closeEntry();
        publishPanel(GridInputCount, static_cast<float>(inputs));
        publishPanel(GridHasField, count > 0 ? 1.0f : 0.0f);
        publishPanel(GridFieldCount, static_cast<float>(count));
        // Establish a new position when navigating by buttons or opening a
        // different ruler. Knob and touch movement keep their fractional value.
        if (!getBool(MacroMappingMode) && (changedSelection || changedCount || stepField || resetPosition))
            publishPanel(GridFieldProgress, count ? (selected + 0.5f) / count : 0.5f);
        notifyHostParameterChanged(GridFieldCount);
        if (changedSelection || timelineCount_ != count) {
            timelineCount_ = count;
            for (int field = 0; field < count; ++field)
                notifyHostParameterChanged(GridTitleFirst + field);
        }
        const int availableChoices = static_cast<int>(model[5]);
        const int choices = availableChoices <= 32 ? availableChoices : 0;
        const int selectedChoice = choices > 0 ? std::clamp(static_cast<int>(std::lround(model[3])), 0, choices - 1) : 0;
        enumGoal_ = stackZoneCenter(selectedChoice, choices);
        publishPanel(GridEnumCount, static_cast<float>(choices));
        publishPanel(GridEnumVisible, choices > 0 && mapping[0] < 2);
        if (changedSelection || enumField_ != selected || enumCount_ != choices) {
            enumField_ = selected;
            enumCount_ = choices;
            enumPlayhead_.reset(enumGoal_);
            enumDrag_.store(-1, std::memory_order_relaxed);
            for (int choice = 0; choice < choices; ++choice)
                notifyHostParameterChanged(GridEnumTitleFirst + choice);
        }
        publishPanel(GridInput, static_cast<float>(input));
        refreshInputMarker();
        syncingGridProperties_.store(false, std::memory_order_relaxed);
        for (int parameter : {GridField, GridValue, GridInput})
            notifyHostParameterChanged(parameter);
    }

    void tickTimeline(StackPlayhead& playhead, std::atomic<int>& drag, int goal,
                      int slider, int cursor, int64_t now)
    {
        const int touch = drag.exchange(-1, std::memory_order_relaxed);
        const int position = playhead.update(goal, now, touch);
        if (!playhead.dragging(now)) {
            syncingGridProperties_.store(true, std::memory_order_relaxed);
            publishPanel(slider, static_cast<float>(goal));
            syncingGridProperties_.store(false, std::memory_order_relaxed);
        }
        publishPanel(cursor, static_cast<float>(position));
    }

    void runStackDials(int64_t now)
    {
        const bool reset = resetDials_.exchange(false, std::memory_order_acq_rel);
        for (const int parameter : {StackBlockDial, StackInputDial}) {
            auto& dial = stackDials_[parameter == StackInputDial];
            const bool mappingEnd = parameter == StackInputDial && getBool(MacroMappingMode);
            const int step = mappingEnd ? dial.take(now, 38) : dial.take(now);
            if (!step && !reset)
                continue;
            syncingDials_.store(true, std::memory_order_relaxed);
            if (reset)
                dial.clear();
            else
                dial.recenter();
            publishPanel(parameter, StackDial::Center);
            syncingDials_.store(false, std::memory_order_relaxed);
            if (!step || reset)
                continue;
            if (parameter == StackBlockDial && getBool(MacroMappingMode)) {
                continue;
            } else if (parameter == StackBlockDial) {
                const auto target = schema_session_grid_step(graph_, getInt(Fixture), getInt(Block), step);
                publishPanel(Block, static_cast<float>(target));
            } else if (getBool(MacroMappingMode)) {
                publishPanel(MacroMappingB, std::clamp(get(MacroMappingB) + step / 50.f, 0.f, 1.f));
            } else {
                publishPanel(GridInput, static_cast<float>(stackStep(getInt(GridInput), getInt(GridInputCount), step)));
            }
        }
    }

    void refreshActivity(bool visible)
    {
        uint8_t frames[MaxViewCells]{};
        const int level = getInt(GridOverview);
        if (visible)
            schema_session_grid_feedback(graph_, getInt(Fixture), getInt(Block), level, frames);
        const int cells = viewCells(level);
        for (int cell = 0; cell < cells; ++cell)
            publishPanel(level == 2 ? CompactActivityFirst + cell : level == 1 ? OverviewActivityFirst + cell : gridParameter(GridActivityFirst, GridActivityExtra, cell),
                         frames[cell]);
    }

    void runGridAction(int control)
    {
        const int fixture = getInt(Fixture), block = getInt(Block);
        int result = 0;
        if (control == GridNextField || control == GridNextInput) {
            refreshGridField(control == GridNextField, control == GridNextInput);
        } else if (control == GridDelete) {
            pickerBlock_ = block;
            pickerFixture_ = fixture;
            updatePicker(3);
        } else if (control == GridDeleteCancel) {
            updatePicker(0);
        } else if (control == GridDeleteYes) {
            if (getInt(GridPicker) == 3 && block == pickerBlock_ && fixture == pickerFixture_)
                result = schema_session_edit(graph_, fixture, block, 0, 0, 3, 0, 0);
            updatePicker(0);
            if (result >= 0)
                publishPanel(Block, static_cast<float>(result));
        } else {
            const int action = control == GridMove ? 1 : control == GridPaste ? 2 : control == BranchUndo ? 3 : 0;
            result = schema_session_grid_branch(graph_, fixture, block, action, getInt(GridInput));
            if (result == -2)
                publishPanel(GridMoving, 0);
            if (result >= 0) {
                publishPanel(GridMoving, action == 1 ? 1.0f : 0.0f);
                if (action == 2 || action == 3) {
                    publishPanel(Block, static_cast<float>(result));
                }
            }
        }
        publishPanel(control, 0);
        publishPanel(GridError, result < 0 ? 1.0f : 0.0f);
        if (control == GridPaste || control == GridDeleteYes || control == BranchUndo)
            refreshBlockLabels();
        else
            requestDisplayUpdate();
    }

    size_t blockCandidate() const
    {
        return schema_session_candidate(static_cast<uint32_t>(getInt(Category)), getNormalised(Type));
    }

    int dmxAddress() const
    {
        return 100 * getInt(Hundreds) + 10 * getInt(Tens) + getInt(Ones);
    }

    float stagedValue() const
    {
        constexpr float scales[] = {1, 10, 100, 1000};
        return get(Trim) * scales[getInt(Range)];
    }

    size_t gridCandidate(size_t page, int row) const
    {
        return schema_session_grid_catalog(getInt(GridSelectedCategory), subcategory_.load(std::memory_order_relaxed),
                                           page * PickerRows + row);
    }

    size_t pickerPage() const
    {
        return (getBool(GridSubcategoryMenu) ? subcategoryPage_ : gridCatalogPage_).load(std::memory_order_relaxed);
    }

    void updatePicker(int mode)
    {
        const bool browsing = mode == 1 || mode == 2 || mode == 4;
        if (!browsing) {
            const bool lifted = getInt(PocketPickerTarget) == PocketLiftInputTarget;
            publishPanel(GridSubcategoryMenu, 0);
            publishPanel(PocketPickerOpen, 0);
            publishPanel(PocketPickerTarget, 0);
            publishPanel(PocketSeamRow, 0);
            if (lifted) notifyHostParameterChanged(GridTitle);
            pocketOwnsPicker_ = false;
        }
        const bool choosingSubcategory = getBool(GridSubcategoryMenu);
        const size_t page = pickerPage();
        const size_t groups = schema_session_grid_subcategory_count(getInt(GridSelectedCategory));
        size_t pages = 1;
        if (choosingSubcategory) {
            pages = std::max(size_t{1}, (groups + SubcategoryRows - 1) / SubcategoryRows);
        } else {
            while (gridCandidate(pages, 0) != SIZE_MAX)
                ++pages;
        }
        gridCatalogPages_.store(pages, std::memory_order_relaxed);
        set(GridPicker, static_cast<float>(mode));
        notifyHostParameterChanged(GridPicker);
        publishPanel(GridInspectorVisible, mode == 0 ? 1.0f : 0.0f);
        publishPanel(GridPickerVisible, browsing);
        publishPanel(GridConfirmVisible, mode == 3 ? 1.0f : 0.0f);
        for (int row = 0; row < PickerRows; ++row) {
            publishPanel(GridRowAvailable + row, gridCandidate(page, row) != SIZE_MAX ? 1.0f : 0.0f);
            notifyHostParameterChanged(GridTypeFirst + row);
            notifyHostParameterChanged(GridPathFirst + row);
        }
        if (choosingSubcategory) {
            for (int row = 0; row < SubcategoryRows; ++row) {
                publishPanel(GridSubcategoryAvailable + row, page * SubcategoryRows + row < groups);
                notifyHostParameterChanged(GridSubcategoryFirst + row);
            }
        }
        notifyHostParameterChanged(GridSubcategoryToggle);
        publishPanel(GridPreviousAvailable, page > 0 ? 1.0f : 0.0f);
        publishPanel(GridNextAvailable, page + 1 < pages ? 1.0f : 0.0f);
        notifyHostParameterChanged(GridCatalogPageLabel);
        requestDisplayUpdate();
    }

    void runPicker(int control)
    {
        int mode = getInt(GridPicker);
        if (control == GridAdd || control == GridInsert || control == GridExchange) {
            driverPicker_ = false;
            pocketPickerEdit_ = 0;
            if (control == GridAdd && getInt(FoldState) == 2) {
                schema_session_grid_fold(graph_, getInt(Fixture), getInt(Block), true);
                refreshGridView();
            }
            pickerBlock_ = getInt(Block);
            pickerFixture_ = getInt(Fixture);
            gridCatalogPage_.store(0, std::memory_order_relaxed);
            subcategory_.store(0, std::memory_order_relaxed);
            publishPanel(GridSubcategoryMenu, 0);
            publishPanel(GridSelectedCategory, control == GridInsert ? 1.0f : 0.0f);
            pickerInput_ = getInt(GridInput);
            mode = control == GridAdd ? 1 : control == GridExchange ? 4 : 2;
        } else if (control == GridCancel) {
            if (getBool(GridSubcategoryMenu))
                publishPanel(GridSubcategoryMenu, 0);
            else
                mode = 0;
        } else if ((mode == 1 || mode == 2 || mode == 4) && pickerBlock_ == getInt(Block) && pickerFixture_ == getInt(Fixture)) {
            const bool choosingSubcategory = getBool(GridSubcategoryMenu);
            auto& activePage = choosingSubcategory ? subcategoryPage_ : gridCatalogPage_;
            const auto page = activePage.load(std::memory_order_relaxed);
            if (control >= GridCategoryFirst && control < GridSelectedCategory) {
                publishPanel(GridSelectedCategory, static_cast<float>(control - GridCategoryFirst));
                subcategory_.store(0, std::memory_order_relaxed);
                gridCatalogPage_.store(0, std::memory_order_relaxed);
                subcategoryPage_.store(0, std::memory_order_relaxed);
            } else if (control == GridSubcategoryToggle) {
                subcategoryPage_.store(subcategory_.load(std::memory_order_relaxed) / SubcategoryRows,
                                       std::memory_order_relaxed);
                publishPanel(GridSubcategoryMenu, !choosingSubcategory);
            } else if (control == GridTypePrevious && page > 0) {
                activePage.store(page - 1, std::memory_order_relaxed);
            } else if (control == GridTypeNext && page + 1 < gridCatalogPages_.load(std::memory_order_relaxed)) {
                activePage.store(page + 1, std::memory_order_relaxed);
            } else if (choosingSubcategory && control >= GridSubcategoryFirst && control < GridSubcategoryAvailable) {
                const auto group = page * SubcategoryRows + control - GridSubcategoryFirst;
                if (group < schema_session_grid_subcategory_count(getInt(GridSelectedCategory))) {
                    subcategory_.store(group, std::memory_order_relaxed);
                    gridCatalogPage_.store(0, std::memory_order_relaxed);
                    publishPanel(GridSubcategoryMenu, 0);
                }
            } else if (!choosingSubcategory && control >= GridTypeFirst && control <= GridTypeLast) {
                const auto candidate = gridCandidate(page, control - GridTypeFirst);
                const auto action = pocketOwnsPicker_ && pocketPickerEdit_ ?
                    pocketPickerEdit_ : mode == 1 ? 11 : mode == 4 ? 12 : 2;
                if (driverPicker_) {
                    const bool attached = changeDriverScope(2, candidate, driverChoiceRevision_);
                    publishPanel(GridError, !attached);
                    driverPicker_ = false;
                    updatePicker(0);
                    return;
                }
                const auto selection = schema_session_edit(graph_, pickerFixture_, pickerBlock_, pickerInput_,
                                                           candidate, action, 0, 0);
                if (selection >= 0) {
                    set(Block, static_cast<float>(selection));
                    notifyHostParameterChanged(Block);
                    mode = 0;
                    refreshStack_.store(true, std::memory_order_release);
                }
            }
        } else {
            mode = 0;
        }
        if (!mode) driverPicker_ = false;
        set(control, 0);
        notifyHostParameterChanged(control);
        updatePicker(mode);
    }

    unsigned colorByte(int parameter) const
    {
        return static_cast<unsigned>(std::lround(get(parameter) * 255));
    }

    uint32_t draftColor() const
    {
        uint32_t color = 0;
        for (int channel = 0; channel < ColorChannels; ++channel)
            color = (color << 8) | colorByte(GridColorChannelFirst + channel);
        return color;
    }

    static int swatchFrame(uint32_t color)
    {
        int frame = 0;
        for (int shift : {24, 16, 8}) {
            const auto byte = (color >> shift) & 255;
            frame = frame * 8 + static_cast<int>((byte * 7 + 127) / 255);
        }
        return frame;
    }

    void setDraftColor(uint32_t color, int channels)
    {
        for (int channel = 0; channel < channels; ++channel)
            publishPanel(GridColorChannelFirst + channel,
                         ((color >> (24 - channel * 8)) & 255) / 255.0f);
    }

    void refreshDraftColor()
    {
        publishPanel(GridColorDraftSwatch, swatchFrame(draftColor()));
        notifyHostParameterChanged(GridColorDraftHex);
    }

    void runColorEntry(int control)
    {
        if (control >= GridColorPresetFirst && control < ColorPresetEnd) {
            setDraftColor(ColorPresets[control - GridColorPresetFirst] << 8, 3);
            refreshDraftColor();
            return;
        }
        if (control != GridKeyFirst + 13)
            return;
        const bool applied = schema_session_grid_set_color(graph_, getInt(Fixture), getInt(Block),
            getInt(GridField), draftColor(), colorRevision_);
        publishPanel(GridError, applied ? 0.0f : 1.0f);
        if (applied) {
            refreshSelectedCardValues();
            closeEntry();
            refreshField_.store(true, std::memory_order_release);
        }
    }

    void closeEntry()
    {
        publishPanel(GridEntryKind, 0);
        publishPanel(GridInspectorVisible, getInt(GridPicker) == 0 ? 1.0f : 0.0f);
    }

    void runPatchNumber(int control)
    {
        if (control < PatchNumberKeyFirst) {
            if (getInt(ModelMode) || getBool(FixtureDeletePending))
                return;
            {
                std::scoped_lock lock(entryMutex_);
                patchNumber_.clear();
            }
            patchNumberFixture_ = getInt(Fixture);
            notifyHostParameterChanged(PatchNumberDisplay);
            publishPanel(PatchNumberTarget, control - PatchNumberOpenFirst + 1);
            return;
        }
        const int target = getInt(PatchNumberTarget);
        const int key = control - PatchNumberKeyFirst;
        if (!target)
            return;
        if (key == 12 || patchNumberFixture_ != getInt(Fixture)) {
            publishPanel(PatchNumberTarget, 0);
            return;
        }
        const bool patch = target <= 2;
        const int minimum = patch ? 1 : 0;
        const int maximum = patch ? 512 : 255;
        int accepted = -1;
        {
            std::scoped_lock lock(entryMutex_);
            if (key < 10) {
                if (patchNumber_.size() < 3)
                    patchNumber_ += static_cast<char>('0' + key);
            } else if (key == 10) {
                if (!patchNumber_.empty())
                    patchNumber_.pop_back();
            } else if (!patchNumber_.empty()) {
                int value = 0;
                for (char digit : patchNumber_)
                    value = value * 10 + (digit - '0');
                if (value >= minimum && value <= maximum)
                    accepted = value;
            }
        }
        if (accepted >= 0) {
            const int parameter = target == 1 ? PatchPixels : target == 2 ? PatchAddress : ArtOctetFirst + target - 3;
            publishPanel(parameter, accepted);
            publishPanel(PatchNumberTarget, 0);
        } else {
            notifyHostParameterChanged(PatchNumberDisplay);
        }
    }

    void runEntry(int control)
    {
        publishPanel(control, 0);
        if (control >= PatchStepFirst && control < PatchStepFirst + 4) {
            const int button = control - PatchStepFirst;
            stepPatchValue(button / 2, button % 2 ? 1 : -1);
            return;
        }
        if (control >= PatchNumberOpenFirst && control <= PatchNumberKeyLast) {
            runPatchNumber(control);
            return;
        }
        if (control == GridOpenEntry) {
            const int kind = getInt(GridPropertyKind);
            if (kind == 0 || kind == 3 || getInt(GridPicker) != 0 || getInt(MacroMappingState) >= 2)
                return;
            entryContext_ = gridContext();
            driverEndpointIndex_ = -1;
            if (kind == ColorEntryKind) {
                uint32_t color = 0;
                if (!schema_session_grid_color(graph_, getInt(Fixture), getInt(Block), getInt(GridField),
                                               &color, &colorRevision_))
                    return;
                setDraftColor(color, ColorChannels);
                refreshDraftColor();
            }
            {
                std::scoped_lock lock(entryMutex_);
                entryText_.clear();
            }
            publishPanel(GridError, 0);
            publishPanel(GridInspectorVisible, 0);
            publishPanel(GridEntryKind, static_cast<float>(kind));
            notifyHostParameterChanged(GridEntryText);
            return;
        }
        const int kind = getInt(GridEntryKind);
        if (kind == 0 || entryContext_ != gridContext())
            return;
        const int key = control - GridKeyFirst;
        if (key == 14) {
            publishPanel(GridError, 0);
            driverEndpointIndex_ = -1;
            closeEntry();
            return;
        }
        if (kind == ColorEntryKind) {
            runColorEntry(control);
            return;
        }
        if (kind != 1 || key == 13) {
            float value = static_cast<float>(key);
            if (kind == 1) {
                std::scoped_lock lock(entryMutex_);
                char* end = nullptr;
                const auto* start = entryText_.c_str();
                value = std::strtof(start, &end);
                if (end == start || *end != '\0' || !std::isfinite(value))
                    return;
            } else if (key >= (kind == 2 ? 2 : 3)) {
                return;
            }
            if (driverEndpointIndex_ >= 0) {
                const float low = mappingLow_.load(std::memory_order_relaxed);
                const float high = mappingHigh_.load(std::memory_order_relaxed);
                if (value < low || value > high) {
                    publishPanel(GridError, 1);
                    return;
                }
                const float normalized = (value - low) / (high - low);
                publishPanel(driverEndpointIndex_ == 0 ? MacroMappingA : MacroMappingB, normalized);
                if (driverEndpointIndex_ == 0)
                    publishPanel(GridValue, normalized);
                driverEndpointIndex_ = -1;
                closeEntry();
                return;
            }
            const bool applied = schema_session_grid_set_field(graph_, getInt(Fixture), getInt(Block),
                                                              getInt(GridField), value, true);
            publishPanel(GridError, applied ? 0.0f : 1.0f);
            if (applied) {
                refreshSelectedCardValues();
                closeEntry();
                refreshField_.store(true, std::memory_order_release);
            }
            return;
        }
        {
            std::scoped_lock lock(entryMutex_);
            if (key == 12) {
                if (!entryText_.empty())
                    entryText_.pop_back();
            } else if (key == 10) {
                if (!entryText_.empty() && entryText_.front() == '-')
                    entryText_.erase(0, 1);
                else
                    entryText_.insert(0, 1, '-');
            } else if (entryText_.size() < 14) {
                if (key <= 9)
                    entryText_ += static_cast<char>('0' + key);
                else if (key == 11 && entryText_.find('.') == std::string::npos)
                    entryText_ += '.';
            }
        }
        publishPanel(GridError, 0);
        notifyHostParameterChanged(GridEntryText);
    }

    bool formatSceneValue(int index, std::string& out)
    {
        const std::scoped_lock lock(sceneMutex_);
        if (index == PatchDraft) { out = patchDraftLabel_; return true; }
        if (index == SceneZoom) { out = getBool(SceneZoom) ? "2×" : "Fit"; return true; }
        if (index >= SceneHitFirst && index < SceneFrameFirst) {
            const int cell = index - SceneHitFirst;
            const int fixture = stageFixtures_[cell];
            out = fixture < 0 ? "" : std::to_string(fixture + 1);
            if (stageOccupancy_[cell] > 1) out += " +" + std::to_string(stageOccupancy_[cell] - 1);
            return true;
        }
        if (index == PatchModel) {
            out = getInt(PatchModel) < modelCount_ ? sceneModels_[getInt(PatchModel)].name : "Choose model";
            return true;
        }
        if (index == ModelTitle) { out = modelView_.name; return true; }
        if (index == ModelPage) { out = modelPageLabel_; return true; }
        if (index >= ModelRowFirst && index < ModelRowAvailable) {
            out = modelView_.rows[index - ModelRowFirst].label;
            return true;
        }
        const int fixture = index == Fixture || index == CurrentDmx ? getInt(Fixture) : index - FixtureRowFirst;
        out.clear();
        if (fixture >= 0 && fixture < fixtureCount_) {
            const auto& entry = sceneFixtures_[fixture];
            if (index == Fixture) {
                out = entry.name;
            } else if (index == CurrentDmx) {
                char address[27];
                std::snprintf(address, sizeof(address), "%03u-%03u  /  %u px", unsigned(entry.address),
                              unsigned(entry.address + entry.width - 1), unsigned(entry.pixels));
                out = address;
            } else {
                out = std::to_string(fixture + 1) + "  " + entry.name;
            }
        }
        return true;
    }

    int sceneDraftStatus(int& end) const
    {
        const int fixture = getInt(Fixture);
        if (fixture >= fixtureCount_) return -1;
        const int model = getInt(PatchModel);
        if (model >= modelCount_) return -4;
        const int first = dmxAddress();
        end = first + sceneModels_[model].width * getInt(PatchPixels) - 1;
        if (first < 1 || end > 512) return -3;
        for (int other = 0; other < fixtureCount_; ++other) {
            const auto& entry = sceneFixtures_[other];
            if (other != fixture && first < entry.address + entry.width && entry.address <= end)
                return -2;
        }
        return 0;
    }

    void refreshPatchDraft()
    {
        int end = 0;
        const int status = sceneDraftStatus(end);
        syncingPatchAddress_.store(true, std::memory_order_relaxed);
        publishPanel(PatchAddress, std::clamp(dmxAddress(), 1, 512));
        syncingPatchAddress_.store(false, std::memory_order_relaxed);
        char label[80]{};
        if (status == -4) std::snprintf(label, sizeof(label), "Choose an available model");
        else if (status == -3) std::snprintf(label, sizeof(label), "Outside 001–512");
        else if (status == -2) std::snprintf(label, sizeof(label), "%03d–%03d overlaps", dmxAddress(), end);
        else if (!status) std::snprintf(label, sizeof(label), "%03d–%03d  /  %d slots", dmxAddress(), end,
                                        end - dmxAddress() + 1);
        {
            const std::scoped_lock lock(sceneMutex_);
            patchDraftLabel_ = label;
        }
        notifyHostParameterChanged(PatchDraft);
        for (int bank = 0; bank < PatchDraftBanks; ++bank) {
            const int offset = bank * PatchDraftSize;
            const int first = std::max(0, dmxAddress() - 1 - offset);
            const int limit = std::min(PatchDraftSize, end - offset);
            const int frame = (status == 0 || status == -2) && first < limit
                ? first * (2 * PatchDraftSize - first + 1) / 2 + limit - first : 0;
            publishPanel(PatchPreviewFirst + bank, frame);
        }
    }

    void refreshFixturePatch(bool followSavedIdentity = true)
    {
        std::array<SceneFixture, FixtureLimit> rows{};
        std::array<SceneModel, ModelLimit> models{};
        uint64_t revision = 0;
        std::size_t modelCount = 0;
        const int count = static_cast<int>(
            schema_session_scene_inventory(graph_, rows.data(), &revision, models.data(), &modelCount));
        const int requested = getInt(Fixture);
        int fixture = std::clamp(requested, 0, std::max(0, count - 1));
        if (count && followSavedIdentity && requested == patchFixture_) {
            const auto found = std::find_if(rows.begin(), rows.begin() + count,
                [&](const SceneFixture& row) { return row.key == patchFixtureKey_; });
            if (found != rows.begin() + count) fixture = static_cast<int>(found - rows.begin());
        }
        const auto& row = rows[fixture];
        const bool changed = patchFixture_ != fixture || patchFixtureKey_ != row.key;
        {
            const std::scoped_lock lock(sceneMutex_);
            sceneFixtures_ = rows;
            fixtureCount_ = count;
            sceneModels_ = models;
            modelCount_ = static_cast<int>(modelCount);
        }
        if (requested != fixture) publishPanel(Fixture, static_cast<float>(fixture));
        if (changed) {
            if (getBool(PatchMonitor))
                publishPanel(PatchMonitorPage, std::max(0, (int(row.address) - 1) / DmxMonitor::PageSize));
            publishPanel(FixtureDeletePending, 0);
            schema_session_grid_branch(graph_, fixture, 0, 0, 0);
            publishPanel(GridMoving, 0);
        }
        publishPanel(ScenePlace, 0);
        publishPanel(SceneX, row.x);
        publishPanel(SceneY, row.y);
        publishPanel(Hundreds, row.address / 100);
        publishPanel(Tens, (row.address / 10) % 10);
        publishPanel(Ones, row.address % 10);
        publishPanel(PatchModel, row.model);
        notifyHostParameterChanged(PatchModel);
        publishPanel(PatchPixels, std::max(1, int(row.pixels)));
        patchFixture_ = fixture;
        patchFixtureKey_ = row.key;
        patchRevision_ = revision;
        publishPanel(FixtureCount, count);
        publishPanel(FixtureDeleteAvailable, count > 1);
        for (int index = 0; index < FixtureLimit; ++index)
            publishPanel(FixtureVisibleFirst + index, index < count);
        notifyHostParameterChanged(Fixture);
        notifyHostParameterChanged(CurrentDmx);
        std::array<int, PatchBanks> banks{};
        for (int index = 0; index < count; ++index) {
            const auto& entry = rows[index];
            for (int channel = entry.address - 1; channel >= 0 && channel < entry.address + entry.width - 1; ++channel)
                banks[channel / 8] |= 1 << (7 - channel % 8);
            notifyHostParameterChanged(FixtureRowFirst + index);
        }
        for (int bank = 0; bank < PatchBanks; ++bank)
            publishPanel(PatchBankFirst + bank, banks[bank]);
        refreshPatchDraft();
        refreshScene_.store(true, std::memory_order_release);
    }

    std::array<int, 2> sceneOrigin() const
    {
        const auto& selected = sceneFixtures_[getInt(Fixture)];
        return getBool(SceneZoom)
            ? std::array<int, 2>{std::clamp(int(selected.x) - 2, 0, 4), std::clamp(int(selected.y) - 1, 0, 2)}
            : std::array<int, 2>{0, 0};
    }

    void refreshStage(const uint8_t* frame, bool layoutChanged)
    {
        const int selected = getInt(Fixture);
        if (selected >= fixtureCount_) return;
        const int scale = getBool(SceneZoom) ? 2 : 1;
        const auto origin = sceneOrigin();
        const auto marker = [&](int x, int y) {
            x = (x - origin[0]) * scale;
            y = (y - origin[1]) * scale;
            return x >= 0 && x < SceneColumns && y >= 0 && y < SceneRows ? y * SceneColumns + x : -1;
        };
        std::array<int, SceneCells> fixtures, occupancy{};
        fixtures.fill(-1);
        for (int i = 0; i < fixtureCount_; ++i) {
            const auto& row = sceneFixtures_[i];
            const int cell = marker(row.x, row.y);
            if (cell < 0) continue;
            ++occupancy[cell];
            if (fixtures[cell] < 0 || i == selected) fixtures[cell] = i;
        }
        if (layoutChanged) {
            {
                const std::scoped_lock lock(sceneMutex_);
                stageFixtures_ = fixtures;
                stageOccupancy_ = occupancy;
            }
            const auto& row = sceneFixtures_[selected];
            publishPanel(SceneSelected, marker(getBool(ScenePlace) ? getInt(SceneX) : row.x,
                                               getBool(ScenePlace) ? getInt(SceneY) : row.y) + 1);
            for (int cell = 0; cell < SceneCells; ++cell)
                notifyHostParameterChanged(SceneHitFirst + cell);
        }
        for (int cell = 0; cell < SceneCells; ++cell) {
            const int fixture = fixtures[cell];
            int state = 0;
            if (fixture >= 0) {
                const auto& row = sceneFixtures_[fixture];
                const auto* pixel = frame && row.address && row.width ? frame + row.address - 1 : nullptr;
                const int width = row.width / std::max(1, int(row.pixels));
                const bool colored = (row.model == 1 || row.model == 2) && width >= 3 && pixel;
                const int white = pixel && row.model == 2 && width >= 4 ? pixel[3] : 0;
                const int level = colored ? std::max({int(pixel[0]), int(pixel[1]), int(pixel[2]), white})
                                          : pixel ? int(pixel[0]) : 0;
                const int hue = colored && level ?
                    ((pixel[0] + white > level / 2 ? 4 : 0) | (pixel[1] + white > level / 2 ? 2 : 0) |
                      (pixel[2] + white > level / 2 ? 1 : 0)) : 7;
                state = 1 + hue * 4 + (level ? 1 + (level - 1) * 3 / 255 : 0);
            }
            publishPanel(SceneFrameFirst + cell, state);
        }
    }

    void runFixtureDelete(int control)
    {
        publishPanel(control, 0);
        const int selected = getInt(Fixture);
        int status = 0;
        if (control == FixtureDelete) {
            std::array<SceneFixture, FixtureLimit> rows{};
            uint64_t revision = 0;
            const auto count = schema_session_scene_inventory(graph_, rows.data(), &revision, nullptr, nullptr);
            if (count > 1 && static_cast<size_t>(selected) < count &&
                selected == patchFixture_ && rows[selected].key == patchFixtureKey_) {
                deleteFixture_ = selected;
                deleteRevision_ = revision;
                publishPanel(FixtureDeletePending, 1);
            } else {
                status = -6;
            }
        } else if (getBool(FixtureDeletePending)) {
            publishPanel(FixtureDeletePending, 0);
            if (control == FixtureDeleteConfirm) {
                const int next = selected == deleteFixture_
                    ? schema_session_scene_remove(graph_, selected, deleteRevision_) : -6;
                if (next >= 0) {
                    publishPanel(Fixture, next);
                    publishPanel(Block, 0);
                    refreshFixturePatch(false);
                    refreshStack_.store(true, std::memory_order_release);
                    status = 6;
                } else {
                    refreshFixturePatch();
                    status = next;
                }
            }
        }
        if (status) {
            patchStatus_.store(status, std::memory_order_relaxed);
            notifyHostParameterChanged(PatchStatus);
        }
        requestDisplayUpdate();
    }

    void runSceneEdit(int control)
    {
        const int selected = getInt(Fixture);
        int status = 0;
        if (control >= FixtureRowFirst && control < FixtureRowFirst + FixtureLimit) {
            if (control - FixtureRowFirst < fixtureCount_) {
                publishPanel(Fixture, control - FixtureRowFirst);
                publishPanel(StackFixturePicker, 0);
                publishPanel(FixtureDeletePending, 0);
            }
        } else if (control == ResetPatch || control == SceneCancel) {
            refreshFixturePatch();
        } else if (control == AddFixture) {
            // Add allocates from the current patch and does not apply the draft.
            const int added = schema_session_scene_add(graph_);
            if (added >= 0) {
                publishPanel(Fixture, added);
                refreshFixturePatch(false);
                status = 4;
            } else status = added;
        } else if (control == SceneApply && getBool(ScenePlace)) {
            if (schema_session_scene_place(graph_, selected, getInt(SceneX), getInt(SceneY), patchRevision_)) {
                refreshFixturePatch();
                status = 5;
            } else status = -6;
        } else if (control >= SceneHitFirst && control < SceneFrameFirst) {
            const int cell = control - SceneHitFirst;
            if (getBool(ScenePlace)) {
                const int x = cell % SceneColumns, y = cell / SceneColumns;
                const int scale = getBool(SceneZoom) ? 2 : 1;
                const auto origin = sceneOrigin();
                if (x % scale == 0 && y % scale == 0) {
                    publishPanel(SceneX, x / scale + origin[0]);
                    publishPanel(SceneY, y / scale + origin[1]);
                    runSceneEdit(SceneApply);
                }
            } else if (stageFixtures_[cell] >= 0) {
                const auto origin = sceneOrigin();
                const int scale = getBool(SceneZoom) ? 2 : 1;
                int next = stageFixtures_[cell];
                if (next == selected && stageOccupancy_[cell] > 1) {
                    for (int step = 1; step < fixtureCount_; ++step) {
                        const int index = (selected + step) % fixtureCount_;
                        const auto& row = sceneFixtures_[index];
                        if ((row.x - origin[0]) * scale == cell % SceneColumns &&
                            (row.y - origin[1]) * scale == cell / SceneColumns) { next = index; break; }
                    }
                }
                publishPanel(Fixture, next);
            }
        }
        if (getInt(Fixture) != selected)
            publishPanel(Block, 0);
        if (status) {
            patchStatus_.store(status, std::memory_order_relaxed);
            notifyHostParameterChanged(PatchStatus);
        }
        publishPanel(control, 0);
        requestDisplayUpdate();
    }

    void runSceneDrag()
    {
        const bool placing = getBool(ScenePlace);
        const int start = sceneDragInput_.takeStart();
        if (start >= 0) {
            const int fixture = placing ? getInt(Fixture) : stageFixtures_[start];
            stageDrag_ = {fixture, start, getInt(Fixture), getBool(SceneZoom), placing, patchRevision_};
        }
        if (stageDrag_.fixture < 0 || stageDrag_.placing != placing || stageDrag_.zoom != getBool(SceneZoom) ||
            stageDrag_.viewportFixture != getInt(Fixture) || stageDrag_.revision != patchRevision_) {
            if (stageDrag_.fixture >= 0) sceneDragInput_.cancel();
            stageDrag_ = {};
        }
        const auto snap = [&](int cell) {
            if (cell < 0 || !stageDrag_.zoom) return cell;
            const int x = (cell % SceneColumns + 1) / 2 * 2;
            const int y = (cell / SceneColumns + 1) / 2 * 2;
            return y * SceneColumns + x;
        };
        const int end = sceneDragInput_.takeEnd();
        if (stageDrag_.fixture >= 0 && end != SceneDragInput::NoEvent) {
            const int target = snap(end);
            if (target >= 0 && (placing || target == stageDrag_.source)) {
                runSceneEdit(SceneHitFirst + target);
            } else if (target >= 0) {
                const auto origin = sceneOrigin();
                const int scale = stageDrag_.zoom ? 2 : 1;
                const int x = target % SceneColumns / scale + origin[0];
                const int y = target / SceneColumns / scale + origin[1];
                const int fixture = stageDrag_.fixture;
                const bool moved = schema_session_scene_place(graph_, fixture, x, y, stageDrag_.revision);
                if (moved) {
                    if (getInt(Fixture) != fixture) publishPanel(Block, 0);
                    publishPanel(Fixture, fixture);
                }
                refreshFixturePatch(false);
                patchStatus_.store(moved ? 5 : -6, std::memory_order_relaxed);
                notifyHostParameterChanged(PatchStatus);
            }
            stageDrag_ = {};
        }
        const int target = stageDrag_.fixture >= 0 ? snap(sceneDragInput_.previewCell()) : -1;
        publishPanel(SceneDragFixture, stageDrag_.fixture + 1);
        publishPanel(SceneDragPreview, target >= 0 && target != stageDrag_.source ? target + 1 : 0);
    }

    void stepPatchValue(int lane, int direction)
    {
        if (getInt(ModelMode) || getBool(FixtureDeletePending) || getInt(PatchNumberTarget)) return;
        const int parameter = lane == 0 ? PatchPixels : PatchAddress;
        publishPanel(parameter, std::clamp(getInt(parameter) + direction, 1, 512));
    }

    void runPatchDials(int64_t now)
    {
        const bool reset = resetPatchDials_.exchange(false, std::memory_order_acq_rel);
        for (int lane = 0; lane < static_cast<int>(patchDials_.size()); ++lane) {
            auto& dial = patchDials_[lane];
            if (reset) dial.clear();
            const int step = reset ? 0 : dial.take(now);
            if (!step && !reset) continue;
            syncingDials_.store(true, std::memory_order_relaxed);
            dial.recenter();
            publishPanel(PatchPixelsDial + lane, StackDial::Center);
            syncingDials_.store(false, std::memory_order_relaxed);
            if (step) stepPatchValue(lane, step);
        }
    }

    void runSceneDials(int64_t now)
    {
        for (const int parameter : {FixtureDial, SceneValueDial, PatchModelDial}) {
            auto& dial = parameter == FixtureDial ? fixtureDial_ : parameter == SceneValueDial ? sceneDial_ : patchModelDial_;
            const int step = dial.take(now);
            if (!step) continue;
            syncingDials_.store(true, std::memory_order_relaxed);
            dial.recenter();
            publishPanel(parameter, StackDial::Center);
            syncingDials_.store(false, std::memory_order_relaxed);
            if (parameter == FixtureDial && fixtureCount_ > 0) {
                const int selected = getInt(Fixture);
                const int next = stackStep(selected, fixtureCount_ - 1, step);
                if (selected != next) {
                    publishPanel(Fixture, next);
                    publishPanel(Block, 0);
                }
            } else if (parameter == PatchModelDial) {
                if (getInt(ModelMode) == 2)
                    publishPanel(ModelSource, stackStep(getInt(ModelSource), 11, step));
                else if (!getInt(ModelMode) && modelCount_)
                    publishPanel(PatchModel, stackStep(getInt(PatchModel), modelCount_ - 1, step));
            } else if (parameter == SceneValueDial && getBool(ScenePlace)) {
                const bool vertical = getBool(SceneField);
                const int axis = vertical ? SceneY : SceneX;
                publishPanel(axis, stackStep(getInt(axis), (vertical ? SceneRows : SceneColumns) - 1, step));
            }
        }
    }

    void refreshArtTarget()
    {
        const auto saved = schema_session_artnet_target(graph_);
        const auto ip = saved ? saved : fileArtTarget_;
        artTarget_.store(ip, std::memory_order_relaxed);
        for (int octet = 0; octet < 4; ++octet)
            publishPanel(ArtOctetFirst + octet, static_cast<float>((ip >> (24 - octet * 8)) & 255));
        notifyHostParameterChanged(ArtTargetReadout);
    }

    bool refreshModelPanel(bool loadFields = true)
    {
        const int mode = getInt(ModelMode);
        ModelView view{};
        const int selected = mode == 1 ? getInt(PatchModel) : modelSlot_;
        if (mode == 1) {
            view.count = static_cast<uint16_t>(modelCount_);
            const int start = modelPage_ * ModelRows;
            std::snprintf(view.name, sizeof(view.name), "Select fixture model");
            for (int row = 0; row < ModelRows && start + row < modelCount_; ++row) {
                const auto& model = sceneModels_[start + row];
                int length = static_cast<int>(std::min(std::strlen(model.name), std::size_t{43}));
                while (length > 0 && (static_cast<unsigned char>(model.name[length]) & 0xc0) == 0x80)
                    --length;
                std::snprintf(view.rows[row].label, sizeof(view.rows[row].label), "%.*s  ·  %u ch",
                              length, model.name, unsigned(model.width));
            }
        } else if (!schema_session_model_view(graph_, modelPage_, &view)) {
            return false;
        }
        const int pageCount = std::max(1, (view.count + ModelRows - 1) / ModelRows);
        const int start = modelPage_ * ModelRows;
        const int row = selected - start;
        {
            const std::scoped_lock lock(sceneMutex_);
            modelView_ = view;
            modelPageLabel_ = std::to_string(modelPage_ + 1) + " / " + std::to_string(pageCount);
        }
        for (int i = 0; i < ModelRows; ++i) {
            publishPanel(ModelRowAvailable + i, start + i < view.count);
            notifyHostParameterChanged(ModelRowFirst + i);
        }
        publishPanel(ModelSelectedRow, row >= 0 && row < ModelRows ? row + 1 : 0);
        if (mode == 2 && loadFields && row >= 0 && row < ModelRows) {
            const auto& slot = view.rows[row];
            syncingModelFields_.store(true, std::memory_order_relaxed);
            publishPanel(ModelSource, slot.source);
            publishPanel(ModelMinimum, slot.min);
            publishPanel(ModelMaximum, slot.max);
            publishPanel(ModelConstant, slot.constant);
            publishPanel(ModelFine, slot.fine);
            syncingModelFields_.store(false, std::memory_order_relaxed);
        }
        notifyHostParameterChanged(ModelTitle);
        notifyHostParameterChanged(ModelPage);
        requestDisplayUpdate();
        return true;
    }

    void storeModelFields()
    {
        const std::array<uint8_t, 5> fields{
            static_cast<uint8_t>(getInt(ModelSource)), static_cast<uint8_t>(getInt(ModelMinimum)),
            static_cast<uint8_t>(getInt(ModelMaximum)), static_cast<uint8_t>(getInt(ModelConstant)),
            static_cast<uint8_t>(getInt(ModelFine)),
        };
        schema_session_model_change(graph_, modelSlot_, 0, fields.data());
    }

    void runModelEdit(int control)
    {
        publishPanel(control, 0);
        const int mode = getInt(ModelMode);
        int status = 0;
        if (control == ModelPicker) {
            if (!modelCount_) return;
            modelPage_ = std::min(getInt(PatchModel), modelCount_ - 1) / ModelRows;
            modelPickerRevision_ = patchRevision_;
            publishPanel(ModelMode, 1);
        } else if (control == ModelNew || control == ModelEdit) {
            if (!modelCount_) return;
            const int current = std::min(getInt(PatchModel), modelCount_ - 1);
            if (!schema_session_model_open(graph_, current, control == ModelNew)) {
                patchStatus_.store(-1, std::memory_order_relaxed);
                notifyHostParameterChanged(PatchStatus);
                return;
            }
            modelPage_ = modelSlot_ = 0;
            publishPanel(ModelMode, 2);
        } else if (control == ModelClose) {
            if (mode == 2) schema_session_model_cancel(graph_);
            publishPanel(ModelMode, 0);
            return;
        } else if (mode == 1 && modelPickerRevision_ != patchRevision_) {
            publishPanel(ModelMode, 0);
            status = -6;
        } else if (control >= ModelRowFirst && control < ModelRowAvailable) {
            const int row = modelPage_ * ModelRows + control - ModelRowFirst;
            if (row >= modelView_.count) return;
            if (mode == 1) {
                publishPanel(PatchModel, row);
                publishPanel(ModelMode, 0);
                refreshPatchDraft();
                return;
            }
            if (mode == 2) {
                storeModelFields();
                modelSlot_ = row;
            }
        } else if (mode == 2 && (control == ModelSourcePrev || control == ModelSourceNext)) {
            publishPanel(ModelSource, stackStep(getInt(ModelSource), 11, control == ModelSourceNext ? 1 : -1));
            storeModelFields();
            refreshModelPanel(false);
            return;
        } else if (control == ModelPrevious || control == ModelNext) {
            if (!mode) return;
            if (mode == 2) storeModelFields();
            const int last = std::max(0, (modelView_.count - 1) / ModelRows);
            modelPage_ = std::clamp(modelPage_ + (control == ModelNext ? 1 : -1), 0, last);
            if (mode == 2) modelSlot_ = modelPage_ * ModelRows;
        } else if (mode == 2) {
            storeModelFields();
            if (control == ModelSave) {
                const int saved = schema_session_model_save(graph_);
                status = saved >= 3 ? 8 : saved;
                if (saved >= 3) {
                    publishPanel(ModelMode, 0);
                    refreshFixturePatch();
                    publishPanel(PatchModel, saved);
                    refreshPatchDraft();
                }
            } else {
                const auto action = static_cast<uint32_t>(control - ModelAddSlot + 1);
                if (schema_session_model_change(graph_, modelSlot_, action, nullptr)) {
                    if (control == ModelAddSlot || control == ModelMoveDown) ++modelSlot_;
                    else if (control == ModelMoveUp) --modelSlot_;
                    else if (control == ModelRemoveSlot) modelSlot_ = std::min(modelSlot_, modelView_.count - 2);
                    modelPage_ = modelSlot_ / ModelRows;
                }
            }
        }
        if (status) {
            patchStatus_.store(status, std::memory_order_relaxed);
            notifyHostParameterChanged(PatchStatus);
        }
        if (getInt(ModelMode)) refreshModelPanel();
    }

    void runPatchEdit(int control)
    {
        int status = -1;
        if (control == ApplyDmx) {
            const int fixture = getInt(Fixture);
            if (fixture == patchFixture_ && !getInt(ModelMode)) {
                status = schema_session_set_fixture_patch(graph_, fixture, static_cast<uint16_t>(dmxAddress()),
                    static_cast<uint16_t>(getInt(PatchModel)), getInt(PatchPixels), patchRevision_);
                if (status == 1)
                    refreshFixturePatch();
            }
        } else {
            uint32_t ip = 0;
            for (int octet = 0; octet < 4; ++octet)
                ip = (ip << 8) | static_cast<uint32_t>(getInt(ArtOctetFirst + octet));
            const bool reset = control == ResetArtTarget;
            if ((reset || ip != 0) && schema_session_set_artnet_target(graph_, reset ? 0 : ip)) {
                status = reset ? 3 : 2;
                refreshArtTarget();
            } else {
                status = -5;
            }
        }
        patchStatus_.store(status, std::memory_order_relaxed);
        notifyHostParameterChanged(PatchStatus);
        publishPanel(control, 0);
        requestDisplayUpdate();
    }

    float driverEndpoint(float normalized) const
    {
        const float low = mappingLow_.load(std::memory_order_relaxed);
        const float high = mappingHigh_.load(std::memory_order_relaxed);
        return low + std::clamp(normalized, 0.f, 1.f) * (high - low);
    }

    void refreshDriverScope()
    {
        uint8_t text[128]{};
        const bool active = schema_session_driver_label(graph_, getInt(Fixture), 0, 0, 0, text, sizeof(text));
        publishPanel(DriverScope, active);
        for (const int parameter : {DriverBreadcrumb, DriverRange, DriverTarget})
            notifyHostParameterChanged(parameter);
    }

    bool changeDriverScope(uint32_t action, size_t choice = 0, uint64_t revision = 0)
    {
        size_t selected[2]{};
        if (!schema_session_driver_command(graph_, getInt(Fixture), getInt(Block), getInt(GridField),
                                           action, choice, revision, selected))
            return false;
        gridValueEdit_.store(0, std::memory_order_release);
        driverRangeDirty_.store(false, std::memory_order_release);
        driverCommitAt_ = {};
        publishPanel(DriverPanel, 0);
        publishPanel(MacroMappingMode, 0);
        publishPanel(GridMoving, 0);
        resetDials_.store(true, std::memory_order_release);
        publishPanel(Block, static_cast<float>(selected[0]));
        refreshDriverScope();
        refreshBlockLabels();
        publishPanel(GridField, static_cast<float>(selected[1]));
        refreshGridField(0, 0, true);
        if (pocketMode_ == pocket::PanelMode::Author)
            updatePocketCursor(-3);
        return true;
    }

    void openDriverRange(bool owner, bool draft = false)
    {
        const auto block = owner ? SIZE_MAX : static_cast<size_t>(getInt(Block));
        float mapping[7]{};
        schema_session_grid_macro(graph_, getInt(Fixture), block, getInt(GridField), mapping, &mappingRevision_);
        if (mapping[0] < 1 || mapping[0] > 3 || mapping[5] <= mapping[4])
            return;
        mappingOwner_ = owner;
        mappingContext_ = gridContext();
        mappingState_ = static_cast<int>(mapping[0]);
        mappingDraft_ = draft;
        pocketRangeLearn_ = false;
        pocketRangeEnd_ = 0;
        driverCommitAt_ = {};
        driverRangeDirty_.store(false, std::memory_order_release);
        mappingLow_ = mapping[4];
        mappingHigh_ = mapping[5];
        const auto normalized = [&](float value) { return std::clamp((value - mapping[4]) / (mapping[5] - mapping[4]), 0.f, 1.f); };
        syncingGridProperties_.store(true, std::memory_order_relaxed);
        publishPanel(DriverPanel, 0);
        publishPanel(DriverMacroVisible, mappingState_ <= 2);
        publishPanel(MacroMappingCanUndo, mapping[6]);
        publishPanel(MacroMappingLane, mapping[1] + 1);
        publishPanel(MacroMappingA, normalized(mapping[2]));
        publishPanel(MacroMappingB, normalized(mapping[3]));
        publishPanel(GridError, 0);
        publishPanel(MacroMappingMode, 1);
        if (getBool(DriverMacroVisible))
            publishPanel(GridFieldProgress, (getInt(MacroMappingLane) - .5f) / MacroCount);
        publishPanel(GridValue, get(MacroMappingA));
        publishPanel(DriverSignal, 0);
        notifyHostParameterChanged(DriverMappingTarget);
        notifyHostParameterChanged(DriverTarget);
        syncingGridProperties_.store(false, std::memory_order_relaxed);
    }

    bool commitDriverRange(int action)
    {
        if (mappingContext_ != gridContext())
            return false;
        const auto block = mappingOwner_ ? SIZE_MAX : static_cast<size_t>(getInt(Block));
        const bool applied = schema_session_grid_edit_macro(graph_, getInt(Fixture), block, getInt(GridField),
            action, getInt(MacroMappingLane) - 1, driverEndpoint(get(MacroMappingA)), driverEndpoint(get(MacroMappingB)),
            mappingRevision_);
        publishPanel(GridError, !applied);
        if (applied) {
            float mapping[7]{};
            schema_session_grid_macro(graph_, getInt(Fixture), block, getInt(GridField), mapping, &mappingRevision_);
            mappingState_ = static_cast<int>(mapping[0]);
            refreshDriverScope();
            notifyHostParameterChanged(DriverLeafRange);
            if (action != 3) refreshMacroTargets();
        }
        return applied;
    }

    void runMacroMapping(int control)
    {
        publishPanel(control, 0);
        if (control == MacroMappingOpen || control == DriverLeafRange || control == DriverRange) {
            if (control == MacroMappingOpen && getInt(MacroMappingState) == 1) {
                float mapping[7]{};
                schema_session_grid_macro(graph_, getInt(Fixture), getInt(Block), getInt(GridField), mapping,
                                          &driverChoiceRevision_);
                publishPanel(MacroMappingCanUndo, mapping[6]);
                driverChoiceContext_ = gridContext();
                publishPanel(DriverPanel, 1);
            } else {
                openDriverRange(control == DriverRange);
            }
            return;
        }
        if (control == MacroMappingUndo && !getBool(MacroMappingMode) && getInt(DriverPanel) == 1) {
            const bool applied = schema_session_grid_edit_macro(graph_, getInt(Fixture), getInt(Block),
                getInt(GridField), 2, 0, 0, 0, driverChoiceRevision_);
            publishPanel(GridError, !applied);
            if (applied) {
                publishPanel(DriverPanel, 0);
                refreshGridField(0, 0, true);
                refreshMacroTargets();
            }
            return;
        }
        if (!getBool(MacroMappingMode)) return;
        if (control == MacroMappingClear) {
            publishPanel(DriverPanel, 3);
            return;
        }
        if (control == MacroMappingCancel && !mappingDraft_ &&
            (driverRangeDirty_.exchange(false, std::memory_order_acq_rel) || driverCommitAt_ != std::chrono::steady_clock::time_point{}))
            commitDriverRange(mappingState_ == 2 ? 0 : 3);
        const bool accepted = control == MacroMappingCancel ||
            (control == MacroMappingApply && commitDriverRange(mappingState_ <= 2 ? 0 : 3)) ||
            (control == MacroMappingUndo && commitDriverRange(2));
        if (accepted) {
            publishPanel(MacroMappingMode, 0);
            driverRangeDirty_.store(false, std::memory_order_release);
            driverCommitAt_ = {};
            refreshGridField(0, 0, true);
            refreshSelectedCardValues();
        }
        requestDisplayUpdate();
    }

    void runDriverControl(int control)
    {
        publishPanel(control, 0);
        if (control == DriverStartEntry || control == DriverEndEntry) {
            if (!getBool(MacroMappingMode) || getInt(DriverPanel)) return;
            driverEndpointIndex_ = control == DriverEndEntry ? 1 : 0;
            entryContext_ = gridContext();
            {
                std::scoped_lock lock(entryMutex_);
                entryText_.clear();
            }
            publishPanel(GridError, 0);
            publishPanel(GridInspectorVisible, 0);
            publishPanel(GridEntryKind, 1);
            notifyHostParameterChanged(GridEntryText);
        } else if (control == DriverBreadcrumb) {
            changeDriverScope(1);
        } else if (control == DriverBack) {
            publishPanel(DriverPanel, getInt(DriverPanel) == 2 ? 1 : 0);
        } else if (control == DriverEnter) {
            if (mappingOwner_) runMacroMapping(MacroMappingCancel);
            else changeDriverScope(0);
        } else if (control == DriverConfirm) {
            if (getInt(DriverPanel) == 3 && commitDriverRange(1)) {
                publishPanel(DriverPanel, 0);
                publishPanel(MacroMappingMode, 0);
                if (mappingOwner_) changeDriverScope(1);
                refreshGridField(0, 0, true);
            }
        } else if (driverChoiceContext_ == gridContext() && getInt(DriverPanel)) {
            if (control == DriverMacro) {
                openDriverRange(false, true);
            } else if (control == DriverAudio) {
                publishPanel(DriverPanel, 2);
            } else if (control >= DriverTapFirst && control <= DriverTapLast) {
                if (changeDriverScope(3, control - DriverTapFirst + 1, driverChoiceRevision_))
                    openDriverRange(true);
                else publishPanel(GridError, 1);
            } else if (control == DriverCustom) {
                runPicker(GridAdd);
                driverPicker_ = true;
                publishPanel(DriverPanel, 0);
            }
        }
        requestDisplayUpdate();
    }

    void tickDriverRange(std::chrono::steady_clock::time_point now)
    {
        if (!getBool(MacroMappingMode) || mappingDraft_ || getInt(DriverPanel)) return;
        if (driverRangeDirty_.exchange(false, std::memory_order_acq_rel)) driverCommitAt_ = now + std::chrono::milliseconds(150);
        if (driverCommitAt_ != std::chrono::steady_clock::time_point{} && now >= driverCommitAt_) {
            driverCommitAt_ = {};
            commitDriverRange(mappingState_ == 2 ? 0 : 3);
        }
    }

    void runEdit(int request)
    {
        const int control = request / 8;
        const int choice = request % 8;
        if (control == DriverRange || control == DriverLeafRange) {
            runMacroMapping(control);
            return;
        }
        if (control == DriverBreadcrumb || (control >= DriverMacro && control <= DriverEndEntry)) {
            runDriverControl(control);
            return;
        }
        if (control == ZoomIn || control == ZoomOut) {
            publishPanel(GridOverview, std::clamp(getInt(GridOverview) + (control == ZoomOut ? 1 : -1), 0, 2));
            publishPanel(control, 0);
            return;
        }
        if (control == FoldBranch) {
            schema_session_grid_fold(graph_, getInt(Fixture), getInt(Block), true);
            publishPanel(control, 0);
            refreshGridView();
            requestDisplayUpdate();
            return;
        }
        if (control == MacroMappingOpen || (control >= MacroMappingApply && control <= MacroMappingCancel)) {
            runMacroMapping(control);
            return;
        }
        if (control == PatchMonitorPrevious || control == PatchMonitorNext) {
            const int step = control == PatchMonitorNext ? 1 : -1;
            publishPanel(PatchMonitorPage, stackStep(getInt(PatchMonitorPage), DmxMonitor::Pages - 1, step));
            publishPanel(control, 0);
            return;
        }
        if ((control >= ModelPicker && control < ModelRowAvailable) || control == ModelSourcePrev || control == ModelSourceNext) {
            runModelEdit(control);
            return;
        }
        if (control >= FixtureDelete && control <= FixtureDeleteCancel) {
            runFixtureDelete(control);
            return;
        }
        if (control == ApplyDmx || control == ApplyArtTarget || control == ResetArtTarget) {
            runPatchEdit(control);
            return;
        }
        if ((control >= FixtureRowFirst && control <= ResetPatch) || control == SceneApply || control == SceneCancel ||
            (control >= SceneHitFirst && control < SceneFrameFirst)) {
            runSceneEdit(control);
            return;
        }
        if ((control >= GridNextField && control <= GridDeleteCancel) || control == BranchUndo) {
            runGridAction(control);
            return;
        }
        if (control == GridExchange || (control >= GridAdd && control <= GridTypeLast) ||
            (control >= GridCategoryFirst && control < GridSelectedCategory) ||
            (control >= GridSubcategoryToggle && control < GridSubcategoryAvailable)) {
            runPicker(control);
            return;
        }
        if (control >= GridEdgeFirst && control < GridEdgeAvailable) {
            const int target = schema_session_grid_neighbor(graph_, getInt(Fixture), getInt(Block),
                                                            control - GridEdgeFirst, getInt(GridOverview));
            if (target >= 0)
                publishPanel(Block, static_cast<float>(target));
            publishPanel(control, 0);
            return;
        }
        const int hitLevel = control >= CompactHitFirst && control < CompactWidthFirst ? 2 :
                             control >= OverviewHitFirst && control < OverviewWidthFirst ? 1 : 0;
        const int cell = hitLevel == 2 ? control - CompactHitFirst :
                         hitLevel == 1 ? control - OverviewHitFirst : gridCellControl(control);
        if (cell >= 0) {
            if (hitLevel == getInt(GridOverview)) {
                const auto cards = projectGrid(hitLevel);
                const auto target = ProjectedCard(cards[viewColumns(hitLevel) + cell]).block;
                if (target >= 0)
                    publishPanel(Block, static_cast<float>(target));
            }
            publishPanel(control, 0);
            return;
        }
        if (control == Browse || control == StackPrevPage || control == StackNextPage ||
            (control >= StackFirst && control <= StackLast)) {
            int selection;
            if (control >= StackFirst && control <= StackLast) {
                selection = schema_session_stack_row(graph_, getInt(Fixture), getInt(Block), control - StackFirst);
            } else {
                const int step = control == Browse ? (choice == 1 ? -1 : 1) :
                    (control == StackPrevPage ? -5 : 5);
                selection = static_cast<int>(schema_session_grid_step(graph_, getInt(Fixture), getInt(Block), step));
            }
            if (selection >= 0)
                set(Block, static_cast<float>(selection));
            notifyHostParameterChanged(Block);
            set(control, 0);
            notifyHostParameterChanged(control);
            return;
        }
        const int action = control == Insert ? choice : control == Reorder ? choice + 3 :
            control == Remove ? 3 : control == StackWrap ? 7 :
            control == Commit ? getInt(Edit) : 0;
        const bool legacy = control == Commit;
        const auto selection = schema_session_edit(graph_, getInt(Fixture), getInt(Block), getInt(Field),
            legacy ? static_cast<size_t>(getInt(Type)) : blockCandidate(), static_cast<uint32_t>(action),
            legacy ? get(Value) : stagedValue(), static_cast<uint16_t>(legacy ? getInt(Address) : dmxAddress()));
        editStatus_.store(selection >= 0 ? 1 : -1, std::memory_order_relaxed);
        if (selection >= 0 && selection != getInt(Block)) {
            set(Block, static_cast<float>(selection));
            notifyHostParameterChanged(Block);
        }
        set(control, 0);
        notifyHostParameterChanged(control);
        notifyHostParameterChanged(Block);
        notifyHostParameterChanged(Status);
        if (action == 6 && selection >= 0)
            refreshFixturePatch();
        refreshBlockLabels();
        mpc::log("Schema Session native edit %d: %s", action, selection >= 0 ? "applied" : "rejected");
    }
#endif

    static void publishPeak(std::atomic<uint32_t>& window, float sample)
    {
        uint32_t bits;
        std::memcpy(&bits, &sample, sizeof(bits));
        auto prior = window.load(std::memory_order_relaxed);
        while (bits > prior && !window.compare_exchange_weak(prior, bits, std::memory_order_relaxed)) {}
    }

    static float takePeak(std::atomic<uint32_t>& window)
    {
        const uint32_t bits = window.exchange(0, std::memory_order_relaxed);
        float sample;
        std::memcpy(&sample, &bits, sizeof(sample));
        return sample;
    }

    inline static thread_local bool pocketWorkerUpdate_ = false;
    std::atomic<bool> pocketClear_{false};
#ifdef SCHEMA_SESSION_ARM
    static constexpr size_t GraphBytes = 256 * 1024;

    static uint32_t lanIpv4()
    {
        ifaddrs* list = nullptr;
        if (getifaddrs(&list) != 0)
            return 0;
        uint32_t address = 0;
        for (const auto* interface = list; interface; interface = interface->ifa_next) {
            if (!interface->ifa_addr || interface->ifa_addr->sa_family != AF_INET
                || !(interface->ifa_flags & IFF_UP) || (interface->ifa_flags & IFF_LOOPBACK))
                continue;
            const auto* ipv4 = reinterpret_cast<const sockaddr_in*>(interface->ifa_addr);
            address = ntohl(ipv4->sin_addr.s_addr);
            if (address)
                break;
        }
        freeifaddrs(list);
        return address;
    }

    static bool sendFrame(int fd, const sockaddr_in& target, unsigned universe, uint8_t seq,
                          const uint8_t* levels, size_t count)
    {
        uint8_t packet[530]{'A','r','t','-','N','e','t',0,0,0x50,0,14,seq,0,
            static_cast<uint8_t>(universe),static_cast<uint8_t>(universe >> 8),
            static_cast<uint8_t>(count >> 8), static_cast<uint8_t>(count)};
        std::copy_n(levels, count, packet + 18);
        return sendto(fd, packet, 18 + count, 0,
                      reinterpret_cast<const sockaddr*>(&target), sizeof(target)) == static_cast<ssize_t>(18 + count);
    }

    static UsbDmxOutput::Port openUsbDmx()
    {
        using Status = UsbDmxOutput::Status;
        // Keep using an already-running legacy relay so only one sender opens the adapter.
        struct stat relay{};
        if (stat("/run/schema-usb-dmx/online", &relay) == 0 && S_ISREG(relay.st_mode)) {
            const auto age = std::time(nullptr) - relay.st_mtime;
            if (age >= 0 && age <= 2)
                return {-1, Status::LegacyRelay};
        }
        glob_t adapters{};
        const int result = glob("/dev/serial/by-id/usb-FTDI_FT232R_USB_UART_*-port0", GLOB_NOSORT, nullptr, &adapters);
        UsbDmxOutput::Port port{-1, Status::Unavailable};
        if (result == GLOB_NOMATCH) {
            port.status = Status::NoAdapter;
        } else if (result == 0 && adapters.gl_pathc > 1) {
            port.status = Status::MultipleAdapters;
        } else if (result == 0 && adapters.gl_pathc == 1) {
            port.fd = openDmx(adapters.gl_pathv[0]);
            if (port.fd >= 0)
                port.status = Status::Direct;
        }
        globfree(&adapters);
        return port;
    }

    void runPad(int pad)
    {
        if (getBool(GridEntryKind) || getBool(MacroMappingMode) || getBool(GridMoving)) return;
        const int picker = getInt(GridPicker);
        if (picker == 1 || picker == 2 || picker == 4) {
            if (pad >= 12) runPicker(GridCategoryFirst + pad - 12);
            else if (pad == 10) runPicker(GridTypePrevious);
            else if (pad == 11) runPicker(GridTypeNext);
            else if (getBool(GridSubcategoryMenu) && pad < SubcategoryRows)
                runPicker(GridSubcategoryFirst + pad);
            else if (!getBool(GridSubcategoryMenu) && pad < PickerRows)
                runPicker(GridTypeFirst + pad);
            return;
        }
        if (picker != 0) return;
        const int level = getInt(GridOverview);
        const auto cards = projectGrid(level);
        const int columns = viewColumns(level), cells = viewCells(level);
        for (int cell = 0; cell < cells; ++cell) {
            const auto candidate = ProjectedCard(cards[columns + cell]).block;
            if (candidate < 0) continue;
            if (pad-- == 0) {
                publishPanel(Block, static_cast<float>(candidate));
                break;
            }
        }
    }

    int pocketHeld_ = -1;
    bool pocketWasArmed_ = false;
    float pocketPosition_ = 0;
    std::chrono::steady_clock::time_point pocketLastSeen_{};
    std::chrono::steady_clock::time_point nextPocketLegend_{};
    pocket::PanelMode pocketMode_ = pocket::PanelMode::Stack;
    std::array<bool, 16> pocketDown_{};
    int pocketPage_ = 0;
    int pocketLastPad_ = -1;
    std::chrono::steady_clock::time_point pocketLastPress_{};
    bool pocketProperties_ = false;
    bool pocketFloatProperty_ = false;
    bool pocketReturn_ = false;
    bool pocketOwnsPicker_ = false;
    unsigned pocketPickerEdit_ = 0;
    std::atomic<int> pocketLiftBlock_{0};
    bool pocketRecorderConfigured_ = false;
    std::string pocketRecorderStatus_;
    pocket::EditorSender pocketRecorder_{pocket::Editor::Recorder};
    pocket::EditorSender pocketLights_{pocket::LightSocket};
    int pocketSubcategoryPage_ = 0;
    uint8_t pocketFixtureMask_ = 0;
    bool pocketCapturePreset_ = false;
    int pocketOverwrite_ = -1;
    std::chrono::steady_clock::time_point pocketOverwriteDeadline_{};
    std::string pocketLookStatus_;
    std::array<size_t, 4> pocketCursor_{SIZE_MAX, 0, 0, SIZE_MAX};
    std::mutex pocketLabelMutex_;
    std::array<std::string, 16> pocketLabels_{};
    std::string pocketModeLabel_, pocketActionLabel_, pocketGuideDetail_;

    int pocketBlocks(std::array<uint32_t,64>& blocks)
    {
        const auto count = schema_session_pocket_blocks(graph_, getInt(Fixture), getInt(Block), blocks.data());
        pocketPage_ = pocket::clampPage(pocketPage_, pocket::pageCount(count, 9));
        return static_cast<int>(count);
    }

    static int pocketGuideSymbol(const std::string& label)
    {
        // Frame order matches schema-pocket-symbols in patch_mpc_skin.py. Zero leaves room for text.
        const std::pair<const char*, int> symbols[] = {
            {"Edit",1},{"Remove",2},{"Cancel",2},{"Left",3},{"Right",4},{"Up",5},{"Down",6},
            {"Back",7},{"Undo",7},{"Undo recall",7},{"Shift",8},{"Record",9},{"Stop",10},
            {"Next page",11},{"Page back",12},{"Marker",13}
        };
        for (const auto& [name, frame] : symbols) if (label == name) return frame;
        return 0;
    }

    static std::string shortPocketLabel(const std::string& label)
    {
        if (pocketGuideSymbol(label)) return {};
        const std::pair<const char*,const char*> abbreviations[] = {
            {"Stack","Stk"},{"Author","Aut"},{"Fixtures","Fix"},{"Parameters","Map"},{"Recorder","Rec"},
            {"Subcategories","Sub"},{"Modify","Mod"},{"Combine","Cmb"},{"Other","Oth"},{"Properties","Prp"},
        };
        for (const auto& [name, shortName] : abbreviations) if (label == name) return shortName;
        const auto length = std::min<std::size_t>(3, label.find(' '));
        std::size_t end = 0, glyphs = 0;
        while (end < label.size() && glyphs < length && label[end] != ' ') {
            ++end;
            while (end < label.size() && (static_cast<unsigned char>(label[end]) & 0xc0) == 0x80) ++end;
            ++glyphs;
        }
        return label.substr(0,end);
    }

    void updatePocketCursor(int action)
    {
        schema_session_pocket_cursor(graph_, getInt(Fixture), getInt(Block), getInt(GridOverview), action, pocketCursor_.data());
        if (pocketCursor_[0] != SIZE_MAX && pocketCursor_[0] != static_cast<size_t>(getInt(Block))) {
            publishPanel(Block, static_cast<float>(pocketCursor_[0]));
            refreshBlockLabels();
        } else if (action != -2) {
            refreshGridView();
        }
        if (pocketCursor_[0] != SIZE_MAX)
            publishPanel(GridInput, static_cast<float>(pocketCursor_[1]));
        publishPanel(PocketCursorCell, static_cast<float>(pocketCursor_[2]));
    }

    void leavePocketAuthor()
    {
        if (pocketOwnsPicker_) updatePicker(0);
        pocketOwnsPicker_ = pocketProperties_ = pocketReturn_ = false;
        if (getInt(PocketCursorCell)) updatePocketCursor(-2);
        if (pocketMode_ == pocket::PanelMode::Author) pocketMode_ = pocket::PanelMode::Stack;
    }

    void enterPocketMode(pocket::PanelMode mode)
    {
        leavePocketAuthor();
        leavePocketParameters();
        pocketMode_ = mode;
        pocketPage_ = 0;
        pocketOverwrite_ = -1;
        pocketLookStatus_.clear();
        if (mode == pocket::PanelMode::Author) updatePocketCursor(-1);
        if (mode == pocket::PanelMode::Parameters) {
            publishPanel(PocketMode, 1);
            refreshPocketColors();
        }
    }

    void runPocketPicker(int pad)
    {
        using Action = pocket::PickerAction;
        const auto action = pocket::pickerPad(pad);
        const bool filtering = getBool(GridSubcategoryMenu);
        auto& page = filtering ? subcategoryPage_ : gridCatalogPage_;
        const size_t items = filtering ? SubcategoryRows : PickerRows;
        const size_t groupCount = schema_session_grid_subcategory_count(getInt(GridSelectedCategory));
        switch (action) {
            case Action::Create: case Action::Modify: case Action::Combine: case Action::Other:
                pocketSubcategoryPage_ = 0;
                runPicker(GridCategoryFirst + static_cast<int>(action));
                break;
            case Action::Subcategories:
                pocketSubcategoryPage_ = 0;
                runPicker(GridSubcategoryToggle);
                break;
            case Action::Back: runPicker(GridCancel); break;
            case Action::Page:
                if (filtering) {
                    const int pages = pocket::pageCount(groupCount, 6);
                    pocketSubcategoryPage_ = pocket::clampPage(pocketSubcategoryPage_, pages);
                    if (pocket::canTurnPage(pocketSubcategoryPage_, pages, pocketDown_[12]))
                        pocketSubcategoryPage_ += pocketDown_[12] ? -1 : 1;
                } else if (pocket::canTurnPage(pickerPage(), gridCatalogPages_.load(std::memory_order_relaxed), pocketDown_[12]))
                    runPicker(pocketDown_[12] ? GridTypePrevious : GridTypeNext);
                break;
            case Action::Choose: {
                const int row = pocket::directSlot(pad) - 3;
                if (row < 0) return;
                const size_t group = pocketSubcategoryPage_ * 6 + row;
                if (filtering && group < groupCount) {
                    page.store(group / items, std::memory_order_relaxed);
                    runPicker(GridSubcategoryFirst + group % items);
                }
                else if (!filtering && row < PickerRows && gridCandidate(pickerPage(), row) != SIZE_MAX) {
                    schema_session_pocket_look(graph_, 6, 0, getInt(Fixture), 0);
                    runPicker(GridTypeFirst + row);
                }
                break;
            }
            default: break;
        }
        if (!getInt(GridPicker)) {
            pocketOwnsPicker_ = false;
            updatePocketCursor(-1);
        }
    }

    void runPocketAuthor(int pad)
    {
        using Direction = pocket::GridDirection;
        using Mode = pocket::PanelMode;
        const auto direction = pocket::directionForPad(pad);
        if (pad == 13 && schema_session_pocket_look(graph_, 7, 0, 0, 0)) {
            updatePocketCursor(-1);
            refreshBlockLabels();
            return;
        }
        if (pad == 2 || pad == 14) {
            if (pocketProperties_) pocketProperties_ = false;
            else if (getBool(DriverScope)) {
                if (changeDriverScope(1)) pocketProperties_ = true;
            } else enterPocketMode(Mode::Stack);
            return;
        }
        if (pad == 10) {
            if (pocketCursor_[0] != SIZE_MAX) pocketProperties_ = !pocketProperties_;
            return;
        }
        if (direction == Direction::None) return;
        if (pocketProperties_) {
            if (direction == Direction::Center && getInt(GridFieldCount) > 0) {
                if (pocketDown_[12]) {
                    runMacroMapping(MacroMappingOpen);
                    return;
                }
                pocketMode_ = Mode::Parameters;
                pocketReturn_ = true;
                publishPanel(PocketMode, 1);
                publishPanel(PocketLearn, 1);
                updatePocketCursor(-2);
                refreshPocketColors();
            } else if (direction == Direction::Left || direction == Direction::Right) {
                const auto count = getInt(GridFieldCount);
                if (count) publishPanel(GridField, (getInt(GridField) + count +
                    (direction == Direction::Right ? 1 : -1)) % count);
                refreshGridField(0, 0, true);
            } else if (direction == Direction::Up || direction == Direction::Down) {
                if (schema_session_pocket_nudge(graph_, getInt(Fixture), getInt(Block), getInt(GridField),
                                               direction == Direction::Up, pocketDown_[12])) {
                    refreshSelectedCardValues();
                    refreshGridField();
                }
            }
            return;
        }
        if (pocketDown_[8] && direction == Direction::Center && pocketCursor_[0] != SIZE_MAX) {
            schema_session_pocket_look(graph_, 6, 0, getInt(Fixture), 0);
            runGridAction(GridDelete);
            runGridAction(GridDeleteYes);
            updatePocketCursor(-1);
        } else if (pocketDown_[0]) {
            if (pocketCursor_[0] == SIZE_MAX) return;
            int target = 0;
            if (direction == Direction::Up) {
                if (getInt(FoldState) == 2) {
                    schema_session_grid_fold(graph_, getInt(Fixture), getInt(Block), true);
                    updatePocketCursor(-3);
                }
                publishPanel(GridInput, static_cast<float>(pocketCursor_[1]));
                if (pocketCursor_[3] == SIZE_MAX) {
                    runPicker(GridAdd);
                    target = 1;
                } else {
                    runPicker(GridInsert);
                    pocketPickerEdit_ = LiftInputEdit;
                    pocketLiftBlock_.store(static_cast<int>(pocketCursor_[3]), std::memory_order_relaxed);
                    target = PocketLiftInputTarget;
                }
            } else if (direction == Direction::Down) {
                runPicker(GridInsert);
                target = 2;
            } else if (direction == Direction::Center) {
                runPicker(GridExchange);
                target = 3;
            } else if (pocketCursor_[0] != 0) {
                runPicker(GridAdd);
                pocketPickerEdit_ = direction == Direction::Left ? 13 : 14;
                target = direction == Direction::Left ? 4 : 5;
            }
            if (target && getInt(GridPicker)) {
                pocketOwnsPicker_ = true;
                refreshPocketLegend();
                publishPanel(PocketPickerTarget, target);
                if (target == PocketLiftInputTarget)
                    notifyHostParameterChanged(GridTitle);
                refreshInputMarker();
                publishPanel(PocketPickerOpen, 1);
            }
        } else if (direction != Direction::Center) {
            updatePocketCursor(static_cast<int>(direction));
        }
    }

    bool runPocketDriver(int pad)
    {
        if (pocketMode_ != pocket::PanelMode::Author) return false;
        const int panel = getInt(DriverPanel);
        const bool range = getBool(MacroMappingMode);
        if (!range && !panel) return false;
        if (pocketRangeLearn_) {
            pocketRangeLearn_ = false;
            if (const int slot = pocket::directSlot(pad); slot >= 0) {
                const bool stored = commitDriverRange(mappingState_ <= 2 ? 0 : 3);
                const size_t block = mappingOwner_ ? SIZE_MAX : static_cast<size_t>(getInt(Block));
                const bool mapped = stored && schema_session_pocket_bind_endpoint(graph_, slot,
                    getInt(Fixture), block, getInt(GridField), pocketRangeEnd_);
                publishPanel(GridError, !mapped);
            }
        } else if (panel) {
            if (pad == 14) runDriverControl(DriverBack);
            else if (panel == 1 && pad <= 2) {
                runDriverControl(DriverMacro + pad);
                if (getInt(GridPicker)) {
                    pocketSubcategoryPage_ = 0;
                    pocketOwnsPicker_ = true;
                    publishPanel(PocketPickerOpen, 1);
                }
            } else if (panel == 2 && pad < 8) {
                runDriverControl(DriverTapFirst + pad);
            } else if (panel == 3 && pad == 5) {
                runDriverControl(DriverConfirm);
            }
        } else if (pad == 14) {
            runMacroMapping(MacroMappingCancel);
        } else if (pad == 10 && !mappingDraft_) {
            pocketProperties_ = false;
            runDriverControl(DriverEnter);
        } else if (pad == 2 && mappingDraft_) {
            runMacroMapping(MacroMappingApply);
        } else if (pad == 4 || pad == 6) {
            pocketRangeEnd_ = pad == 6;
        } else if (pad == 5 && !mappingDraft_) {
            pocketRangeLearn_ = true;
        } else if (pad == 1 || pad == 9) {
            const int parameter = pocketRangeEnd_ ? MacroMappingB : MacroMappingA;
            const float step = (pocketDown_[12] ? .01f : .05f) * (pad == 1 ? 1 : -1);
            publishPanel(parameter, std::clamp(get(parameter) + step, 0.f, 1.f));
            if (parameter == MacroMappingA) {
                syncingGridProperties_.store(true, std::memory_order_relaxed);
                publishPanel(GridValue, get(MacroMappingA));
                syncingGridProperties_.store(false, std::memory_order_relaxed);
            }
        }
        refreshPocketLegend();
        requestDisplayUpdate();
        return true;
    }

    void runNativePocket(pocket::Selection event)
    {
        using Kind = pocket::SelectionKind;
        using Mode = pocket::PanelMode;
        if (event.kind == Kind::Present) {
            pocketLastSeen_ = std::chrono::steady_clock::now();
            pocketRecorderConfigured_ = event.value != 0;
            publishPanel(PocketConnected, 1);
            return;
        }
        if (event.kind == Kind::Gone) {
            pocketLastSeen_ = {};
            return;
        }
        if (event.kind == Kind::RecorderReply) {
            constexpr const char* statuses[] = {"Start accepted", "Stop accepted", "Marker accepted"};
            pocketRecorderStatus_ = event.value ? statuses[event.slot] : "Recorder did not accept the command";
            return;
        }
        if (event.kind != Kind::Pad) return;
        if (!getBool(PocketConnected)) return;
        const int pad = event.slot;
        const bool down = event.value != 0;
        if (pocketDown_[pad] == down) return;
        pocketDown_[pad] = down;
        const int slot = pocket::directSlot(pad);
        if (!down) {
            if (pocketMode_ == Mode::Parameters && slot >= 0 && slot == pocketHeld_)
                selectFromPocket({Kind::Release, static_cast<unsigned char>(slot)});
            return;
        }
        pocketLastPad_ = pad;
        pocketLastPress_ = std::chrono::steady_clock::now();
        if (pad == 12 || !getBool(PocketArm)) return;
        if (!getBool(GridEntryKind) && runPocketDriver(pad)) return;
        if (getBool(GridEntryKind) || getBool(MacroMappingMode) || getBool(GridMoving) || getInt(ModelMode)) return;
        if (pocketOwnsPicker_) {
            runPocketPicker(pad);
            refreshPocketLegend();
            requestDisplayUpdate();
            return;
        }
        if (getInt(GridPicker)) return;
        const bool shift = pocketDown_[12];
        const auto next = pocket::modeForPad(pad, shift);
        if (next != Mode::None) {
            enterPocketMode(next);
            return;
        }
        if (pocketMode_ == Mode::Author) {
            runPocketAuthor(pad);
        } else if (pocketMode_ == Mode::Parameters) {
            if (pad == 14 && pocketReturn_) {
                enterPocketMode(Mode::Author);
                pocketProperties_ = true;
            } else if (slot >= 0) selectFromPocket({shift ? Kind::Bind : Kind::Hold, static_cast<unsigned char>(slot)});
        } else if (pocketMode_ == Mode::Recorder) {
            if (pocketRecorderConfigured_ && (pad == 13 || pad == 14)) {
                const auto command = static_cast<unsigned char>(pad == 14 ? 1 : shift ? 2 : 0);
                pocketRecorderStatus_ = pocketRecorder_.send({Kind::RecorderCommand, command})
                    ? "Waiting for recorder" : "Recorder bridge unavailable";
            }
        } else if (pocketMode_ == Mode::Looks) {
            const auto now = std::chrono::steady_clock::now();
            const bool replacing = pocketOverwrite_ == slot && now < pocketOverwriteDeadline_;
            pocketOverwrite_ = -1;
            if (pad == 13) {
                pocketCapturePreset_ = !pocketCapturePreset_;
                pocketLookStatus_ = pocketCapturePreset_ ? "Stack preset capture" : "Look capture";
            } else if (pad == 14 && !shift) {
                const bool ok = schema_session_pocket_look(graph_, 4, 0, 0, 0) != 0;
                pocketLookStatus_ = ok ? "Recall undone" : "Undo unavailable";
                if (ok) refreshBlockLabels();
            } else if (slot >= 0 && shift) {
                const size_t fixture = getInt(Fixture);
                if (schema_session_pocket_look(graph_, 0, slot, 0, 0) && !replacing) {
                    pocketOverwrite_ = slot;
                    pocketOverwriteDeadline_ = now + std::chrono::seconds(4);
                    pocketLookStatus_ = "Shift + slot again to replace";
                } else {
                    const auto mask = pocketFixtureMask_ ? pocketFixtureMask_ : static_cast<uint8_t>(1 << fixture);
                    const bool ok = schema_session_pocket_look(graph_, pocketCapturePreset_ ? 2 : 1, slot, fixture, mask) != 0;
                    pocketLookStatus_ = ok ? "Slot captured" : "Capture failed";
                }
            } else if (slot >= 0) {
                const bool ok = schema_session_pocket_look(graph_, 3, slot, 0, 0) != 0;
                pocketLookStatus_ = ok ? "Slot recalled" : "Slot unavailable";
                if (ok) refreshBlockLabels();
            }
        } else if (pocketMode_ == Mode::Stack && (pad == 15 || slot >= 0)) {
            std::array<uint32_t,64> blocks{};
            const int count = pocketBlocks(blocks);
            const int pages = pocket::pageCount(count, 9);
            if (pad == 15) {
                if (pocket::canTurnPage(pocketPage_, pages, shift)) pocketPage_ += shift ? -1 : 1;
            } else if (const int index = pocket::navigationSlot(pocketMode_, pocketPage_, slot, fixtureCount_);
                       index >= 0 && index < count && blocks[index] != static_cast<uint32_t>(getInt(Block))) {
                publishPanel(Block, blocks[index]);
                refreshBlockLabels();
            }
        } else if (pocketMode_ == Mode::Fixtures) {
            if (pad == 14 && shift)
                pocketFixtureMask_ = 0;
            else if (shift && slot >= 0 && slot < fixtureCount_)
                pocketFixtureMask_ ^= static_cast<uint8_t>(1 << slot);
            else if (slot >= 0 && slot < fixtureCount_)
                selectPocketNavigation(true, slot);
        }
    }

    void refreshPocketLegend()
    {
        using Mode = pocket::PanelMode;
        using Action = pocket::PickerAction;
        static constexpr const char* modes[] = {"Stack","Author","Fixtures","Looks","Parameters","Recorder"};
        const auto mode = static_cast<int>(pocketMode_);
        const bool picker = pocketOwnsPicker_ && getBool(GridPicker);
        const bool filtering = picker && getBool(GridSubcategoryMenu);
        const int driverPanel = getInt(DriverPanel);
        const bool driverRange = getBool(MacroMappingMode) && pocketMode_ == Mode::Author;
        const bool shift = pocketDown_[12];
        const int groups = filtering ? schema_session_grid_subcategory_count(getInt(GridSelectedCategory)) : 0;
        const int groupPages = pocket::pageCount(groups, 6);
        pocketSubcategoryPage_ = pocket::clampPage(pocketSubcategoryPage_, groupPages);
        const int catalogPages = picker && !filtering && gridCandidate(0, 0) != SIZE_MAX
            ? gridCatalogPages_.load(std::memory_order_relaxed) : 0;
        std::array<uint32_t,64> blocks{};
        const int blockCount = pocketMode_ == Mode::Stack ? pocketBlocks(blocks) : 0;
        const int blockPages = pocket::pageCount(blockCount, 9);
        const auto pageStatus = [](int page, int pages) {
            return "Page " + std::to_string(page + 1) + " / " + std::to_string(pages);
        };
        std::string detail;
        if (picker) {
            const auto pages = filtering ? groupPages : catalogPages;
            detail = pages ? pageStatus(filtering ? pocketSubcategoryPage_ : pickerPage(), pages) : "No matches";
        } else if (pocketMode_ == Mode::Stack) {
            detail = blockPages ? pageStatus(pocketPage_, blockPages) + " · " +
                std::to_string(blockCount) + (blockCount == 1 ? " block" : " blocks") : "No blocks in this stack";
        } else if (pocketMode_ == Mode::Fixtures) {
            formatValue(FixtureRowFirst + getInt(Fixture), 0, detail);
        } else if (pocketMode_ == Mode::Looks) {
            detail = pocketCapturePreset_ ? "Capture stack preset" : "Capture fixture look";
        } else if (pocketMode_ == Mode::Author || (pocketMode_ == Mode::Parameters && getBool(PocketLearn))) {
            const bool property = pocketProperties_ || getBool(PocketLearn);
            const int parameter = property ? GridField : GridTitle;
            formatValue(parameter, get(parameter), detail);
        } else if (pocketMode_ == Mode::Recorder) {
            detail = pocketRecorderConfigured_ ? "Recorder connected to bridge" : "Recorder not configured";
        }
        std::array<std::string,16> labels{};
        std::array<int,16> colors{};
        for (int pad = 0; pad < 16; ++pad) {
            auto& label = labels[pad];
            auto& color = colors[pad];
            const int slot = pocket::directSlot(pad);
            const auto destination = pocket::modeForPad(pad, shift);
            if (pad == 12) {label = "Shift";color = 7;}
            else if (driverPanel || driverRange) {
                if (pocketRangeLearn_ && slot >= 0) label = "Map";
                else if (pad == 14) label = "Back";
                else if (driverPanel == 1 && pad < 3) label = std::array{"Macro", "Audio", "Stack"}[pad];
                else if (driverPanel == 2 && pad < 8) label = "Tap " + std::to_string(pad + 1);
                else if (driverPanel == 3 && pad == 5) label = "Clear";
                else if (!driverPanel && !pocketRangeLearn_) {
                    if (pad == 4) label = "0%";
                    if (pad == 6) label = "100%";
                    if (pad == 1) label = "+";
                    if (pad == 9) label = "−";
                    if (pad == 5 && !mappingDraft_) label = "Map";
                    if (pad == 10 && !mappingDraft_) label = "Stack";
                    if (pad == 2 && mappingDraft_) label = "Set";
                }
                if (!label.empty()) color = !driverPanel && (pad == (pocketRangeEnd_ ? 6 : 4)) ? 8 : 5;
            } else if (picker) {
                const auto action = pocket::pickerPad(pad);
                if (action >= Action::Create && action <= Action::Other) {
                    static constexpr const char* families[] = {"Create","Modify","Combine","Other"};
                    constexpr int familyColors[] = {1, 2, 3, 4};
                    const auto family = static_cast<int>(action);
                    label = families[family];
                    color = getInt(GridSelectedCategory) == family ? 8 : familyColors[family];
                } else if (action == Action::Subcategories) {
                    label = "Subcategories";color = filtering ? 2 : 9;
                } else if (action == Action::Back) {
                    label = filtering ? "Back" : "Cancel";color = 9;
                } else if (action == Action::Page && (filtering
                    ? pocket::canTurnPage(pocketSubcategoryPage_, groupPages, shift)
                    : pocket::canTurnPage(pickerPage(), catalogPages, shift))) {
                    label = shift ? "Page back" : "Next page";color = 9;
                } else if (action == Action::Choose && slot >= 3) {
                    const int row = slot - 3;
                    if (filtering && pocketSubcategoryPage_ * 6 + row < groups) {
                        size_t length = 0;
                        const auto* name = schema_session_grid_subcategory_label(
                            getInt(GridSelectedCategory), pocketSubcategoryPage_ * 6 + row, &length);
                        label.assign(name, length);
                    } else if (!filtering && row < PickerRows && gridCandidate(pickerPage(), row) != SIZE_MAX) {
                        formatValue(GridTypeFirst + row, 0, label);
                    }
                    if (!label.empty()) color = 5;
                }
            } else if (destination != Mode::None) {
                const auto alternate = pocket::modeForPad(pad,true);
                label = modes[static_cast<int>(destination)];
                if (destination == pocketMode_ || (!shift && alternate == pocketMode_))
                    color = static_cast<int>(pocketMode_) + 1;
                else color = 9;
            } else if (pocketMode_ == Mode::Author) {
                const auto direction = pocket::directionForPad(pad);
                const bool hasBlock = pocketCursor_[0] != SIZE_MAX;
                if (pad == 0 && hasBlock && !pocketProperties_) {label = "Edit"; color = 1;}
                else if (pad == 8 && hasBlock && !pocketProperties_) {label = "Remove"; color = 6;}
                else if (pad == 10 && hasBlock) {label = "Properties"; color = 5;}
                else if (pad == 2 || pad == 14) {label = "Back"; color = 9;}
                else if (pad == 13 && schema_session_pocket_look(graph_, 8, 0, 0, 0)) {label = "Undo"; color = 4;}
                else if (direction != pocket::GridDirection::None) {
                    using Direction = pocket::GridDirection;
                    const char* arrows[] = {"Left","Right","Up","Down",""};
                    const char* properties[] = {"Previous","Next","Increase","Decrease","Map to pad"};
                    const char* up = pocketCursor_[3] == SIZE_MAX && getInt(FoldState) != 2 ? "Add input" : "Lift input";
                    const char* editing[] = {"Insert before","Insert after",up,"Insert below","Exchange"};
                    if (pocketProperties_ && getInt(GridFieldCount)) {
                        label = direction == Direction::Center && shift ? "Drive" : properties[static_cast<int>(direction)];
                        color = direction == Direction::Center ? 5 : 3;
                        if (pocketFloatProperty_ && (direction == Direction::Up || direction == Direction::Down)) {
                            label = direction == Direction::Up ? "+" : "-";
                            label += shift ? "1%" : "5%";
                            if (shift) color = 1;
                        }
                    } else if (!pocketProperties_) {
                        if (pocketDown_[8] && direction == Direction::Center && hasBlock) {
                            label = "Remove block"; color = 6;
                        } else if (pocketDown_[0] && hasBlock &&
                                   (pocketCursor_[0] != 0 || (direction != Direction::Left && direction != Direction::Right))) {
                            label = editing[static_cast<int>(direction)]; color = 1;
                        } else if (direction == Direction::Center && hasBlock) {
                            formatValue(GridTitle, 0, label); color = 8;
                        } else if (!pocketDown_[0]) {
                            label = arrows[static_cast<int>(direction)];
                            if (!label.empty()) color = 2;
                        }
                    }
                }
                if (!label.empty() && pocketDown_[pad]) color = 8;
            } else if (pocketMode_ == Mode::Parameters) {
                if (pad == 14 && pocketReturn_) {label = "Back";color = 2;}
                else if (slot >= 0) {
                    size_t target[3]{};
                    float value = 0;
                    if (schema_session_pocket_target(graph_, slot, target, &value)) {
                        uint8_t name[64]{};
                        if (target[1] != SIZE_MAX) {
                            schema_session_editor_label(graph_, 1, target[0], target[1], target[2], 0, name, sizeof(name));
                            label = reinterpret_cast<const char*>(name);
                        } else label = target[2] == 0 ? "At 0%" : "At 100%";
                        if (label.empty()) label = "Mapped";
                        color = pocketHeld_ == slot ? 8 : 5;
                    } else if (getBool(PocketLearn)) {label = "Map";color = 5;}
                }
            } else if (pocketMode_ == Mode::Recorder && pocketRecorderConfigured_) {
                if (pad == 13) {label = shift ? "Marker" : "Record";color = 6;}
                if (pad == 14) {label = "Stop";color = 6;}
            } else if (pocketMode_ == Mode::Looks) {
                if (slot >= 0) {
                    const auto saved = schema_session_pocket_look(graph_, 0, slot, 0, 0);
                    label = saved == 0 ? "Empty" : ((saved % 2 == 0 ? "Preset " : "Look ") + std::to_string(slot + 1));
                    color = saved == 0 ? 0 : saved >= 3 ? 8 : 4;
                    if (pocketOverwrite_ == slot && std::chrono::steady_clock::now() < pocketOverwriteDeadline_) color = 7;
                } else if (pad == 13) {
                    label = pocketCapturePreset_ ? "Capture preset" : "Capture look"; color = 4;
                } else if (pad == 14) {label = "Undo recall";color = 4;}
            } else if (pocketMode_ == Mode::Fixtures && slot >= 0 && slot < fixtureCount_) {
                formatValue(FixtureRowFirst + slot, 0, label);
                color = pocketFixtureMask_ & (1 << slot) ? 8 : slot == getInt(Fixture) ? 3 : 9;
            } else if (pocketMode_ == Mode::Fixtures && shift && pad == 14) {
                label = "Clear targets";color = 7;
            } else if (pocketMode_ == Mode::Stack && slot >= 0 && pocketPage_ * 9 + slot < blockCount) {
                const auto fixture = getInt(Fixture);
                const auto block = blocks[pocketPage_ * 9 + slot];
                uint8_t name[64]{};
                schema_session_editor_label(graph_, 17, fixture, block, 0, 0, name, sizeof(name));
                label = reinterpret_cast<const char*>(name);
                color = block == static_cast<uint32_t>(getInt(Block)) ? 1 : 9;
            } else if (pocketMode_ == Mode::Stack && pad == 15 && pocket::canTurnPage(pocketPage_, blockPages, shift)) {
                label = shift ? "Page back" : "Next page"; color = 9;
            }
        }
        std::array<bool,16> labelsChanged{};
        std::array<int,16> symbols{};
        bool actionChanged = false, detailChanged = false;
        const auto lastAction = pocketLastPad_ >= 0 &&
            std::chrono::steady_clock::now() - pocketLastPress_ < std::chrono::milliseconds(1400)
            ? labels[pocketLastPad_] : std::string{};
        {
            std::scoped_lock lock(pocketLabelMutex_);
            for (int pad = 0; pad < 16; ++pad) {
                labelsChanged[pad] = pocketLabels_[pad] != labels[pad];
                symbols[pad] = pocketGuideSymbol(labels[pad]);
                pocketLabels_[pad] = std::move(labels[pad]);
            }
            pocketModeLabel_ = std::string(modes[mode])+(shift?" · Shift":"");
            const std::string action = picker ? (filtering ? "Choose a subcategory" : "Tap a block") :
                getBool(PocketLearn) ? "Map to pad" :
                pocketMode_ == Mode::Recorder ? (!pocketRecorderConfigured_ ? "Recorder not configured" :
                    pocketRecorderStatus_.empty() ? "Record or stop" : pocketRecorderStatus_) :
                pocketMode_ == Mode::Looks ? (pocketLookStatus_.empty() ? "Shift + slot to capture" : pocketLookStatus_) :
                pocketMode_ == Mode::Fixtures && shift ? "Select recall targets" :
                pocketMode_ == Mode::Author && pocketProperties_ ? (pocketFloatProperty_ ?
                    (shift ? "Fine · 1% of range" : "Up/down · 5% of range") : "Center · Map to pad") : lastAction;
            actionChanged = action != pocketActionLabel_;
            pocketActionLabel_ = action;
            detailChanged = detail != pocketGuideDetail_;
            pocketGuideDetail_ = std::move(detail);
        }
        const int selection = getInt(PocketGuideSelection);
        const int topic = picker ? (filtering ? 7 : 6) : pocketMode_ == Mode::Author && pocketProperties_ ? 8 : mode;
        publishPanel(PocketGuideTopic, selection ? selection - 1 : topic);
        publishPanel(PocketAccessoryMode, mode);
        if (pocketDown_[12] != pocketShiftShown_) {
            pocketShiftShown_ = pocketDown_[12];
            notifyHostParameterChanged(PocketAccessoryMode);
        }
        if (actionChanged) notifyHostParameterChanged(PocketActionText);
        if (detailChanged) notifyHostParameterChanged(PocketGuideDetail);
        for (int pad = 0; pad < 16; ++pad) {
            const int parameter = PocketControls + pad*3;
            publishPanel(parameter, static_cast<float>(colors[pad]));
            if (labelsChanged[pad]) {
                if (getInt(parameter + 1) != symbols[pad])
                    publishPanel(parameter + 1, static_cast<float>(symbols[pad]));
                else
                    notifyHostParameterChanged(parameter+1);
                notifyHostParameterChanged(parameter+2);
            }
        }
        if (getBool(PocketArm)) {
            pocket::LightFrame frame{};
            std::copy(colors.begin(), colors.end(), frame.begin());
            pocketLights_.sendLights(frame);
        }
    }

    bool pocketShiftShown_ = false;

    void refreshPocketColors()
    {
        for (int pad = 0; pad < PocketPads; ++pad) {
            size_t target[3]{};
            float value = 0;
            const bool bound = schema_session_pocket_target(graph_, pad, target, &value);
            publishPanel(PocketFirst + pad, bound ? (pad == pocketHeld_ ? 2 : 1) : 0);
        }
    }

    void leavePocketParameters()
    {
        pocketHeld_ = -1;
        publishPanel(PocketMode, 0);
        publishPanel(PocketLearn, 0);
    }

    void selectFromPocket(pocket::Selection selection)
    {
        using Kind = pocket::SelectionKind;
        if (selection.kind >= Kind::Pad) {
            runNativePocket(selection);
            return;
        }
        if (getBool(PocketConnected) && (selection.kind == Kind::Absolute || selection.kind == Kind::Relative)) {
            if (pocketHeld_ < 0) return;
            selection.slot = static_cast<unsigned char>(pocketHeld_);
        }
        if (selection.kind == Kind::Leave) {
            leavePocketParameters();
            return;
        }
        if (selection.kind == Kind::Release) {
            if (pocketHeld_ == selection.slot) {
                pocketHeld_ = -1;
                refreshPocketColors();
            }
            return;
        }
        if (getBool(GridEntryKind) || getBool(MacroMappingMode) || getBool(GridMoving) ||
            getInt(GridPicker) || getInt(ModelMode) || getBool(FixtureDeletePending) ||
            getInt(PatchNumberTarget) || getBool(ScenePlace) || stageDrag_.fixture >= 0) return;

        if (selection.kind >= Kind::Parameters && !getBool(PocketArm)) return;
        if (selection.kind == Kind::Parameters) {
            pocketHeld_ = -1;
            publishPanel(PocketMode, selection.slot == 0 ? 1 : 2);
            refreshPocketColors();
            return;
        }
        if (selection.kind == Kind::Bind ||
            (selection.kind == Kind::Hold && getBool(PocketLearn))) {
            pocketHeld_ = -1;
            if (!getBool(PocketMode)) publishPanel(PocketMode, 1);
            publishPanel(PocketLearn, 0);
            const bool applied = schema_session_pocket_bind(graph_, selection.slot, getInt(Fixture),
                                                           getInt(Block), getInt(GridField));
            publishPanel(GridError, applied ? 0 : 1);
            refreshPocketColors();
            return;
        }
        if (selection.kind == Kind::Hold) {
            pocketHeld_ = -1;
            if (!getBool(PocketMode)) publishPanel(PocketMode, 1);
            size_t target[3]{};
            if (schema_session_pocket_target(graph_, selection.slot, target, &pocketPosition_)) {
                pocketHeld_ = selection.slot;
                if (target[1] != SIZE_MAX) {
                    if (target[0] != static_cast<size_t>(getInt(Fixture)))
                        runSceneEdit(FixtureRowFirst + static_cast<int>(target[0]));
                    publishPanel(Block, static_cast<float>(target[1]));
                    refreshBlockLabels();
                    publishPanel(GridField, static_cast<float>(target[2]));
                    refreshGridField(0, 0, true);
                }
            }
            refreshPocketColors();
            return;
        }
        if (selection.kind == Kind::Absolute || selection.kind == Kind::Relative) {
            if (pocketHeld_ != selection.slot) return;
            if (schema_session_pocket_move(graph_, selection.slot, &pocketPosition_, selection.value,
                                          selection.kind == Kind::Relative)) {
                refreshSelectedCardValues();
                refreshDriverScope();
                refreshField_.store(true, std::memory_order_release);
            } else {
                pocketHeld_ = -1;
                refreshPocketColors();
            }
            return;
        }
        if (getBool(PocketMode)) leavePocketParameters();
        if (!getBool(PadEdit) || playing_.load(std::memory_order_relaxed) ||
            recording_.load(std::memory_order_relaxed)) return;
        selectPocketNavigation(selection.kind == Kind::Fixture, selection.slot);
    }

    void selectPocketNavigation(bool fixtures, int selected)
    {
        if (fixtures) {
            if (selected < fixtureCount_)
                runSceneEdit(FixtureRowFirst + selected);
            return;
        }
        const auto fixture = getInt(Fixture);
        const auto first = schema_session_grid_step(graph_, fixture, getInt(Block), -64);
        const int target = pocket::unclampedSelection(selected, [&](int slot) {
            return static_cast<int>(schema_session_grid_step(graph_, fixture, first, slot));
        });
        if (target >= 0 && target != getInt(Block)) {
            publishPanel(Block, static_cast<float>(target));
            refreshBlockLabels();
        }
    }

    void runMidi()
    {
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        using Status = AlsaMidiIo::Status;
        AlsaMidiIo midi;
        const int lease = open("/tmp/schema-midi-owner", O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        bool owner = false, online = false, previousPlaying = false, connected = false, outputConnected = false;
        uint32_t epoch = midiProjectEpoch_.load(std::memory_order_acquire);
        auto retryAt = Clock::time_point{};
        auto checkAt = Clock::time_point{};
        auto nextModulationAt = Clock::time_point{};
        while (!stopMasterWorkers_.load(std::memory_order_acquire)) {
            const auto now = Clock::now();
            const bool enabled = getInt(Role) == 0 && getBool(MidiIo);
            auto status = Status::Off;
            if (!enabled) {
                midi.close();
                if (owner) flock(lease, LOCK_UN);
                owner = online = connected = outputConnected = false;
                retryAt = checkAt = {};
                for (auto& source : midiInputs_) source.store(0, std::memory_order_relaxed);
            } else if (lease < 0) {
                status = Status::Unavailable;
            } else {
                if (!owner && now >= retryAt) {
                    owner = flock(lease, LOCK_EX | LOCK_NB) == 0;
                    if (!owner) retryAt = now + 500ms;
                }
                if (!owner) {
                    status = Status::InUse;
                } else {
                    if (!online && now >= retryAt) {
                        online = midi.open();
                        if (!online) retryAt = now + 1000ms;
                    }
                    if (online) {
                        const bool playing = playing_.load(std::memory_order_relaxed);
                        const bool busyTransport = playing || recording_.load(std::memory_order_relaxed);
                        if (busyTransport && getBool(PadEdit))
                            publishPanel(PadEdit, 0);
                        const bool padEditing = getBool(PadEdit) && !busyTransport;
                        for (unsigned lane = 0; lane < 2; ++lane) {
                            const int first = MidiRouteFirst + 8 * lane;
                            const MidiRoute::Settings settings{
                                static_cast<uint8_t>(getInt(first + 1) - 1),
                                static_cast<uint8_t>(getInt(first + 3) - 1),
                                static_cast<int8_t>(getInt(first + 2)),
                                static_cast<int16_t>(getInt(first + 5)),
                                static_cast<int16_t>(getInt(first + 4)),
                                static_cast<uint8_t>(getInt(first + 6)),
                                static_cast<uint8_t>(getInt(first + 7)),
                            };
                            midi.configure(lane, settings, getBool(first) && !(lane == 1 && padEditing));
                        }
                        if (now >= checkAt) {
                            const bool wasConnected = connected;
                            connected = midi.ready();
                            outputConnected = midi.outputReady();
                            if (wasConnected && !connected)
                                midi.panic();
                            checkAt = now + 150ms;
                        }
                        const auto nextEpoch = midiProjectEpoch_.load(std::memory_order_acquire);
                        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
                        if (nextEpoch != epoch || (previousPlaying && !playing)) {
                            midi.updateModulation({}, ms);
                            midi.panic();
                            nextModulationAt = now + 30ms;
                        }
                        if (now >= nextModulationAt) {
                            MidiModulation::Targets targets{};
                            if (playing && outputConnected)
                                schema_session_midi_targets(graph_, targets.data());
                            midi.updateModulation(targets, ms);
                            nextModulationAt = now + 10ms;
                        }
                        epoch = nextEpoch;
                        previousPlaying = playing;
                        if (!midi.dispatch([&](unsigned lane, MidiRoute::Message message) {
                                const int first = MidiRouteFirst + 8 * lane;
                                if (getBool(first) && message.channel == getInt(first + 1) - 1 &&
                                    !(lane == 1 && padEditing)) {
                                    if (message.kind == MidiRoute::Kind::NoteOn && message.value != 0)
                                        midiInputs_[2 * lane].store(message.value / 127.f, std::memory_order_relaxed);
                                    if (message.kind == MidiRoute::Kind::Control && message.number == getInt(first + 4))
                                        midiInputs_[2 * lane + 1].store(message.value / 127.f, std::memory_order_relaxed);
                                }
                                if (lane != 1 || !padEditing ||
                                    message.channel != getInt(MidiRouteFirst + 9) - 1) return false;
                                const int pad = stackPadIndex(message.number);
                                if (pad < 0 || (message.kind != MidiRoute::Kind::NoteOn &&
                                                message.kind != MidiRoute::Kind::NoteOff)) return false;
                                if (message.kind == MidiRoute::Kind::NoteOn && message.value != 0)
                                    padQueue_.push(static_cast<unsigned>(pad), padEpoch_.load(std::memory_order_relaxed));
                                return true;
                            })) {
                            midi.close();
                            online = connected = outputConnected = false;
                            retryAt = now + 1000ms;
                        }
                    }
                    status = !online ? Status::Unavailable : connected ? Status::Ready : outputConnected ? Status::OutputReady : Status::Waiting;
                }
            }
            if (midiIoStatus_.exchange(status, std::memory_order_release) != status)
                notifyHostParameterChanged(MidiIoStatus);
            std::this_thread::sleep_for(online ? 2ms : 100ms);
        }
        midi.close();
        if (lease >= 0) close(lease);
        for (auto& source : midiInputs_) source.store(0, std::memory_order_relaxed);
        if (midiIoStatus_.exchange(Status::Off, std::memory_order_release) != Status::Off &&
            !stopped_.load(std::memory_order_relaxed))
            notifyHostParameterChanged(MidiIoStatus);
    }

    static constexpr const char* OutputLockPath = "/tmp/schema-lighting-owner";
    static constexpr unsigned UsbUniverse = 31001;

    void runOutput()
    {
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        using Status = UsbDmxOutput::Status;
        const int lock = open(OutputLockPath, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        const int relay = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        sockaddr_in target{};
        target.sin_family = AF_INET;
        target.sin_port = htons(6454);
        target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        UsbDmxOutput output;
        DmxMirror archive(mpc::contentPath("dmx-record.txt"));
        UsbDmxLiveGate gate;
        bool locked = false;
        bool usbRoute = false;
        bool haveArtFrame = false;
        uint32_t activeIp = 0;
        uint8_t sequence = 1;
        uint32_t previousFrames = frames_.load(std::memory_order_acquire);
        auto previous = Clock::now();
        const auto writeDmx = [&](int fd, const unsigned char* frame) {
            if (sendDmx(fd, frame)) {
                archive.publish(UsbUniverse, frame, 512);
                return true;
            }
            mpc::log("Schema Session USB-DMX write failed (errno %d)", errno);
            return false;
        };
        const auto release = [](int fd) { close(fd); };
        const auto disarm = [&] {
            if (!locked) return;
            outputOwner_.store(0, std::memory_order_release);
            if (usbRoute)
                output.stop(writeDmx, release);
            flock(lock, LOCK_UN);
            locked = false;
        };
        while (!stopMasterWorkers_.load(std::memory_order_acquire)) {
            const auto now = Clock::now();
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
            const auto frames = frames_.load(std::memory_order_acquire);
            const int state = getInt(Output);
            const bool master = getInt(Role) == 0;
            const bool useUsb = getInt(Route) == 1;
            const auto ip = useUsb ? 0 : artTarget_.load(std::memory_order_relaxed);
            const bool live = gate.accept(master && playing_.load(std::memory_order_relaxed),
                                          processLevel_.load(std::memory_order_relaxed), frames - previousFrames,
                                          std::chrono::duration<float>(now - previous).count(),
                                          rate_.load(std::memory_order_relaxed), ms);
            previousFrames = frames;
            previous = now;
            const bool armed = master && state != 0 && (useUsb || (ip && relay >= 0));
            if (locked && (usbRoute != useUsb || activeIp != ip))
                disarm();
            auto status = !armed || !useUsb ? Status::Off : !live ? Status::Waiting : Status::OwnedElsewhere;
            if (armed && live) {
                if (!locked && masterMeterReady_.load(std::memory_order_acquire) &&
                    lock >= 0 && flock(lock, LOCK_EX | LOCK_NB) == 0) {
                    locked = true;
                    usbRoute = useUsb;
                    activeIp = ip;
                    haveArtFrame = false;
                    do { ++outputGeneration_; } while (outputGeneration_ == 0);
                    outputOwner_.store(outputGeneration_, std::memory_order_release);
                }
                if (locked && useUsb) {
                    const auto frame = state == 2 ? UsbDmxFrames::Frame{} : outputFrames_.frame(outputGeneration_, ms);
                    status = output.send(frame.channels.data(), ms, openUsbDmx, writeDmx, release);
                    target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                    if (status == Status::LegacyRelay && relay >= 0 &&
                        sendFrame(relay, target, UsbUniverse, sequence, frame.channels.data(), frame.channels.size())) {
                        archive.publish(UsbUniverse, frame.channels.data(), frame.channels.size());
                        sequence = sequence == 255 ? 1 : sequence + 1;
                    }
                } else if (locked) {
                    const auto frame = state == 2 ? UsbDmxFrames::Frame{} : outputFrames_.frame(outputGeneration_, ms);
                    haveArtFrame |= frame.count != 0;
                    const auto count = frame.count ? frame.count : getInt(Source) == 3 ? frame.channels.size() : 2;
                    const auto universe = artUniverse_.load(std::memory_order_relaxed);
                    target.sin_addr.s_addr = htonl(activeIp);
                    if ((haveArtFrame || state == 2) &&
                        sendFrame(relay, target, universe, sequence, frame.channels.data(), count)) {
                        archive.publish(universe, frame.channels.data(), count);
                        sequence = sequence == 255 ? 1 : sequence + 1;
                    }
                }
            } else {
                disarm();
            }
            usbStatus_.store(status, std::memory_order_relaxed);
            std::this_thread::sleep_until(now + (master ? 33ms : 100ms));
        }
        disarm();
        usbStatus_.store(Status::Off, std::memory_order_relaxed);
        if (relay >= 0) close(relay);
        if (lock >= 0) close(lock);
    }

    void stopMasterWorkers()
    {
        stopMasterWorkers_.store(true, std::memory_order_release);
        if (outputWorker_.joinable()) outputWorker_.join();
        if (midiWorker_.joinable()) midiWorker_.join();
    }

    void run()
    {
        // SDK set() invokes parameterChanged synchronously for worker updates as well as host gestures.
        pocketWorkerUpdate_ = true;
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;
        constexpr auto& name = MeterBusName;
        sockaddr_un bus{};
        bus.sun_family = AF_UNIX;
        std::memcpy(bus.sun_path, name, sizeof(name) - 1);
        constexpr auto busSize = offsetof(sockaddr_un, sun_path) + sizeof(name) - 1;
        const auto path = mpc::contentPath("target.txt");
        if (auto* config = std::fopen(path.c_str(), "r")) {
            char ip[64]{};
            unsigned configuredUniverse = 0;
            in_addr configuredAddress{};
            if (std::fscanf(config, "%63s %u", ip, &configuredUniverse) == 2 && configuredUniverse <= 32767) {
                artUniverse_.store(configuredUniverse, std::memory_order_relaxed);
                if (inet_pton(AF_INET, ip, &configuredAddress) == 1)
                    fileArtTarget_ = ntohl(configuredAddress.s_addr);
            }
            std::fclose(config);
        }
        const int udp = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        sockaddr_in oscTarget{};
        oscTarget.sin_family = AF_INET;
        const auto oscPath = mpc::contentPath("osc-spike.txt");
        if (auto* config = std::fopen(oscPath.c_str(), "r")) {
            char ip[32]{};
            unsigned port = 0;
            if (std::fscanf(config, "%31s %u", ip, &port) == 2 && port > 0 && port <= 65535 &&
                inet_pton(AF_INET, ip, &oscTarget.sin_addr) == 1)
                oscTarget.sin_port = htons(static_cast<uint16_t>(port));
            std::fclose(config);
        }
        const bool oscEnabled = udp >= 0 && oscTarget.sin_port != 0;
        sockaddr_in pcmTarget{};
        pcmTarget.sin_family = AF_INET;
        int pcmTap = -1;
        const auto pcmPath = mpc::contentPath("pcm-spike.txt");
        if (auto* config = std::fopen(pcmPath.c_str(), "r")) {
            char ip[32]{};
            unsigned port = 0;
            int tap = 0;
            if (std::fscanf(config, "%31s %u %d", ip, &port, &tap) == 3 && port > 0 && port <= 65535 &&
                tap >= 1 && tap <= static_cast<int>(TapCount) &&
                inet_pton(AF_INET, ip, &pcmTarget.sin_addr) == 1) {
                pcmTarget.sin_port = htons(static_cast<uint16_t>(port));
                pcmTap = tap;
            }
            std::fclose(config);
        }
        pocket::EditorReceiver pocketSelection(pocket::Editor::Session);
        pocket::Autostart pocketBridge(mpc::contentPath("run-pocket.sh"), mpc::contentPath("schema-pad-pocket"));
        bool pcmStarted = false;
        auto nextPcmStart = Clock::time_point{};
        float sentGain = -1;
        auto gainRefreshAt = Clock::time_point{};
        int meter = -1;
        auto previousUsbStatus = UsbDmxOutput::Status::Off;
        bool requestedWeb = false;
        int role = -1;
        // New instances initially report Master before their saved role arrives.
        auto masterReadyAt = Clock::now() + 250ms;
        MeterSources sources, graphExports;
        DmxMonitor patchMonitor;
        std::array<uint8_t, 512> patchPreviewFrame{};
        bool patchPreviewReady = false, priorPatchMonitor = false;
        int64_t nextPatchPreview = 0, nextModelLabel = 0;
        LiveGate gate;
        uint32_t previousFrames = frames_.load(std::memory_order_acquire);
        auto previous = Clock::now();
        auto meterLease = Clock::time_point{};
        auto refreshIpAt = Clock::time_point{};
        static std::atomic<uint32_t> instance{0};
        const uint64_t sender = (uint64_t(getpid()) << 32) | (++instance);
        int64_t nextActivity = 0;
        bool priorActivity = false;
        uint32_t priorClockFrames = 0;
        while (!stopped_.load(std::memory_order_relaxed)) {
            const auto now = Clock::now();
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
            const float dt = std::chrono::duration<float>(now - previous).count();
            previous = now;
            const auto frames = frames_.load(std::memory_order_acquire);
            const Meter measured{takePeak(peak_), takePeak(rms_)};
            const int requested = getInt(Role);
            if (requested != role) {
                if (meter >= 0)
                    close(meter);
                meter = -1;
                sources = {};
                graphExports = {};
                gate = {};
                meterLease = {};
                if (requested != 0)
                    stopMasterWorkers();
                role = requested;
            }
            if (role == 0 && !outputWorker_.joinable() && now >= masterReadyAt) {
                stopMasterWorkers_.store(false, std::memory_order_release);
                try {
                    outputWorker_ = std::thread(&Session::runOutput, this);
                    midiWorker_ = std::thread(&Session::runMidi, this);
                } catch (...) {
                    stopMasterWorkers();
                    masterReadyAt = now + 2s;
                    mpc::log("Schema Session Master workers could not start");
                }
            }
            const bool live = gate.accept(playing_.load(std::memory_order_relaxed),
                                          processLevel_.load(std::memory_order_relaxed),
                                          frames - previousFrames, dt, rate_.load(std::memory_order_relaxed));
            previousFrames = frames;
            if (pcmTap > 0) {
                if (role == pcmTap) {
                    if (!pcmStarted && now >= nextPcmStart) {
                        pcmStarted = pcmSender_.start(pcmTarget);
                        nextPcmStart = now + 1s;
                        if (pcmStarted)
                            pcmTap_.store(pcmTap, std::memory_order_relaxed);
                    }
                    if (pcmStarted)
                        pcmSender_.setLive(live);
                } else if (pcmStarted) {
                    pcmTap_.store(-1, std::memory_order_relaxed);
                    pcmSender_.stop();
                    pcmStarted = false;
                }
            }
            const int output = getInt(Output);
            const bool studio = getInt(Studio) != 0;
            if (role == 0 && now >= refreshIpAt) {
                notifyHostParameterChanged(GridClock);
                studioIp_.store(lanIpv4(), std::memory_order_relaxed);
                refreshIpAt = now + 2s;
            }
            if (role == 0 && output != 0 && live)
                meterLease = now + 250ms;
            const bool midiRender = role == 0 && getBool(MidiIo) && live &&
                                    playing_.load(std::memory_order_relaxed);
            const bool eligible = role != 0 || studio || midiRender || oscEnabled ||
                                  (output != 0 && (now < meterLease || outputOwner_.load(std::memory_order_acquire)));
            if (!eligible && meter >= 0) {
                close(meter);
                meter = -1;
                sources = {};
                graphExports = {};
            }
            if (eligible && meter < 0) {
                meter = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
                if (role == 0 && meter >= 0 &&
                    bind(meter, reinterpret_cast<const sockaddr*>(&bus), busSize) != 0) {
                    close(meter);
                    meter = -1;
                }
            }
            masterMeterReady_.store(role == 0 && meter >= 0, std::memory_order_release);
            if (role == 0 && meter >= 0) {
                MeterPacket packet{};
                for (int i = 0; i < 48; ++i) {
                    const auto size = recv(meter, &packet, sizeof(packet), MSG_TRUNC);
                    if (size < 0)
                        break;
                    if (size == sizeof(packet)) {
                        if (packet.slot <= TapCount) {
                            sources.accept(packet, ms);
                        } else {
                            packet.slot -= TapCount;
                            graphExports.accept(packet, ms);
                        }
                    }
                }
            } else if (meter >= 0 && live) {
                const MeterPacket packet{static_cast<uint32_t>(role), sender, measured.peak, measured.rms};
                sendto(meter, &packet, sizeof(packet), MSG_DONTWAIT,
                       reinterpret_cast<const sockaddr*>(&bus), busSize);
            }
            if (oscEnabled && role == 0 && meter >= 0) {
                const auto sendOsc = [&](const char* address, float value) {
                    const auto packet = remoteOscFloat(address, value);
                    sendto(udp, packet.bytes.data(), packet.size, MSG_DONTWAIT,
                           reinterpret_cast<const sockaddr*>(&oscTarget), sizeof(oscTarget));
                };
                sendOsc("/mpc/key37/tap/1/level", sources.read(1, ms).peak);
                const float gain = get(MacroFirst);
                if (gain != sentGain || now >= gainRefreshAt) {
                    sendOsc("/mpc/key37/control/gain", gain);
                    sentGain = gain;
                    gainRefreshAt = now + 500ms;
                }
            } else {
                sentGain = -1;
            }
            const bool useUsb = getInt(Route) == 1;
            const bool web = role == 0 && meter >= 0 && studio;
            if (web != requestedWeb) {
                if (web) {
                    if (!schema_session_start_web(graph_, pin_))
                        mpc::log("Schema Session Studio could not listen on port %u",
                                 static_cast<unsigned>(schema_session_web_port()));
                } else {
                    schema_session_stop_web(graph_);
                }
                requestedWeb = web;
            }
            const int edit = editRequest_.exchange(-1, std::memory_order_acq_rel);
            const auto valueEdit = gridValueEdit_.exchange(0, std::memory_order_acq_rel);
            if (role == 0 && valueEdit) {
                const unsigned context = gridContext();
                if (((valueEdit >> 12) & 0x3fff) == context &&
                    schema_session_grid_set_field(graph_, getInt(Fixture), getInt(Block), getInt(GridField),
                                                 static_cast<float>(valueEdit & 4095) / 4095, false))
                    refreshSelectedCardValues();
                refreshField_.store(true, std::memory_order_release);
            }
            const unsigned propertyEdits = gridEdits_.exchange(0, std::memory_order_acq_rel);
            if (role == 0 && propertyEdits) {
                for (int i = 0; i < 3; ++i)
                    if (propertyEdits & (1 << i))
                        schema_session_edit(graph_, getInt(Fixture), getInt(Block), 0, 0, 8 + i,
                                            get(GridMinimum + i), 0);
                refreshBlockLabels();
            }
            for (int key; role == 0;) {
                {
                    std::scoped_lock lock(entryMutex_);
                    if (entryKeys_.empty())
                        break;
                    key = entryKeys_.front();
                    entryKeys_.pop_front();
                }
                runEntry(key);
            }
            if (refreshColorDraft_.exchange(false, std::memory_order_acq_rel) && getInt(GridEntryKind) == ColorEntryKind)
                refreshDraftColor();
            if (role == 0 && edit >= 0)
                runEdit(edit);
            if (role == 0) {
                const auto epoch = padEpoch_.load(std::memory_order_relaxed);
                for (int pad; (pad = padQueue_.take(epoch)) >= 0;) {
                    if (getBool(PadEdit) && !playing_.load(std::memory_order_relaxed) &&
                        !recording_.load(std::memory_order_relaxed)) runPad(pad);
                }
            }
            const bool parameterArmed = role == 0 && getBool(PocketArm);
            if (parameterArmed != pocketWasArmed_) {
                pocketWasArmed_ = parameterArmed;
                if (parameterArmed) {
                    publishPanel(PocketMode, 1);
                    refreshPocketColors();
                } else {
                    leavePocketParameters();
                    leavePocketAuthor();
                }
            }
            if (pocketClear_.exchange(false, std::memory_order_acq_rel))
                leavePocketAuthor();
            pocketSelection.poll(role == 0, now, [&](pocket::Selection event) { selectFromPocket(event); });
            const bool pocketConnected = role == 0 && pocketLastSeen_ != Clock::time_point{} &&
                now - pocketLastSeen_ < std::chrono::seconds(2);
            pocketBridge.tick(pocketSelection.bound(), pocketConnected, now);
            if (pocketConnected != getBool(PocketConnected)) {
                if (!pocketConnected) {
                    pocketDown_.fill(false);
                    pocketLastPad_ = -1;
                    enterPocketMode(pocket::PanelMode::Stack);
                }
                publishPanel(PocketConnected, pocketConnected);
            }
            if (pocketConnected && now >= nextPocketLegend_) {
                nextPocketLegend_ = now + std::chrono::milliseconds(100);
                refreshPocketLegend();
            }
            if (!pocketConnected)
                publishPanel(PocketGuideTopic, std::max(0, getInt(PocketGuideSelection) - 1));
            if (role == 0) {
                runStackDials(ms);
                tickDriverRange(now);
            }
            const bool zoomChanged = refreshGridView_.exchange(false, std::memory_order_acq_rel);
            if (refreshStack_.exchange(false, std::memory_order_acq_rel)) {
                if (getBool(DriverScope)) changeDriverScope(4);
                refreshBlockLabels();
            }
            else if (zoomChanged) {
                if (pocketMode_ == pocket::PanelMode::Author) updatePocketCursor(-3);
                else refreshGridView();
                requestDisplayUpdate();
            }
            if (refreshField_.exchange(false, std::memory_order_acq_rel))
                refreshGridField();
            if (role == 0) {
                publishPanel(GridFieldCursor, static_cast<float>(std::lround(FieldCursorSteps * get(GridFieldProgress))));
                tickTimeline(enumPlayhead_, enumDrag_, enumGoal_, GridEnumScrub, GridEnumCursor, ms);
            }
            if (role == 0) {
                runSceneDials(ms);
                runPatchDials(ms);
                if (refreshPatch_.exchange(false, std::memory_order_acq_rel))
                    refreshFixturePatch();
                else if (refreshPatchDraft_.exchange(false, std::memory_order_acq_rel))
                    refreshPatchDraft();
                runSceneDrag();
                if (getInt(ModelMode) == 2 && ms >= nextModelLabel &&
                    refreshModelFields_.exchange(false, std::memory_order_acq_rel)) {
                    storeModelFields();
                    refreshModelPanel(false);
                    nextModelLabel = ms + 125;
                }
                publishPanel(BranchUndoReady, schema_session_grid_branch(graph_, getInt(Fixture), 0, 4, 0));
            }
            if (role == 0 && refreshTarget_.exchange(false, std::memory_order_acq_rel))
                refreshArtTarget();
            const uint32_t outputOwner = role == 0 && output != 0
                ? outputOwner_.load(std::memory_order_acquire) : 0;
            const bool locked = outputOwner != 0;
            const int source = getInt(Source);
            const bool activity = role == 0 && getBool(GridActivity);
            UsbDmxFrames::Channels values{};
            const bool renderGraph = locked && source == 3 && output != 2;
            std::array<uint8_t, 512> stageFrame{};
            bool stageFrameReady = false;
            const bool monitor = role == 0 && getBool(PatchMonitor);
            if (monitor && !priorPatchMonitor) {
                const int address = sceneFixtures_[getInt(Fixture)].address;
                publishPanel(PatchMonitorPage, std::max(0, (address - 1) / DmxMonitor::PageSize));
            }
            priorPatchMonitor = monitor;
            const bool preview = monitor && !locked;
            if (!preview) {
                patchPreviewReady = false;
                nextPatchPreview = 0;
            }
            if (renderGraph || activity || midiRender || (preview && ms >= nextPatchPreview)) {
                std::array<float, TapCount + 1> peak{}, rms{};
                std::array<float, MacroCount> macros{};
                peak[0] = measured.peak;
                rms[0] = measured.rms;
                for (unsigned slot = 1; slot <= TapCount; ++slot) {
                    const auto tap = sources.read(slot, ms);
                    peak[slot] = tap.peak;
                    rms[slot] = tap.rms;
                }
                for (int slot = 0; slot < MacroCount; ++slot)
                    macros[slot] = get(MacroFirst + slot);
                std::array<float, 2 * GraphExportCount> exports{};
                unsigned exportMask = 0;
                for (unsigned slot = 1; slot <= GraphExportCount; ++slot) {
                    const auto signal = graphExports.read(slot, ms);
                    const bool present = graphExports.present(slot, ms);
                    if (present) exportMask |= 1u << (slot - 1);
                    exports[2 * (slot - 1)] = present ? signal.peak : -1.f;
                    exports[2 * (slot - 1) + 1] = present ? signal.rms : -1.f;
                }
                std::array<float, 4> midiInput{};
                for (unsigned input = 0; input < midiInput.size(); ++input)
                    midiInput[input] = midiInputs_[input].load(std::memory_order_relaxed);
                stageFrameReady = schema_session_pulse(graph_, peak.data(), rms.data(), peak.size(), macros.data(), dt,
                                     tempo_.load(std::memory_order_relaxed),
                                     beatPosition_.load(std::memory_order_relaxed),
                                     playing_.load(std::memory_order_relaxed) && (live || frames != priorClockFrames),
                                     renderGraph ? values.data() : stageFrame.data(), exports.data(), midiInput.data());
                if (exportMask != displayedExports_) {
                    displayedExports_ = exportMask;
                    notifyHostParameterChanged(GridValue);
                }
                if (getInt(MacroMappingState) == 2 && macros != displayedMacros_) {
                    displayedMacros_ = macros;
                    notifyHostParameterChanged(GridValue);
                }
                priorClockFrames = frames;
            } else if (requestedWeb || (locked && source == 3)) {
                schema_session_pulse(graph_, nullptr, nullptr, 0, nullptr, 0, 0, 0, false, nullptr, nullptr, nullptr);
            }
            std::size_t outputChannels = 0;
            if (locked) {
                if (source != 3) {
                    const auto input = source == 0 ? sources.merged(ms) : sources.read(source, ms);
                    values[0] = output == 2 ? 0 : static_cast<uint8_t>(std::lround(255 * input.peak));
                }
                outputChannels = useUsb || source == 3 ? values.size() : 2;
                if (!renderGraph || stageFrameReady)
                    outputFrames_.publish(outputOwner, values, ms, outputChannels);
            }
            if (role == 0) {
                const bool layoutChanged = refreshScene_.exchange(false, std::memory_order_acq_rel);
                if (layoutChanged || ms - lastStageFrame_ >= 100) {
                    refreshStage(activity && stageFrameReady ? (renderGraph ? values.data() : stageFrame.data()) : nullptr,
                                 layoutChanged);
                    lastStageFrame_ = ms;
                }
            }
            if (requestedWeb && schema_session_take_web_change(graph_)) {
                if (changeDriverScope(4) || driverPicker_) {
                    driverPicker_ = false;
                    updatePicker(0);
                }
                if (pocketOwnsPicker_ && getInt(PocketPickerTarget) == PocketLiftInputTarget)
                    updatePicker(0);
                refreshStack_.store(true, std::memory_order_release);
                refreshPatch_.store(true, std::memory_order_release);
            }
            if (preview && ms >= nextPatchPreview) {
                patchPreviewReady = stageFrameReady;
                if (stageFrameReady) patchPreviewFrame = stageFrame;
                nextPatchPreview = ms + 500;
            }
            const int frameKind = outputChannels ? 1 : patchPreviewReady ? 2 : 0;
            if (monitor) publishPanel(PatchMonitorHasFrame, frameKind);
            if (patchMonitor.update(monitor, getInt(PatchMonitorPage), ms,
                                    frameKind == 2 ? patchPreviewFrame.data() : values.data(),
                                    frameKind == 2 ? patchPreviewFrame.size() : outputChannels)) {
                for (int cell = 0; cell < DmxMonitor::PageSize; ++cell)
                    publishPanel(PatchMonitorLevelFirst + cell, patchMonitor.levels()[cell]);
            }
            const auto usbStatus = usbStatus_.load(std::memory_order_relaxed);
            if (usbStatus != previousUsbStatus) {
                previousUsbStatus = usbStatus;
                notifyHostParameterChanged(UsbDmxStatus);
            }
            if ((activity && ms >= nextActivity) || activity != priorActivity) {
                refreshActivity(activity);
                if (getBool(MacroMappingMode)) {
                    const size_t block = mappingOwner_ ? SIZE_MAX : static_cast<size_t>(getInt(Block));
                    publishPanel(DriverSignal, activity ? schema_session_driver_signal(graph_, getInt(Fixture),
                        block, getInt(GridField)) : 0.f);
                }
                if (getBool(DriverScope)) notifyHostParameterChanged(DriverTarget);
                if (getInt(MacroMappingState) >= 2 && !getBool(MacroMappingMode))
                    notifyHostParameterChanged(GridValue);
                nextActivity = ms + 100;
                priorActivity = activity;
            }
            const auto deadline = now + 33ms;
            // Handle Pocket input as soon as the socket is readable. Keep the
            // periodic meter, graph and preview work on its existing cadence.
            while (!stopped_.load(std::memory_order_relaxed) && getInt(Role) == 0 &&
                   pocketSelection.waitUntil(deadline)) {
                pocketSelection.poll(true, Clock::now(),
                    [&](pocket::Selection event) { selectFromPocket(event); });
            }
            std::this_thread::sleep_until(deadline);
        }
        if (meter >= 0)
            close(meter);
        if (udp >= 0)
            close(udp);
        schema_session_stop_web(graph_);
        if (pcmStarted)
            pcmSender_.stop();
        stopMasterWorkers();
    }
    schema::pcm::SessionSender pcmSender_;
    std::atomic<int> pcmTap_{-1};
    GraphHandle* graph_ = nullptr;
    std::thread midiWorker_;
    std::atomic<AlsaMidiIo::Status> midiIoStatus_{AlsaMidiIo::Status::Off};
    std::atomic<uint32_t> midiProjectEpoch_{0};
    std::atomic<uint32_t> studioIp_{0}, artTarget_{0};
    UsbDmxFrames outputFrames_;
    std::mutex stackViewMutex_;
    StackViewSnapshot stackView_{};
    int stackViewLevel_ = -1, stackViewFixture_ = -1, stackViewBlock_ = -1;
    std::atomic<uint32_t> outputOwner_{0};
    uint32_t outputGeneration_ = 0;
    std::atomic<bool> stopMasterWorkers_{true};
    std::atomic<unsigned> artUniverse_{UsbUniverse};
    std::atomic<bool> masterMeterReady_{false};
    std::thread outputWorker_;
    std::atomic<UsbDmxOutput::Status> usbStatus_{UsbDmxOutput::Status::Off};
    uint32_t fileArtTarget_ = 0;
    int patchFixture_ = -1;
    uint64_t patchFixtureKey_ = 0, patchRevision_ = 0;
    std::mutex sceneMutex_;
    SceneDragInput sceneDragInput_;
    struct StageDrag {
        int fixture = -1, source = -1, viewportFixture = -1;
        bool zoom = false, placing = false;
        uint64_t revision = 0;
    } stageDrag_;
    int deleteFixture_ = -1;
    uint64_t deleteRevision_ = 0;
    std::array<SceneFixture, FixtureLimit> sceneFixtures_{};
    std::array<SceneModel, ModelLimit> sceneModels_{};
    ModelView modelView_{};
    std::string modelPageLabel_;
    int modelCount_ = 0, modelPage_ = 0, modelSlot_ = 0;
    uint64_t modelPickerRevision_ = 0;
    int fixtureCount_ = 0;
    std::array<int, SceneCells> stageFixtures_ = [] {
        std::array<int, SceneCells> empty{};
        empty.fill(-1);
        return empty;
    }();
    std::array<int, SceneCells> stageOccupancy_{};
    std::string patchDraftLabel_;
    int64_t lastStageFrame_ = 0;
    std::atomic<size_t> gridCatalogPage_{0}, gridCatalogPages_{1}, subcategoryPage_{0};
    int pickerBlock_ = 0, pickerFixture_ = 0, pickerInput_ = 0;
    int fieldBlock_ = -1, fieldFixture_ = -1;
    int enumField_ = -1, enumCount_ = 0;
    int enumGoal_ = 32;
    uint64_t colorRevision_ = 0;
    StackPlayhead enumPlayhead_;
#endif

    uint32_t pin_ = 0;
    std::atomic<uint32_t> peak_{0}, rms_{0}, frames_{0}, rate_{0};
    std::atomic<int> processLevel_{0};
    std::atomic<bool> playing_{false}, stopped_{false};
    std::atomic<int> editRequest_{-1};
    std::atomic<int> editStatus_{0}, patchStatus_{0};
    std::atomic<size_t> subcategory_{0};
    std::atomic<bool> refreshPatch_{true}, refreshTarget_{true};
    std::atomic<bool> refreshScene_{true}, refreshPatchDraft_{true}, syncingPatchAddress_{false};
    std::atomic<bool> refreshModelFields_{false}, syncingModelFields_{false};
    StackDial fixtureDial_, sceneDial_, patchModelDial_;
    std::array<StackDial, 2> patchDials_;
    std::atomic<bool> resetPatchDials_{true};
    std::atomic<bool> refreshStack_{true}, refreshGridView_{false}, syncingGridProperties_{false};
    std::atomic<unsigned> gridEdits_{0}, gridValueEdit_{0};
#ifdef SCHEMA_SESSION_ARM
    StackPadQueue padQueue_;
    std::atomic<bool> recording_{false};
    std::atomic<uint32_t> padEpoch_{0};
    std::atomic<int> assignedMacro_{0};
    unsigned mappingContext_{0};
    uint64_t mappingRevision_{0};
    std::atomic<float> mappingLow_{0}, mappingHigh_{1};
    std::atomic<bool> driverRangeDirty_{false};
    std::chrono::steady_clock::time_point driverCommitAt_{};
    std::atomic<bool> mappingOwner_{false};
    bool mappingDraft_ = false, driverPicker_ = false, pocketRangeLearn_ = false;
    int pocketRangeEnd_ = 0;
    int driverEndpointIndex_ = -1;
    int mappingState_ = 0;
    unsigned driverChoiceContext_ = 0;
    uint64_t driverChoiceRevision_ = 0;
    std::array<float, MacroCount> displayedMacros_{};
    unsigned displayedExports_ = 0;
    std::array<std::atomic<float>, 4> midiInputs_{};
#endif
    std::atomic<int> enumDrag_{-1};
    std::atomic<bool> refreshField_{true}, syncingDials_{false}, resetDials_{true}, refreshColorDraft_{false};
    StackDial stackDials_[2];
    [[maybe_unused]] int timelineCount_ = -1;
    [[maybe_unused]] unsigned entryContext_ = 0;
    std::mutex entryMutex_;
    std::deque<int> entryKeys_;
    std::string entryText_;
    std::string patchNumber_;
    [[maybe_unused]] int patchNumberFixture_ = -1;
    std::atomic<float> tempo_{std::numeric_limits<float>::quiet_NaN()};
    std::atomic<float> beatPosition_{std::numeric_limits<float>::quiet_NaN()};
    std::thread worker_;
};

MPC_PLUGIN_ENTRY(Session)

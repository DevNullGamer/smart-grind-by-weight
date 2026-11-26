#pragma once

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <atomic>
#include <functional>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <Preferences.h>

#include "../config/constants.h"
#include "ota_handler.h"
#include "data_stream.h"
#include "glink_session.h"
#include "glink_mailbox.h"
#include "glink_snapshot.h"
#include "ble_result.h"
#include "jgbw_session.h"
#include "jgbw_gate.h"

// Forward declaration to avoid circular dependency
class UIManager;

// Callback interface for UI status updates
using UIStatusCallback = std::function<void(const char*)>;

// Small message used to marshal BLE UI status updates to the UI task
struct UIStatusMessage {
    char text[64];
};

// Debug command enums
enum BLEDebugCommand {
    BLE_DEBUG_CMD_ENABLE = 0x01,
    BLE_DEBUG_CMD_DISABLE = 0x02,
    BLE_DEBUG_CMD_SET_BOARD = 0x03,  // [0x03, 0 = Auto | 1 = V1 | 2 = V2]; Auto always accepted; V1/V2 only while the board source is not PROBE or USER
    // WiFi provisioning: accepted only while no credentials are stored or the WiFi menu page is open.
    // Max frame 114 bytes: 1 + 1 + 32 + 1 + 63 + 16
    BLE_DEBUG_CMD_WIFI_SET = 0x04,   // [0x04, ssid_len, ssid..., pass_len, pass..., token (16 lowercase hex ASCII bytes)]
    BLE_DEBUG_CMD_WIFI_CLEAR = 0x05  // [0x05]
};

// Data export enums
enum BLEDataCommand {
    BLE_DATA_CMD_STOP_EXPORT = 0x11,
    BLE_DATA_CMD_GET_COUNT = 0x12,
    BLE_DATA_CMD_CLEAR_DATA = 0x13,
    BLE_DATA_CMD_GET_FILE_LIST = 0x14,
    BLE_DATA_CMD_REQUEST_FILE = 0x15
};

enum BLEDataStatus {
    BLE_DATA_IDLE = 0x20,
    BLE_DATA_EXPORTING = 0x21,
    BLE_DATA_COMPLETE = 0x22,
    BLE_DATA_ERROR = 0x23
};

/**
 * BluetoothManager - Central BLE communication manager
 * 
 * Handles BLE connection, characteristic management, and coordinates
 * between OTA updates and data export operations.
 *
 * Modes (glink_session.h): OFF, FULL (the "Enabled" toggle: all services, auto-disable timers) and LINK_ONLY (the
 * touch-only GaggiMate link: only the GLink and jaapp-gbw services work, no timer). `ble_enabled` means "the stack is serving"
 * (FULL or LINK_ONLY); `full_enabled` is the Enabled toggle and what is_enabled() reports.
 */
class BluetoothManager : public BLEServerCallbacks, public BLECharacteristicCallbacks {
private:
    // BLE Server and services
    BLEServer* ble_server;
    BLEService* ota_service;
    BLEService* data_service;
    BLEService* debug_service;
    BLEService* sysinfo_service;
    BLEService* glink_service_;
    BLEService* jgbw_service_;
    
    // OTA characteristics
    BLECharacteristic* ota_data_characteristic;
    BLECharacteristic* ota_control_characteristic;
    BLECharacteristic* ota_status_characteristic;
    BLECharacteristic* build_number_characteristic;
    
    // Data export characteristics
    BLECharacteristic* data_control_characteristic;
    BLECharacteristic* data_transfer_characteristic;
    BLECharacteristic* data_status_characteristic;
    
    // Debug characteristics
    BLECharacteristic* debug_rx_characteristic;
    BLECharacteristic* debug_tx_characteristic;
    
    // System info characteristics
    BLECharacteristic* sysinfo_system_characteristic;
    BLECharacteristic* sysinfo_performance_characteristic;
    BLECharacteristic* sysinfo_hardware_characteristic;
    BLECharacteristic* sysinfo_sessions_characteristic;
    BLECharacteristic* sysinfo_diagnostics_characteristic;

    // GLink characteristics (service 53474257-0001-...): RX client -> device, TX device -> client
    BLECharacteristic* glink_rx_characteristic;
    BLECharacteristic* glink_tx_characteristic;

    // jaapp-gbw characteristics (service 6a676277-0001-..., chg006 step 5): RX client -> device, TX device -> client
    BLECharacteristic* jgbw_rx_characteristic;
    BLECharacteristic* jgbw_tx_characteristic;
    
    // Connection state
    bool device_connected;
    bool ble_enabled;        // the stack is serving: mode FULL or LINK_ONLY
    bool full_enabled;       // the Bluetooth "Enabled" toggle (mode FULL)
    std::atomic<bool> glink_link_wanted;  // the touch-only "GaggiMate link" setting (cached; the UI task writes it)
    bool stack_initialized;  // BLEDevice/server/services created by the first enable(); kept across disable()
    uint16_t connection_id;  // handle of the connected client, valid while device_connected
    bool debug_stream_active;
    unsigned long enable_time;
    unsigned long timeout_ms;
    unsigned long last_disconnect_time;
    
    // Component handlers
    OTAHandler ota_handler;
    DataStreamManager data_stream;
    
    // Data export state
    bool data_export_in_progress;
    BLEDataStatus data_status;
    uint16_t current_chunk;
    unsigned long next_chunk_time;
    uint32_t current_file_session_id;  // For per-file streaming
    bool sessions_info_dirty;
    uint32_t last_session_storage_version;
    bool last_reported_export_state;
    
    // UI status callback
    UIStatusCallback ui_status_callback;
    
    // Queue to marshal UI status messages to UI task context
    QueueHandle_t ui_status_queue;

    // Diagnostics report control flags
    bool diagnostic_report_pending;
    bool diagnostic_report_in_progress;

    // GLink link state. Written by the BLE host task (callbacks), read by the Bluetooth task (handle()).
    std::atomic<uint32_t> link_epoch;       // +1 on every accepted connect and every disconnect of that client
    std::atomic<uint32_t> link_connect_ms;  // millis() of the accepted connect
    std::atomic<uint16_t> att_mtu;          // 0 = not negotiated
    std::atomic<bool> tx_subscribed;        // CCCD of GLink TX
    std::atomic<bool> rx_activity;          // a GLink RX write arrived (starts the FULL handshake clock)
    std::atomic<bool> tx_failed;            // a GLink notification failed: drop the rest of the message
    portMUX_TYPE glink_rx_mux;
    GlinkRx glink_rx;                       // guarded by glink_rx_mux

    // Bluetooth task only
    GlinkSession glink_session;
    uint8_t glink_tx_buffer[GLINK_MAX_REPLY_BYTES];
    GlinkTx glink_tx;
    GlinkTxPacer glink_pacer;
    GlinkResultFeed glink_result_feed;  // Bluetooth task only: when a grindResult is broadcast
    uint16_t glink_tx_sequence;
    uint32_t glink_epoch_seen;
    bool glink_disconnect_sent;
    unsigned long last_sysinfo_update_ms;
    // A grindProfile request is with the UI task (Bluetooth task only; the answer is polled from the gate)
    bool glink_pending_ = false;
    int glink_pending_object_ = -1;
    uint32_t glink_pending_epoch_ = 0;
    // periodInfo: the last snapshot value seen (sent as UNKNOWN when the UI task stopped publishing) and the weight last sent
    GlinkPeriodInfo glink_last_period_;
    bool glink_have_period_ = false;
    GlinkSnapshot glink_snapshot_;  // scratch copy of the UI task's snapshot (about 250 bytes)
    bool glink_sent_weight_valid_ = false;
    int32_t glink_sent_weight_tenths_ = 0;
    // jaapp-gbw link state (chg006 step 5): the same shape as the GLink state above, one client for either service
    std::atomic<bool> jgbw_tx_subscribed;   // CCCD of jaapp-gbw TX
    std::atomic<bool> jgbw_rx_activity;     // a jaapp-gbw RX write arrived (starts the FULL handshake clock)
    std::atomic<bool> jgbw_tx_failed;       // a jaapp-gbw notification failed: drop the rest of the message
    portMUX_TYPE jgbw_rx_mux;
    JgbwRx jgbw_rx;                         // guarded by jgbw_rx_mux
    // Bluetooth task only
    JgbwSession jgbw_session;
    uint8_t jgbw_tx_buffer[JGBW_MAX_REPLY_BYTES];
    JgbwTx jgbw_tx;
    JgbwTxPacer jgbw_pacer;
    BleResultFeed jgbw_result_feed;         // when a grindResult is broadcast
    uint16_t jgbw_tx_sequence;
    uint32_t jgbw_epoch_seen;
    bool jgbw_disconnect_sent;
    // A grindProfile set / grindRun start is with the UI task (the answer is polled from the gate)
    bool jgbw_pending_ = false;
    int jgbw_pending_object_ = -1;
    uint32_t jgbw_pending_epoch_ = 0;
    BlePeriodInfo jgbw_last_period_;        // the last snapshot value seen (sent as UNKNOWN when the UI task stopped publishing)
    bool jgbw_have_period_ = false;
    JgbwSnapshot jgbw_snapshot_;            // scratch copy of the UI task's snapshot
    bool jgbw_sent_weight_valid_ = false;
    int32_t jgbw_sent_weight_tenths_ = 0;
    // Radio diagnostics (chg023 1b): the RSSI timer and the connection (link_epoch) it was started for
    uint32_t rssi_due_ms_ = 0;
    uint32_t rssi_epoch_seen_ = 0;
    bool rssi_failure_logged_ = false;

    // Private methods
    void create_stack();
    void shut_down_active();
    void start_link_only();
    BleChar classify(const BLECharacteristic* characteristic) const;
    void glink_on_rx_write(BLECharacteristic* characteristic, uint16_t conn_handle);
    void glink_service_tick(uint32_t now_ms);
    void glink_pump_tx(uint32_t now_ms);
    void glink_process_request(uint32_t now_ms);
    void glink_poll_pending();
    bool glink_send_result_if_due();
    void glink_fill_period(GlinkPeriodInfo& info);
    void glink_send_error(int object, GlinkError code, const char* message);
    void glink_disconnect_client(const char* reason);
    void jgbw_on_rx_write(BLECharacteristic* characteristic, uint16_t conn_handle);
    void jgbw_service_tick(uint32_t now_ms);
    void jgbw_pump_tx(uint32_t now_ms);
    void jgbw_process_request(uint32_t now_ms);
    void jgbw_poll_pending();
    bool jgbw_send_result_if_due();
    void jgbw_fill_period(BlePeriodInfo& info);
    void jgbw_send_error(int object, BleError code, const char* message);
    void jgbw_disconnect_client(const char* reason);
    void update_ui_status(const char* status);
    void enqueue_ui_status(const char* status);
    void set_ota_status(BLEOTAStatus status);
    void set_data_status(BLEDataStatus status);
    void handle_ota_control_command(BLECharacteristic* characteristic);
    void handle_ota_data_chunk(BLECharacteristic* characteristic);
    void handle_debug_command(BLECharacteristic* characteristic);
    void handle_set_board_command(const String& value);
    void handle_wifi_command(const String& value);
    void handle_data_control_command(BLECharacteristic* characteristic);
    void send_next_data_chunk();
    void send_measurement_count();
    void send_log_message(const char* message);
    void clear_measurement_data();
    void send_file_list();
    void send_individual_file(uint32_t session_id);
    void update_system_info();
    void update_performance_info();
    void update_hardware_info();
    bool update_sessions_info();
    void process_sessions_info_updates();
    void mark_sessions_info_dirty();
    void generate_diagnostic_report();
    void radio_diag_tick(uint32_t now_ms);  // chg023 1b: TX power once per connection, RSSI every 5 s

public:
    BluetoothManager();
    ~BluetoothManager();
    
    /**
     * Initialize Bluetooth manager
     */
    void init(Preferences* prefs);
    
    /**
     * Enable BLE and start advertising
     * @param timeout_ms Optional timeout in milliseconds (defaults to BLE_AUTO_DISABLE_TIMEOUT_MS)
     */
    void enable(unsigned long timeout_ms = 0);
    
    /**
     * Enable BLE during bootup with shorter timeout; with Startup off and the GaggiMate link on, start LINK_ONLY
     */
    void enable_during_bootup();

    /**
     * The touch-only "GaggiMate link" setting. Caches the value and, unless Bluetooth is Enabled (FULL, which
     * serves GLink anyway), starts or stops LINK_ONLY. May bring the BLE stack up (init delays): run it behind the
     * blocking overlay.
     */
    void set_glink_link(bool on);
    
    /**
     * Disable BLE and cleanup
     */
    void disable();
    
    /**
     * Handle periodic updates (call from main loop)
     */
    void handle();
    
    /**
     * Start/stop advertising
     */
    void start_advertising();
    void stop_advertising();
    
    /**
     * Status queries
     */
    bool is_enabled() const { return full_enabled; }  // the Bluetooth "Enabled" toggle (mode FULL)
    bool is_active() const { return ble_enabled; }    // FULL or LINK_ONLY
    GlinkLinkMode link_mode() const { return glink_link_mode_resolve(ble_enabled, full_enabled); }
    bool is_connected() const { return device_connected; }
    bool is_link_handshaken() const { return device_connected && (glink_session.handshaken() || jgbw_session.handshaken()); }
    bool is_updating() const { return ota_handler.is_ota_active(); }
    // Waits for a BLE OTA start in progress; used by the WiFi update guard to close the start race
    bool is_updating_synchronized() { return ota_handler.is_ota_active_synchronized(); }
    bool is_debug_stream_active() const { return debug_stream_active; }
    
    /**
     * OTA progress information
     */
    float get_ota_progress() const { return ota_handler.get_progress(); }
    unsigned long get_remaining_time_ms() const;
    
    /**
     * General Bluetooth timeout information
     */
    unsigned long get_bluetooth_timeout_remaining_ms() const;
    
    /**
     * Data export methods
     */
    void start_data_export();
    void stop_data_export();
    void update_data_export();
    bool is_data_export_active() const { return data_export_in_progress; }
    float get_data_export_progress() const;
    uint32_t get_data_export_session_count() const;

    /**
     * Log a message to Serial and optionally over BLE
     */
    void log(const char* format, ...);
    
    /**
     * Set UI status callback
     */
    void set_ui_status_callback(UIStatusCallback callback);
    
    /**
     * Update all system information characteristics
     */
    void refresh_system_info();
    
    /**
     * Check if OTA failed after reboot and return expected build number if so
     * @return Expected build number if OTA failed, empty string if no failure
     */
    String check_ota_failure_after_boot();
    
    // BLE Callbacks
    void onConnect(BLEServer* server) override;
    void onDisconnect(BLEServer* server, ble_gap_conn_desc* desc) override;  // names the client that went away
    void onMtuChanged(BLEServer* server, ble_gap_conn_desc* desc, uint16_t mtu) override;
    void onWrite(BLECharacteristic* characteristic) override;
    void onWrite(BLECharacteristic* characteristic, ble_gap_conn_desc* desc) override;  // GLink / jaapp-gbw RX need the connection
    void onRead(BLECharacteristic* characteristic) override;
    void onSubscribe(BLECharacteristic* characteristic, ble_gap_conn_desc* desc, uint16_t sub_value) override;
    void onStatus(BLECharacteristic* characteristic, Status status, uint32_t code) override;

    // Drain a status message queued from BLE task; called by UI task
    bool dequeue_ui_status(char* out, size_t out_len);
};

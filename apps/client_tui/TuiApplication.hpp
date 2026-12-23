#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include "backage/Logging.hpp"
#include "backage/client/AppSettings.hpp"
#include "backage/client/ManualPeerStore.hpp"
#include "backage/client/SettingsStore.hpp"
#include "backage/client/TransferTaskStore.hpp"
#include "backage/discovery/HandshakeClient.hpp"
#include "backage/discovery/LocalDiscovery.hpp"
#include "backage/net/Address.hpp"
#include "backage/transfer/DirectoryTransfer.hpp"
#include "backage/transfer/FileTransfer.hpp"

namespace backage::tui {

enum class View : int {
    Language = 0,
    Preset = 1,
    Config = 2,
    Import = 3,
    Main = 4,
    Online = 5,
    LocalMenu = 6,
    LocalUsers = 7,
    PeerActions = 8,
    AddPeer = 9,
    FilePicker = 10,
    IncomingFile = 11,
    IncomingDirectory = 12,
};

class TuiApplication {
public:
    TuiApplication();
    ~TuiApplication();

    TuiApplication(const TuiApplication&) = delete;
    TuiApplication& operator=(const TuiApplication&) = delete;

    [[nodiscard]] int Run();

private:
    enum class FilePickerAction : std::uint8_t {
        Send,
        SendDirectory,
        ComputeInfo,
    };

    enum class FilePickerKind : std::uint8_t {
        File,
        Directory,
        Any,
    };

    void BuildUi();
    void LoadForm();
    [[nodiscard]] client::AppSettings ApplyForm() const;
    [[nodiscard]] bool CommitSettings();
    void StartDiscovery();
    void RefreshPeerList();
    void LoadManualPeers();
    void StartScan();
    void StartHandshakes();
    void StopHandshakes();
    void OpenSelectedPeer();
    void AddManualPeer();
    void StartFilePicker(FilePickerAction action, FilePickerKind kind);
    void RefreshFileSuggestions();
    void OpenFileSuggestion();
    void CompleteFileSelection();
    void StartFileInfoCalculation();
    void StartDirectoryHashCalculation();
    void StartFileSend();
    void StartDirectorySend();
    void StartTransferServer();
    void StopTransferServer();
    void ShowIncomingFile(transfer::IncomingFile incoming);
    void ResolveIncomingFile(bool accepted);
    void ShowIncomingDirectory(transfer::IncomingDirectory incoming);
    void ResolveIncomingDirectory(bool accepted);
    [[nodiscard]] std::filesystem::path ReceiveDirectory() const;
    [[nodiscard]] std::string ManualGroupText(
        client::PeerMode mode, client::PeerFamily family) const;

    [[nodiscard]] ftxui::Element Render();
    [[nodiscard]] ftxui::Element RenderLanguage();
    [[nodiscard]] ftxui::Element RenderPreset();
    [[nodiscard]] ftxui::Element RenderConfig();
    [[nodiscard]] ftxui::Element RenderImport();
    [[nodiscard]] ftxui::Element RenderMain();
    [[nodiscard]] ftxui::Element RenderOnline();
    [[nodiscard]] ftxui::Element RenderLocalMenu();
    [[nodiscard]] ftxui::Element RenderLocalUsers();
    [[nodiscard]] ftxui::Element RenderPeerActions();
    [[nodiscard]] ftxui::Element RenderAddPeer();
    [[nodiscard]] ftxui::Element RenderFilePicker();
    [[nodiscard]] ftxui::Element RenderIncomingFile();
    [[nodiscard]] ftxui::Element RenderIncomingDirectory();

    [[nodiscard]] client::Language SelectedLanguage() const noexcept;
    [[nodiscard]] client::NetworkMode SelectedNetworkMode() const noexcept;

    enum class PeerCheckState : std::uint8_t {
        Unknown,
        Checking,
        Online,
        NotFound,
        NameMismatch,
        Error,
    };

    struct ManualState {
        PeerCheckState state{PeerCheckState::Unknown};
        std::string responder_name;
    };

    struct PeerRow {
        std::string label;
        std::string name;
        std::string address;
        bool online{};
        bool null_row{};
        bool ipv6{};
        std::uint32_t interface_index{};
        std::int64_t manual_id{};
    };

    std::filesystem::path executable_directory_;
    logging::LoggingGuard logging_;
    std::filesystem::path database_path_;
    client::SettingsStore store_;
    client::ManualPeerStore manual_store_;
    client::TransferTaskStore task_store_;
    ftxui::ScreenInteractive screen_;
    discovery::LocalDiscovery discovery_;
    std::jthread handshake_thread_;
    transfer::FileTransferServer transfer_server_;
    transfer::DirectoryTransferServer directory_server_;
    std::jthread send_thread_;
    std::jthread directory_send_thread_;
    std::jthread compute_thread_;

    std::optional<client::AppSettings> stored_settings_;
    client::AppSettings settings_;
    bool load_failed_{};
    bool configured_{};
    bool config_first_run_{};
    int view_{};
    std::string status_;
    std::string discovery_status_;

    std::string display_name_;
    int language_index_{};
    int network_mode_index_{};
    bool discovery_enabled_{};
    std::array<std::string, 3> group_parts_;
    std::string project_directory_;
    std::vector<std::string> languages_;
    std::vector<std::string> network_modes_;

    net::LocalAddress ipv4_;
    net::LocalAddress ipv6_;
    std::vector<discovery::DiscoveryPeer> peers_;
    std::vector<std::string> peer_names_;
    std::vector<PeerRow> peer_rows_;
    int peer_index_{};
    int peer_focused_entry_{};
    std::optional<discovery::DiscoveryPeer> selected_peer_;
    std::string import_path_;

    std::vector<client::ManualPeer> manual_peers_;
    std::map<std::int64_t, ManualState> manual_states_;
    std::vector<std::string> peer_modes_;
    std::vector<std::string> peer_families_;
    std::vector<std::string> file_modes_;
    int add_mode_index_{};
    int add_family_index_{};
    std::string add_address_;
    std::string add_name_;

    std::filesystem::path file_picker_directory_;
    std::string file_path_;
    std::vector<std::string> file_suggestions_;
    std::vector<std::string> file_suggestion_paths_;
    std::vector<bool> file_suggestion_directories_;
    int file_suggestion_index_{};
    int file_mode_index_{};
    FilePickerAction file_action_{FilePickerAction::Send};
    FilePickerKind file_kind_{FilePickerKind::File};
    std::optional<discovery::DiscoveryPeer> transfer_peer_;
    std::optional<transfer::IncomingFile> incoming_file_;
    std::optional<transfer::IncomingDirectory> incoming_directory_;
    std::shared_ptr<std::promise<transfer::ReceiveDecision>>
        incoming_decision_;
    std::shared_ptr<std::promise<transfer::DirectoryReceiveDecision>>
        incoming_directory_decision_;
    std::filesystem::path incoming_destination_;
    std::filesystem::path incoming_directory_destination_;
    std::mutex task_mutex_;
    std::map<std::string, std::int64_t> receive_task_ids_;

    ftxui::Component language_radio_;
    ftxui::Component language_button_;
    ftxui::Component language_buttons_;
    ftxui::Component language_container_;

    ftxui::Component default_button_;
    ftxui::Component manual_button_;
    ftxui::Component import_button_;
    ftxui::Component preset_container_;

    ftxui::Component name_input_;
    ftxui::Component network_radio_;
    ftxui::Component discovery_checkbox_;
    ftxui::Component group1_input_;
    ftxui::Component group2_input_;
    ftxui::Component group3_input_;
    ftxui::Component project_input_;
    ftxui::Component config_save_button_;
    ftxui::Component config_back_button_;
    ftxui::Component config_buttons_;
    ftxui::Component config_container_;

    ftxui::Component import_input_;
    ftxui::Component import_do_button_;
    ftxui::Component import_back_button_;
    ftxui::Component import_buttons_;
    ftxui::Component import_container_;

    ftxui::Component online_button_;
    ftxui::Component local_button_;
    ftxui::Component settings_button_;
    ftxui::Component exit_button_;
    ftxui::Component main_row1_;
    ftxui::Component main_row2_;
    ftxui::Component main_container_;

    ftxui::Component online_back_button_;
    ftxui::Component online_container_;

    ftxui::Component search_local_button_;
    ftxui::Component calculate_button_;
    ftxui::Component local_back_button_;
    ftxui::Component local_menu_container_;

    ftxui::Component peer_menu_;
    ftxui::Component scan_button_;
    ftxui::Component add_peer_button_;
    ftxui::Component local_users_exit_button_;
    ftxui::Component local_users_controls_;
    ftxui::Component local_users_container_;

    ftxui::Component add_mode_radio_;
    ftxui::Component add_family_radio_;
    ftxui::Component add_address_input_;
    ftxui::Component add_name_input_;
    ftxui::Component add_commit_button_;
    ftxui::Component add_back_button_;
    ftxui::Component add_buttons_;
    ftxui::Component add_container_;

    ftxui::Component file_path_input_;
    ftxui::Component file_browse_button_;
    ftxui::Component file_mode_radio_;
    ftxui::Component file_suggestion_menu_;
    ftxui::Component file_select_button_;
    ftxui::Component file_back_button_;
    ftxui::Component file_buttons_;
    ftxui::Component file_container_;

    ftxui::Component incoming_accept_button_;
    ftxui::Component incoming_reject_button_;
    ftxui::Component incoming_buttons_;
    ftxui::Component incoming_container_;
    ftxui::Component incoming_directory_accept_button_;
    ftxui::Component incoming_directory_reject_button_;
    ftxui::Component incoming_directory_buttons_;
    ftxui::Component incoming_directory_container_;

    ftxui::Component send_file_button_;
    ftxui::Component send_directory_button_;
    ftxui::Component sync_project_button_;
    ftxui::Component cancel_send_button_;
    ftxui::Component peer_back_button_;
    ftxui::Component peer_actions_container_;

    ftxui::Component tabs_;
    ftxui::Component renderer_;
};

}  // namespace backage::tui
